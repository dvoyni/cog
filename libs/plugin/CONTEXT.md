# Plugin files

The files a plugin carries for the game beside its code: where a plugin keeps them, how it finds them, and how they reach a shipped game. This glossary records its domain language.

## Language

**Carried file**:
A file a plugin needs beside the game, such as a native library, a licence notice, a helper program or a game's own picture, kept in the plugin's redist tree; a game's own files are carried by the game's plugin.
_Avoid_: Redistributable, dependency, asset

**Redist tree**:
The folder of a plugin's carried files, `redist/` in the plugin's own folder, sorted by platform folder and then kind folder.
_Avoid_: Bundle, payload

**Platform folder**:
A folder of a redist tree that says which systems a carried file is for: every system, one system, or one system and architecture.
_Avoid_: Target folder, arch folder

**Kind folder**:
A folder under a platform folder that says what a carried file is: a library, a resource or a program.

**Carried library**:
A carried file that is loaded into the game's process, such as wgpu-native.
_Avoid_: Library alone (code under `libs/` that is no plugin)

**Resource file**:
A carried file that is neither a library nor a program, read as data, such as a licence notice or a game's picture; a game reads its plugins' resource files through platform's resource filesystem.
_Avoid_: Resource alone (a kernel resource), carried resource, asset

**Carried program**:
A carried file the game starts as a process of its own.
_Avoid_: Binary, tool

**Shipped game**:
A game built by cogship, its executable with every carried file it needs laid beside it, in an `.app`'s folders, or in an APK, as it reaches players.
_Avoid_: Bundle, distribution, release build

**APK**:
The package an Android game is shipped in, built by cogship and signed with the debug key.
_Avoid_: AAB, bundle

**Executable resource**:
Data Windows reads from inside a shipped Windows game's executable, its icon and its version, which cogship writes into it through a resource object.
_Avoid_: Resource alone (a kernel resource), rsrc

**Resource object**:
The `.syso` cogship writes into the command's folder for a Windows build and removes after it, a COFF object holding the executable resources, which `go build` links.
_Avoid_: Resource file (a carried file), syso alone

**Ship**:
To build a shipped game with cogship.
_Avoid_: Package, deploy, export
