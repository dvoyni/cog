package capability

// Option sets something of a capability as its constructor makes it. The
// constructors take a list of them, so an option added later breaks no
// provider.
type Option func(capability *Socket)

// ReadOnly states that the capability leaves the game as it is, which the
// broker gives an agent's client as the protocol's read-only hint, so the
// client may approve its calls without asking. A capability that writes only a
// file the agent named is still read-only.
func ReadOnly() Option {
	return func(capability *Socket) { capability.readOnly = true }
}
