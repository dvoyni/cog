package main

import "errors"

// errUsage is the error run answers for arguments naming no folder or no
// package, or with more than a package before --.
var errUsage = errors.New("cogship: " + usage)

// errTestsFailed is the error -test answers when the test binary printed
// FAIL, for cogship to exit 1, having streamed what it printed.
var errTestsFailed = errors.New("cogship: the tests failed")

// errNoTestResult is the error -test answers when the test binary's process
// ended with neither PASS nor FAIL printed, as at a crash, for cogship to
// exit 2.
var errNoTestResult = errors.New("cogship: the tests' process ended with neither PASS nor FAIL")
