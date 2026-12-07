# An exclusive socket's bindings chain in plugin order; a socket of any number is attached to

Three calls bound a socket and overlapped: `BindSocket` gave a value, `BindSocketIfDeclared` gave one dropped when nobody declared the socket, and `OverrideSocket` gave a function handed what it replaced, chained in plugin order, which served every case the other two did. They become two calls, one per kind of socket:

- `BindSocket[T](func(replaced T, bound, declared bool) T)` binds an exclusive socket. It is `OverrideSocket` renamed: once every `Init` has run, the kernel calls each binding in plugin order, the first with the zero `T` and `bound` unset, each later one with the answer of the one before and `bound` set, and the declarer gets the last answer. A binding of a socket nobody declares is called with `declared` unset and its answer dropped.
- `kernel.Fill[T](value)` makes the common binding: it answers `value`, and panics when the socket was bound before, so a sole implementation refuses another. A binding's panic is a composition error naming the socket, the plugin, the plugins bound before it and the panic's value: `kernel: plugin "platform/headless" binding platform.WindowsSocket panicked: the socket is already bound, by "host"`.
- `AttachSocket[T](value)` adds a value to a socket declared with `DeclareSocket`, dropped when nobody declares it, as `BindSocketIfDeclared` dropped it.

The cost is that order now matters among the plugins binding one exclusive socket: a wrapper is listed after what it wraps, and listed before it, `Fill` refuses the socket at `Spawn`. Before, a binding resolved first and the overrides went in front of it wherever its plugin was listed. The order is still none of the declarer's business, and plugin order is already the order a game composes its kernel by ([ADR 0006](0006-plugin-order-is-the-dependency-order.md)), so a misordered pair fails at `Spawn` naming both, the way a misordered dependency does ([ADR 0007](0007-plugins-declare-dependencies-checked-not-sorted.md)).

A binding that is not `Fill` may still fill an unbound socket, as a wrapper with nothing before it does; two `Fill`s of one socket, the old "two bindings of an exclusive socket", is now the refusal of the second. The description lists an exclusive socket's bindings in their order, `bound by host, steamworkshop`, and no longer keeps overrides apart.

Decided in the spec *every implementation is a plugin that binds itself* ([#1330](https://github.com/dvoyni/cog/issues/1330)), built in [#1331](https://github.com/dvoyni/cog/issues/1331).
