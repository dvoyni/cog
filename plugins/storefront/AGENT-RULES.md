# storefront rules

## Code

- A game's call reaches the backend on the spot, through the socket at each call (`backend.Get()`), under the `Storefront` lock the job already holds: storefront keeps no queue of calls.
- The socket's contract is kept by the locks alone: `Language` and `PlayerName` are the only calls made under the read lock, and every other call, `Pump`'s included, is made under the write lock or from `Destroy`, after the last job. `TestJobsReadingUnlockingAndPumpingAtOnceAreOrderedByTheLocks` checks it through the fake backend's overlaps, and a new call to the backend joins that test's round.
- A call that tells the storefront something is a method of `writableStorefront`, beside the reads of `boundStorefront`, the resource's value, so `TestAReadHandleCannotBeAssertedIntoWriting` stays green.
- Every report is storefront's, the backend answering errors: a mistake in the game is `LogErr`, a fact about the machine `LogWarn`, a once key wherever saying it again tells nothing new.
- Nothing a steady `Pump`, `UnlockAchievement` or `SetStat` does allocates over a backend that allocates none. `allocationgate_test.go` checks it, and a change on their path keeps it green.

## Tests

- A test drives storefront through a real kernel, the `harness` in `harness_test.go`, over the recording `fakeBackend` in `fakebackend_test.go`, and asserts on the calls the backend got and on what the kernel logged. An interval is the durations handed to `Pump`, so a test never sleeps. A test counting allocations skips its count when `raceEnabled`.

## Docs

- A change to `Config`, the Kernel surface, the socket's contract or the reports is carried into the doc comments, `doc.go`, `README.md` and `docs/design.md` together, a report into both *Reports* tables. The README's every Go block compiles verbatim in a scratch folder of the repository, beside the declarations it leaves out.
