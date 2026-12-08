//go:build !cogship

package plugin

// builtByCogship is false in a build not tagged cogship, so each file is found
// in the tree in its plugin's source folder. Build with -tags cogship for the
// other file.
const builtByCogship = false
