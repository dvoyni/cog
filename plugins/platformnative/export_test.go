//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import "github.com/dvoyni/cog/plugins/platform"

// WindowSystem answers the window system p started on, which every native
// handle it gives names: on Linux the one its Init picked.
func WindowSystem(p *Plugin) platform.WindowSystem { return p.system }
