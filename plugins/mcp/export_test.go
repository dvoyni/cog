package mcp

import sdk "github.com/modelcontextprotocol/go-sdk/mcp"

// Server answers the protocol's server Start made, for the external tests
// that connect the SDK's own client to it over its in-memory transport.
func (p *Plugin) Server() *sdk.Server { return p.server }
