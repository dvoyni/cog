# libs/plugin rules

## Code

- libs/plugin imports the kernel and the standard library alone.
- Where a call looks is fixed by how the game was built, not searched for: beside the executable in a build tagged `cogship`, in the plugin's source folder in any other. A failure is an error naming the plugin, the kind, the path and every folder looked in, and nothing here logs, prints or panics. (design, *The library*)

## Tests

- A test never writes the user's cache: `Program`'s copy is tested through `copyProgram` with a temporary folder. The cogship placement is tested as a function of the executable's path, never by moving an executable. (design, *Testing*)
- The package's tests also pass under `-tags cogship`: `go vet -tags cogship ./libs/plugin/... && go test -tags cogship ./libs/plugin/`.
