//go:build !nolibraries

package steam

import "embed"

// embedded is the copy of the library a build for this system carries.
//
//go:embed libsteam_api.dylib.gz
var embedded embed.FS
