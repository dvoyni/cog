//go:build !windows

package main

import "testing"

// checkWindowsReadsTheResources asks Windows to read an executable's
// resources, which only Windows can, so it checks nothing elsewhere.
func checkWindowsReadsTheResources(t *testing.T, executable, version string, numbers [4]uint16) {}
