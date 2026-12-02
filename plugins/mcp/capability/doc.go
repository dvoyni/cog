// Package capability is the contract between mcp's broker and the plugins that
// offer an agent capabilities: a capability is a Socket, made by Task, which a
// providing plugin binds to the broker's socket on its own, each capability a
// binding of its own:
//
//	configurator.BindSocketIfDeclared(capability.Task(configurator, "voices", "Lists the voices playing...", listVoices, capability.ReadOnly()))
//
// BindSocketIfDeclared drops the binding when no plugin declares the socket, so
// listing mcp is what turns every capability on, and a game that lists none
// runs as before.
//
// The package imports neither the protocol's library nor its schema library,
// so binding a capability costs a provider no protocol: the broker, in
// plugins/mcp, alone renders capabilities as tools. A provider tests its own
// capabilities without the broker through a Caller, on the harness it already
// has.
package capability
