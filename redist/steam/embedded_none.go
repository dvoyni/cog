//go:build nolibraries || !((windows && amd64) || (linux && amd64) || darwin)

package steam

import "embed"

// embedded is empty: the build is tagged nolibraries, or Steam has no library
// for its system.
var embedded embed.FS
