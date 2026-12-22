// platform's disks in cog.js (architecture.md, Files): disk.c hands each operation of a disk file system to
// disk_start, which runs it and answers through disk.c's exports once it is done, so nothing blocks; in cog_test_run's
// steps disk_wait then suspends the game until it has answered.
//
// The read-only disk reads over HTTP, each path a URL relative to the page's: a read is a fetch, a stat a HEAD request
// whose Content-Length is the size, and a 404 not found. HTTP cannot list, so disk.c fails a list without asking.
//
// The read-write disk keeps each file as one record of the "files" store of an IndexedDB database named after the
// app, its key the file's path under the disk's root and its value the file's bytes. Directories are the keys' path
// prefixes, so one exists while a file lies beneath it; listings and sizes are exact.

// disk.c's operations, by number.
const diskRead = 0, diskStat = 1, diskList = 2, diskWrite = 3, diskRemove = 4;

// A failure whose message is the reason logged, such as "HTTP 500 Internal Server Error".
class DiskFailure extends Error {}

// What an operation answers once done, each a function called with the task disk.c gave: a read's bytes, a stat's
// entry, a list's entries, a write or a remove done, and nothing found.
const answerRead = (bytes) => (task) => game.exports.cog_web_disk_read(task, copyIntoGame(bytes), bytes.length);
const answerStat = (isDirectory, size) => (task) => game.exports.cog_web_disk_stat(task, isDirectory, size);
const answerList = (entries) => (task) =>
  game.exports.cog_web_disk_list(task, copyIntoGame(encodeEntries(entries)), entries.length);
const answerDone = (task) => game.exports.cog_web_disk_done(task, true);
const answerNotFound = (task) => game.exports.cog_web_disk_done(task, false);

// bytes copied into memory from cog_web_disk_alloc, which disk.c frees; 0 when empty.
function copyIntoGame(bytes) {
  if (bytes.length === 0) return 0;
  const pointer = game.exports.cog_web_disk_alloc(bytes.length);
  memoryBytes().set(bytes, pointer);
  return pointer;
}

// A list's entries, { name, isDirectory, size }, as cog_web_disk_list reads them: for each, a byte that is 1 for a
// directory, its size as 8 bytes little-endian, then its name in UTF-8 and a zero byte.
function encodeEntries(entries) {
  const names = entries.map((entry) => utf8Encoder.encode(entry.name));
  const bytes = new Uint8Array(names.reduce((size, name) => size + 9 + name.length + 1, 0));
  const view = new DataView(bytes.buffer);
  let at = 0;
  for (const [i, entry] of entries.entries()) {
    view.setUint8(at, entry.isDirectory ? 1 : 0);
    view.setBigUint64(at + 1, BigInt(entry.size), true);
    bytes.set(names[i], at + 9);
    at += 9 + names[i].length + 1;
  }
  return bytes;
}

// Settles once the operation started last has answered.
let diskLastStartedOperation = null;

// disk.c's: runs operation on location, a URL relative to the page's when databaseLength is 0, else a key in the
// database, and answers task once done. A write's data is copied now, since it stays valid only until then. Once the
// game has stopped, nothing calls into it.
cogImports.disk_start = (
  task, operation, databasePointer, databaseLength, locationPointer, locationLength, dataPointer, dataSize,
) => {
  const location = readText(locationPointer, locationLength);
  const data = operation === diskWrite ? memoryBytes().slice(dataPointer, dataPointer + dataSize) : null;
  const running = databaseLength === 0
    ? runOverHttp(operation, location)
    : runInDatabase(readText(databasePointer, databaseLength), operation, location, data);
  diskLastStartedOperation = running.then(
    (answer) => {
      if (!gameStopped) answer(task);
    },
    (error) => {
      if (gameStopped) return;
      const why = error instanceof DiskFailure ? error.message : `${error.name}: ${error.message}`;
      const reason = utf8Encoder.encode(why);
      game.exports.cog_web_disk_fail(task, copyIntoGame(reason), reason.length);
    },
  );
};

cogImports.disk_wait = makeSuspendingImport(() => diskLastStartedOperation);

// ---- the read-only disk, over HTTP

// location as a URL relative to the page's, each name encoded, so that "#" or "?" in one stays part of it.
const makeDiskUrl = (location) => location.split("/").map(encodeURIComponent).join("/");

async function runOverHttp(operation, location) {
  let response;
  try {
    response = await fetch(makeDiskUrl(location), { method: operation === diskStat ? "HEAD" : "GET" });
  } catch (error) {
    throw new DiskFailure(`the request failed: ${error.message}`);
  }
  if (response.status === 404) return answerNotFound;
  if (!response.ok) throw new DiskFailure(`HTTP ${response.status} ${response.statusText}`.trimEnd());
  if (operation === diskStat) return answerStat(false, Number(response.headers.get("Content-Length") ?? 0));
  return answerRead(new Uint8Array(await response.arrayBuffer()));
}

// ---- the read-write disk, in IndexedDB

// Each app's database as it opens, by name; one that fails to open is opened again by the next operation.
const diskDatabases = new Map();

function openDatabase(name) {
  let opening = diskDatabases.get(name);
  if (opening) return opening;
  opening = new Promise((resolve, reject) => {
    const request = indexedDB.open(name, 1);
    request.onupgradeneeded = () => request.result.createObjectStore("files");
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
  diskDatabases.set(name, opening);
  opening.catch(() => diskDatabases.delete(name));
  return opening;
}

// What request gives once it succeeds.
const awaitRequest = (request) =>
  new Promise((resolve, reject) => {
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });

// The keys under the directory whose key is directory, all of them for "", as a key range; null for all.
const makeRangeUnder = (directory) =>
  directory === "" ? null : IDBKeyRange.bound(`${directory}/`, `${directory}0`, false, true); // "0" follows "/"

// Whether any key lies under directory, so that it exists.
const hasKeysUnder = async (store, directory) =>
  (await awaitRequest(store.openKeyCursor(makeRangeUnder(directory)))) !== null;

// What body, given the store in one transaction of mode, gives once the transaction has completed, so a write is
// stored before it answers.
async function runInStore(name, mode, body) {
  const database = await openDatabase(name);
  return new Promise((resolve, reject) => {
    const transaction = database.transaction("files", mode);
    let answer;
    body(transaction.objectStore("files")).then(
      (given) => (answer = given),
      (error) => {
        reject(error);
        // A failed request may have ended it already, where aborting throws.
        try {
          transaction.abort();
        } catch {}
      },
    );
    transaction.oncomplete = () => resolve(answer);
    transaction.onabort = () => reject(transaction.error ?? new DiskFailure("its transaction was aborted"));
  });
}

function runInDatabase(name, operation, key, data) {
  switch (operation) {
    case diskRead:
      return runInStore(name, "readonly", async (store) => {
        const bytes = await awaitRequest(store.get(key));
        return bytes === undefined ? answerNotFound : answerRead(new Uint8Array(bytes));
      });
    case diskStat:
      return runInStore(name, "readonly", async (store) => {
        const bytes = await awaitRequest(store.get(key));
        if (bytes !== undefined) return answerStat(false, bytes.byteLength);
        return (await hasKeysUnder(store, key)) ? answerStat(true, 0) : answerNotFound;
      });
    case diskList:
      return runInStore(name, "readonly", (store) => listKeys(store, key));
    case diskWrite:
      return runInStore(name, "readwrite", async (store) => {
        // A file never lies beneath another, nor where a directory is.
        const names = key.split("/");
        for (let i = 1; i < names.length; i++) {
          const parent = names.slice(0, i).join("/");
          if ((await awaitRequest(store.getKey(parent))) !== undefined) throw new DiskFailure(`"${parent}" is a file`);
        }
        if (await hasKeysUnder(store, key)) throw new DiskFailure("it is a directory");
        await awaitRequest(store.put(data.buffer, key));
        return answerDone;
      });
    case diskRemove:
      return runInStore(name, "readwrite", async (store) => {
        if ((await awaitRequest(store.getKey(key))) === undefined) {
          if (await hasKeysUnder(store, key)) throw new DiskFailure("it is a directory");
          return answerNotFound;
        }
        await awaitRequest(store.delete(key));
        return answerDone;
      });
  }
  return Promise.reject(new DiskFailure(`no operation ${operation}`));
}

// The entries of the directory whose key is directory: each file directly in it with its size, and each directory
// some file lies beneath; not found when it holds none.
function listKeys(store, directory) {
  const prefix = directory === "" ? "" : `${directory}/`;
  const entries = [];
  const directories = new Set();
  return new Promise((resolve, reject) => {
    const request = store.openCursor(makeRangeUnder(directory));
    request.onerror = () => reject(request.error);
    request.onsuccess = () => {
      const cursor = request.result;
      if (!cursor) {
        resolve(entries.length === 0 ? answerNotFound : answerList(entries));
        return;
      }
      const rest = cursor.key.slice(prefix.length);
      const slash = rest.indexOf("/");
      if (slash < 0) {
        entries.push({ name: rest, isDirectory: false, size: cursor.value.byteLength });
      } else if (!directories.has(rest.slice(0, slash))) {
        directories.add(rest.slice(0, slash));
        entries.push({ name: rest.slice(0, slash), isDirectory: true, size: 0 });
      }
      cursor.continue();
    };
  });
}
