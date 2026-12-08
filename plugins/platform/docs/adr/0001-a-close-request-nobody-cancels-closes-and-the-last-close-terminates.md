# A close request nobody cancels closes its window, and the last close terminates the application

`CloseRequestedEvent` used to close nothing: the window stayed until the application removed its entry, a window plugin never quit as the last window closed, and a quit the system asked for was a close request the game could not tell from the close box ([quit](https://github.com/dvoyni/cog/issues/1271)). Android ends an app by finishing its activity, which cannot be refused, and a game that ignored the request would hang there until the system killed it. So the default turns around on every system: platform reads the event back from `Publish`, and when no handler set `Cancel`, it removes the window's entry, and the last window's close calls `Kernel.Terminate`. A plugin that sets `Cancel` takes the close over and closes or terminates later; it decides in a job, since a handler reads no resource. `Forced` marks a quit the system carries out whatever the application does (a session's end, Android's finishing `onDestroy`), on which `Cancel` only delays until host's deadline. Decided in [Android: low memory, the activity finishing, and what happens when the game ends](https://github.com/dvoyni/cog/issues/1362).

## Considered options

- **Keep the request closing nothing,** so every game must remove its window to close: a game that forgets is stuck on Android's swipe-away and on a session's end.
- **Terminate on any request,** even the close box of one of several windows: one window's box would end the application.
