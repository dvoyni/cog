package platform

import (
	"io/fs"

	"github.com/dvoyni/cog/kernel"
)

// Tasks is the resource holding every task platform offers others to
// schedule.
type Tasks struct {
	// ProcessEvents is the pump: a task pinned to the main thread that
	// platform schedules nowhere. A handler that schedules it returns it in
	// its out dependency, so the track's in-flight limit sees it:
	//
	//	return event, ex.Join(in, ex.Schedule(tasks.ProcessEvents, kernel.NoArg{}).Handle())
	ProcessEvents *kernel.Task[kernel.NoArg, kernel.NoResult]
}

// Handlers is the resource holding every event handler platform subscribes,
// so a plugin listed after platform orders its own around them with
// configurator.OrderSubscriptions:
//
//	handlers, _ := configurator.Resource[platform.Handlers]()
//	configurator.OrderSubscriptions(mine, handlers.FlushValues)
type Handlers struct {
	// FlushValues handles WindowClosedEvent: it schedules the flush of the
	// values, after the jobs of the handlers before it.
	FlushValues kernel.Sub[WindowClosedEvent]
}

// FS is the resource of every file: the writable filesystem and the read
// mounts stacked into one overlay. The writable filesystem is searched first,
// then the read mounts by priority; a listing merges every layer, a name in
// several showing the highest layer's entry. It is fs.FS itself, so a job
// reads it under kernel.Read[platform.FS] with fs.ReadFile, fs.ReadDir,
// fs.Stat, fs.Glob and fs.WalkDir; files opened from it are valid only while
// the job runs.
type FS = fs.FS

// ElevateFileAccess answers the FS a job holds the write lock on as a
// WriteFS, whose writes land in the writable filesystem. Only the write
// handle gives it, so a job holding the read lock cannot write.
func ElevateFileAccess(handle kernel.Write[FS]) WriteFS {
	return writableFileSystem{fileSystem: handle.Get().(*fileSystem)}
}

// WriteFS is an FS that writes. ElevateFileAccess gives the FS resource as
// one, its writes landing in the writable filesystem; it is no resource.
type WriteFS interface {
	FS
	// WriteFile writes data to name, creating it with perm or truncating it.
	WriteFile(name string, data []byte, perm fs.FileMode) error
	// MkdirAll creates the directory path and any parents it lacks with perm.
	MkdirAll(path string, perm fs.FileMode) error
	// Remove removes the file or empty directory name.
	Remove(name string) error
	// Rename moves oldName to newName, replacing a file there.
	Rename(oldName, newName string) error
	// AppendFile appends data to name, creating it with perm.
	AppendFile(name string, data []byte, perm fs.FileMode) error
}

// OnScreenKeyboard is the resource of the on-screen keyboard's reads, under
// kernel.Read[platform.OnScreenKeyboard]. Every call reaches the keyboard
// bound to OnScreenKeyboardSocket on the spot. A job that shows or hides the
// keyboard takes the write lock and ElevateOnScreenKeyboard.
type OnScreenKeyboard interface {
	// CoveredArea answers the rect the keyboard covers in window, in window
	// space: empty while it is closed there, where the keyboard does not
	// tell, and with no keyboard bound.
	CoveredArea(window Window) Rect
}

// ElevateOnScreenKeyboard answers the OnScreenKeyboard a job holds the write
// lock on as a WriteOnScreenKeyboard. Only the write handle gives it, so a job
// holding the read lock shows and hides nothing.
func ElevateOnScreenKeyboard(handle kernel.Write[OnScreenKeyboard]) WriteOnScreenKeyboard {
	return writableOnScreenKeyboard{boundOnScreenKeyboard: handle.Get().(*boundOnScreenKeyboard)}
}

// WriteOnScreenKeyboard is an OnScreenKeyboard that shows and hides the
// keyboard; it is no resource. ElevateOnScreenKeyboard gives the
// OnScreenKeyboard resource as one.
type WriteOnScreenKeyboard interface {
	OnScreenKeyboard
	// Show opens the keyboard over window, beside field, the rect being
	// edited in window space, and answers whether it opened: false with no
	// keyboard bound, and where the bound one has none to show, as on a
	// desktop, so a game offers its own instead.
	Show(window Window, field Rect) bool
	// Hide closes the keyboard over window, if it is open.
	Hide(window Window)
}

// URLOpener is the resource that opens URLs, read under
// kernel.Read[platform.URLOpener] by any job, several at once: its Open hands
// a URL to the URLSocket bound, such as the system's browser on desktop, and
// answers ErrNoURLOpener when none is.
type URLOpener = urlOpener

// OperatingSystem is the resource that answers what system the game runs
// on, read under kernel.Read[platform.OperatingSystem] by any job, several at
// once: its name, as the player knows it, its version, and the device's model
// and manufacturer where the system has them. Each answer is the
// OperatingSystemSocket bound's, asked on the spot, and empty when none is,
// as in a kernel with no window plugin.
type OperatingSystem = operatingSystem
