# treeplugin

libs/plugin's test plugin. It does nothing in a kernel: it carries a `redist`
tree with a file in every platform folder and kind, which libs/plugin's tests
find through `plugin.Library`, `plugin.Resource` and `plugin.Program`. It has no
`Config`.

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Events it publishes:** none.
- **Events it subscribes to:** none.
- **Sockets it declares:** none.
- **Sockets it binds:** none.
