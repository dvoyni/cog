# cog

A C game engine for standalone games. These are the words its docs, code and tickets use for its parts.

## Plugins

**API**:
A named, versioned set of functions that a plugin offers to the game and to other plugins.
_Avoid_: interface, socket, service

**Plugin**:
Code that implements one or more APIs; each module of cog's is one, and a game may add its own.
_Avoid_: extension, add-on

**Builtin**:
One of cog's own plugins, one per module, which a game registers like any other.
_Avoid_: default plugin, core plugin

**Composition**:
The plugins a game registers, in the order it registers them, which is the order they wrap each other in.
_Avoid_: setup, configuration

**Plugin constructor**:
What a plugin gives the registry for an API: given the implementation already there, if any, it returns the one that takes its place, wrapping or replacing it.
_Avoid_: factory, ctor, binding

**Registry**:
Where the APIs live: a plugin constructor is given to it under an API's name, and the game and plugins get an API from it by name and version.
_Avoid_: storage, kernel, plugin store
