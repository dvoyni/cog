package ui

import "github.com/dvoyni/cog/kernel"

// reporter is where ui's reports go: each is logged through the kernel's logger, once
// for its message, and noted for the inspection pending.
type reporter struct {
	logger  *kernel.Logger
	request *requestedInspection
}

// reportOnce logs report, a Report, the first time it is called with its message. It
// takes the report as an error, so one kept as that is not boxed again at each call.
func (r reporter) reportOnce(report error) {
	if r.logger.LogErrOnce(report.Error(), report) {
		r.request.addReport(report.(Report))
	}
}
