# secondplugin

One of cogship's test plugins. It does nothing in a kernel: it carries a
`redist` tree, a program for every system and a file for each of windows on
amd64, linux on amd64 and on arm64, and darwin on arm64, which cogship's tests
lay beside the test game in `../game`. It has no `Config`.

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Events it publishes:** none.
- **Events it subscribes to:** none.
- **Sockets it declares:** none.
- **Sockets it binds:** none.
