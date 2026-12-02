// Package capability is the contract between mcp's broker and the plugins that
// offer an agent capabilities: a capability is a Socket, made by Task or Func,
// which a providing plugin binds to the broker's socket on its own, each
// capability a binding of its own:
//
//	configurator.BindSocketIfDeclared(capability.Task(configurator, "voices", "Lists the voices playing...", listVoices, capability.ReadOnly()))
//
// A Task runs one kernel job per call, under the locks it declares. A Func's
// body runs outside the kernel, for a capability that arms a request and waits
// for the beat that serves it: it crosses the kernel through a Slot, which a
// task of its plugin's answers, and waits on it under a ctx that ends when the
// call gives up.
//
// BindSocketIfDeclared drops the binding when no plugin declares the socket, so
// listing mcp is what turns every capability on, and a game that lists none
// runs as before.
//
// InspectionResponse is the answer the inspection capabilities share: a
// frame's beat with its text inline or the path of the file it was written to.
// JoinInspectionLayers writes the text of one holding the layers below it,
// each under a heading naming its plugin. PrepareTextFile checks the path an
// agent names for a capability's text, absolute and of any name, and creates
// its directories, before the capability does any work for the call;
// WriteTextFile writes it.
//
// The package imports neither the protocol's library nor its schema library,
// so binding a capability costs a provider no protocol: the broker, in
// plugins/mcp, alone renders capabilities as tools. A provider tests its own
// capabilities without the broker through a Caller, on the harness it already
// has.
package capability
