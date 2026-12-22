// platform's info part of cog.js: what the browser tells of the user's system, for info.c (architecture.md, Platform
// info and device).

// Copies text into the size bytes at destination, cut at a whole character to leave room for its terminating zero.
function writeSystemText(text, destination, size) {
  const bytes = memoryBytes();
  const { written } = utf8Encoder.encodeInto(text, bytes.subarray(destination, destination + size - 1));
  bytes[destination + written] = 0;
}

// The user's OS, named as cog names it, and its version, as the user agent gives them, which some browsers freeze;
// iOS's before macOS's, whose name its agent holds, and Android's and ChromeOS's before Linux's.
const userAgentSystems = [
  ["iOS", /(?:iPhone|iPad|iPod).* OS (\d+(?:_\d+)*)/],
  ["Android", /Android (\d+(?:\.\d+)*)/],
  ["ChromeOS", /CrOS \S+ (\d+(?:\.\d+)*)/],
  ["Windows", /Windows NT (\d+\.\d+)/],
  ["macOS", /Mac OS X (\d+(?:[._]\d+)*)/],
  ["Linux", /Linux/],
];

cogImports.read_user_os = (name, nameSize, version, versionSize) => {
  for (const [system, pattern] of userAgentSystems) {
    const match = navigator.userAgent.match(pattern);
    if (!match) continue;
    writeSystemText(system, name, nameSize);
    writeSystemText((match[1] ?? "").replaceAll("_", "."), version, versionSize);
    return;
  }
};

cogImports.read_preferred_language = (destination, size) => writeSystemText(navigator.language ?? "", destination, size);

cogImports.hardware_concurrency = () => navigator.hardwareConcurrency ?? 0;

// The device memory's gigabytes, as bytes, which browsers round and cap; 0 where the browser offers none.
cogImports.device_memory = () => (navigator.deviceMemory ?? 0) * 2 ** 30;
