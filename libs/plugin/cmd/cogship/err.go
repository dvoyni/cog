package main

import "errors"

// errUsage is the error run answers for arguments naming no folder or no
// package, or with more than a package before --.
var errUsage = errors.New("cogship: " + usage)
