# cog

A C game engine for standalone games. These are the words its docs, code and tickets use for its parts.

## Plugins

**API**:
A named, versioned set of functions that a plugin offers to the game and to other plugins.
_Avoid_: interface, socket, service

**Plugin**:
Code that implements one or more APIs; each module of cog's is one, and a game may add its own.
_Avoid_: extension, add-on

**Implementation**:
One of the plugins that can stand behind an API, any of which may take its place under the API's one name: `builtin`, `headless`, or a store's such as `steam`.
_Avoid_: backend, driver, variant

**Builtin**:
The implementation of each API that `cog_plugin_register_builtins` registers; a game registers any other in its place.
_Avoid_: default plugin, core plugin

**Base**:
The part of an API's builtin that reaches no device, which another implementation of that API may build on.
_Avoid_: common, shared, core

**Headless**:
An implementation that does its API's work with no device behind it: no window, GPU, sound card or network, its time and input given to it.
_Avoid_: null, dummy, stub

**Composition**:
The plugins a game registers, in the order it registers them, which is the order they wrap each other in.
_Avoid_: setup, configuration

**Plugin constructor**:
What a plugin gives the registry for an API: given the implementation already there, if any, it returns the one that takes its place, wrapping or replacing it.
_Avoid_: factory, ctor, binding

**Registry**:
Where the APIs live: a plugin constructor is given to it under an API's name, and the game and plugins get an API from it by name and version.
_Avoid_: storage, kernel, plugin store

## Network

**Network**:
cog's API to servers: the HTTPS requests a game makes and the WebSockets it holds open, through each system's own client.
_Avoid_: net, HTTP client, online, sockets

**Request**:
One HTTPS call to a server, sent whole and polled until its answer comes or it fails.
_Avoid_: fetch, download, transfer

**Answer**:
What a server sends back for a request, its status and its body. A 404 is an answer; a request fails only where none came, or not whole.
_Avoid_: response, result, reply

**Linger**:
How long quitting and suspending wait for a request still in flight, in seconds; none unless the game asks.
_Avoid_: grace period, keepalive, flush

**WebSocket**:
A connection to a server held open, over which either side sends whole messages at any time until one of them closes it or it drops. A closed one is never opened again: dialling again opens another.
_Avoid_: socket, channel, session, link

**Drop**:
A WebSocket ending with neither side having closed it, as when the network goes away. One that dies in silence has dropped too, though nothing says so until the game notices the quiet.
_Avoid_: disconnect, timeout, loss
