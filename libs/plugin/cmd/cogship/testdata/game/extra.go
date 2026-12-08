//go:build extra

package main

// init marks the game built with the tag extra, to show a tag given after --
// reaches the build beside cogship's own.
func init() { builtWithExtra = true }
