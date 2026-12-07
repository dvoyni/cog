// Package mcp is the broker through which an agent attaches to a running game
// over the Model Context Protocol: the one plugin that serves, as tools, the
// capabilities every plugin of its kernel attaches to its socket, knowing nothing
// of what any of them does. A game lists it, and an agent's client attaches to
// the URL it logs, http://127.0.0.1:7654/mcp by default.
//
// A provider attaches each capability, made by package capability, on its own
// with AttachSocket, so a game that does not list mcp runs as before.
// The broker names each tool after the plugin that attached it,
// <plugin>_<name>, and renders its schemas from the capability's request and
// response types. The tools are fixed from Start to the kernel's end. The
// broker attaches one capability of its own, mcp_architecture, answering the
// text of the kernel's description, kernel.Kernel.Describe.
//
// The server speaks streamable HTTP alone, stateless and answering JSON, with
// the SDK's localhost protection on and the Origin check the protocol requires.
// One server serves each kernel that lists mcp, at the address its Config
// names. It alone imports the protocol's SDK and its schema library; a
// provider imports package capability, which imports neither, and whose
// InspectionResponse every inspection capability answers, its layers joined
// by JoinInspectionLayers, and whose PrepareTextFile and WriteTextFile check
// and write the file an agent names for a text answer, at any absolute path,
// mcp_architecture's among them.
//
// See docs/design.md.
package mcp
