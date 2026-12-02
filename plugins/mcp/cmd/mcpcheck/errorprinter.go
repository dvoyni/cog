package main

import "github.com/dvoyni/cog/kernel"

// errorPrinter is the supervisor's log handler: it writes errors to the
// standard error as kernel.StdLogger writes warnings, where kernel.StdLogger
// panics, so that a tool that fails, such as one whose body panicked, is seen
// and the check goes on.
type errorPrinter struct {
	kernel.StdLogger
}

// LogErr writes err to the standard error.
func (p *errorPrinter) LogErr(source kernel.KernelID, err error) {
	p.LogWarn(source, "error", "err", err)
}
