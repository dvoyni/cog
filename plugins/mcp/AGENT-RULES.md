# mcp rules

## Code

- The protocol's SDK, `github.com/modelcontextprotocol/go-sdk`, and its schema library, `github.com/google/jsonschema-go`, are imported by `plugins/mcp` alone, never by `capability` or a provider: `TestNoOtherPackageImportsTheBrokerLibraries` checks it. What a provider must state about a type or a capability, such as `TextValued`'s accepted strings or `ReadOnly`, is said in `capability` in cog's words, and the broker translates it.
- The broker knows nothing of any capability: it imports no provider and names none, and everything it says about a tool, but for its prefix, it reads from the bound `capability.Socket`. The prefix is the plugin `Socket.Entries()` answers for the binding, never a name the provider gives.
- A capability is made by `Task` or `Func` alone, through `makeSocket`, so a check of its name, request or response is added there and holds for both; a new setting is an `Option`, so no provider's call changes.
- Every call gives up through the context `makeCallContext` makes, its cause an `Unavailable` naming why: a new reason for a call to give up joins there, with its words for the agent, and nowhere else.
- Only a slot's index enters the kernel. An index is never given twice, `Answer` never blocks, and a slot is gone once its `Wait` returns, so a job running on after its call gave up writes nothing.
- `Stop` cancels the calls in flight before it shuts the server down, since `Shutdown` waits for their handlers.

## Tests

- A test checks what an agent or a provider sees, a tool's name, schema, answer or refusal, never the broker's internals. The broker is tested on a spawned kernel, the `harness` in `harness_test.go`, against the fake `provider` in `provider_test.go`, through the SDK's own client over its in-memory transport; what only HTTP has, the Origin and host checks, statelessness and a taken address, is tested over a real listener in `http_test.go`. A new kind of capability behaviour is a capability of the fake provider.
- A test listens on a port the system picks, `makeLocalConfig`, never a fixed one; `TestEachZeroFieldOfConfigTakesItsDefault` alone binds the default address.
- `capability`'s tests drive it on a kernel listing no broker, the `harness` in its own `harness_test.go`, through a `Caller`, or through the bound `Socket`'s `Call` where the test hands it a `ctx` that ends. Its allocation gate skips its count when `raceEnabled`. The calls, slots and giving up run under `go test -race` as well.

## Docs

- A change to `Config`, the Kernel surface, the `capability` contract, what a call answers when it gives up, or the reports is carried into the doc comments, both packages' `doc.go`, `README.md` and `docs/design.md` together. The README's every Go block compiles verbatim in a scratch folder of the repository, beside the declarations it leaves out.
