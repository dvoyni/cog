//go:build amd64 || arm64

package platformnative

import (
	"errors"
	"math"
	"os"
	"strconv"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// The highest version of each global of the cursor the plugin binds, at the
// lower of it and the compositor's, as the others are.
const (
	waylandCursorShapeVersion        = 1
	waylandPointerConstraintsVersion = 1
	waylandRelativePointerVersion    = 1
	waylandPointerWarpVersion        = 1
	waylandShmVersion                = 1
)

// waylandCursorSize is the theme's cursors' size in window space where
// XCURSOR_SIZE tells none, as SDL and libwayland-cursor take it.
const waylandCursorSize = 24

// waylandCursorShapes is cursor-shape-v1's shape of each of platform's
// shapes.
var waylandCursorShapes = [...]uint32{
	platform.CursorShapeDefault:                  wayland.CursorShapeDefault,
	platform.CursorShapePointer:                  wayland.CursorShapePointer,
	platform.CursorShapeText:                     wayland.CursorShapeText,
	platform.CursorShapeCrosshair:                wayland.CursorShapeCrosshair,
	platform.CursorShapeMove:                     wayland.CursorShapeMove,
	platform.CursorShapeResizeNorthSouth:         wayland.CursorShapeNorthSouth,
	platform.CursorShapeResizeEastWest:           wayland.CursorShapeEastWest,
	platform.CursorShapeResizeNorthwestSoutheast: wayland.CursorShapeNorthwestSoutheast,
	platform.CursorShapeResizeNortheastSouthwest: wayland.CursorShapeNortheastSouthwest,
	platform.CursorShapeNotAllowed:               wayland.CursorShapeNotAllowed,
	platform.CursorShapeWait:                     wayland.CursorShapeWait,
}

// waylandCursorNames is the file name of each of platform's shapes' cursor
// in a cursor theme: its CSS name, which current themes use, then the X
// cursor font's, which older themes and libwayland-cursor's built-in
// cursors use.
var waylandCursorNames = [...][2]string{
	platform.CursorShapeDefault:                  {"default", "left_ptr"},
	platform.CursorShapePointer:                  {"pointer", "hand2"},
	platform.CursorShapeText:                     {"text", "xterm"},
	platform.CursorShapeCrosshair:                {"crosshair", "cross"},
	platform.CursorShapeMove:                     {"move", "fleur"},
	platform.CursorShapeResizeNorthSouth:         {"ns-resize", "sb_v_double_arrow"},
	platform.CursorShapeResizeEastWest:           {"ew-resize", "sb_h_double_arrow"},
	platform.CursorShapeResizeNorthwestSoutheast: {"nwse-resize", "bd_double_arrow"},
	platform.CursorShapeResizeNortheastSouthwest: {"nesw-resize", "fd_double_arrow"},
	platform.CursorShapeNotAllowed:               {"not-allowed", "crossed_circle"},
	platform.CursorShapeWait:                     {"wait", "watch"},
}

// What moving the cursor answers where the plugin cannot, made once.
var (
	errWaylandWarpNotOpen   = errors.New("platformnative: moving the cursor in a window not open")
	errWaylandWarpNoPointer = errors.New("platformnative: moving the cursor: the Wayland compositor offers no pointer")
	errWaylandWarpRefused   = errors.New("platformnative: moving the cursor: the Wayland compositor offers neither pointer-warp nor pointer-constraints")
	errWaylandWarpConfined  = errors.New("platformnative: moving the cursor: a confined cursor moves only through pointer-warp, which the Wayland compositor does not offer")
)

// waylandCursor is what the connection keeps of the cursor: the globals it
// is shown, held and moved through, the pointer's devices of them, the
// theme's cursors, the cursor shown, and the lock a warp left.
type waylandCursor struct {
	// shapeManager, constraints, relativeManager and warp are the globals
	// of cursor-shape-v1, pointer-constraints, relative-pointer and
	// pointer-warp, and shm wl_shm, which the theme's cursors are drawn
	// into, each 0 where the compositor offers none.
	shapeManager    wayland.Proxy
	constraints     wayland.Proxy
	relativeManager wayland.Proxy
	warp            wayland.Proxy
	shm             wayland.Proxy
	// shapeDevice and relative are the pointer's wp_cursor_shape_device_v1
	// and zwp_relative_pointer_v1, while it has one and the compositor
	// offers their global.
	shapeDevice wayland.Proxy
	relative    wayland.Proxy
	// themeName and themeSize are XCURSOR_THEME and XCURSOR_SIZE, read at
	// connect; themes are the theme loaded at each size in pixels asked
	// since, and surface the cursor surface their images are shown on,
	// made where the compositor offers no cursor-shape-v1 and
	// libwayland-cursor loads.
	themeName string
	themeSize int32
	themes    []waylandCursorTheme
	surface   wayland.Proxy
	// shown is the cursor the plugin last gave the pointer, which no client
	// can read back from the compositor.
	shown waylandShownCursor
	// warpLock is the one-shot lock a warp made, kept until gfx's next
	// present has committed its position hint: the pump made after it marks
	// it pumped, and the next destroys it.
	warpLock       wayland.Proxy
	warpLockPumped bool
}

// findTheme answers the theme loaded at size pixels, loading it where none
// is yet, or 0 where it cannot be.
func (cursor *waylandCursor) findTheme(size int32) wayland.CursorTheme {
	for _, loaded := range cursor.themes {
		if loaded.size == size {
			return loaded.theme
		}
	}
	theme := wayland.LoadCursorTheme(cursor.themeName, size, cursor.shm)
	if theme != 0 {
		cursor.themes = append(cursor.themes, waylandCursorTheme{size: size, theme: theme})
	}
	return theme
}

// waylandCursorTheme is the cursor theme loaded at size pixels.
type waylandCursorTheme struct {
	size  int32
	theme wayland.CursorTheme
}

// waylandShownCursor is a cursor the plugin gives the pointer: the shape
// asked, and whether it is visible.
type waylandShownCursor struct {
	shape   platform.CursorShape
	visible bool
}

// setCursor keeps cursor as window's, shows it at once where the pointer is
// in window, and constrains the pointer as its mode asks, which the
// compositor tells as it holds it in force. A mode the compositor cannot
// hold, as where it offers no pointer-constraints or no pointer, stays out
// of force, Normal. A window not open sets nothing.
func (c *waylandConnection) setCursor(window platform.Window, cursor platform.CursorRequest) {
	index := c.findWindow(window)
	if index < 0 {
		return
	}
	c.windows[index].cursor = cursor
	c.constrain(index)
	if c.pointer.inside && c.pointer.window == window {
		c.showCursor()
	}
}

// effectiveCursorMode answers the mode the compositor holds window's cursor
// in, as its constraint's events told: Normal while none holds it.
func (c *waylandConnection) effectiveCursorMode(window platform.Window) platform.CursorMode {
	if index := c.findWindow(window); index >= 0 {
		return c.windows[index].held
	}
	return platform.CursorModeNormal
}

// warpCursor moves the pointer to position in window, through pointer-warp
// where the compositor offers it, and otherwise through a one-shot lock's
// position hint, which gfx's next present commits and the compositor
// follows only as the lock leaves effect. The pointer's motion to it is
// dropped. It answers why it could not move it.
func (c *waylandConnection) warpCursor(window platform.Window, position platform.Point) error {
	index := c.findWindow(window)
	pointer := &c.pointer
	switch {
	case index < 0:
		return errWaylandWarpNotOpen
	case pointer.proxy == 0:
		return errWaylandWarpNoPointer
	case c.cursor.warp != 0:
		wayland.WarpPointer(c.cursor.warp, c.windows[index].surface, pointer.proxy, position.X, position.Y, pointer.serial)
	case c.cursor.constraints == 0:
		return errWaylandWarpRefused
	case c.windows[index].constraint != 0:
		return errWaylandWarpConfined
	default:
		c.releaseWarpLock()
		c.cursor.warpLock = wayland.LockPointer(c.cursor.constraints, c.windows[index].surface, pointer.proxy, true)
		wayland.SetCursorPositionHint(c.cursor.warpLock, position.X, position.Y)
	}
	pointer.warped = true
	pointer.warp = position
	return nil
}

// loadCursorTheme reads the cursor theme's name and size, loads
// libwayland-cursor and makes the cursor surface the theme's images are
// shown on, where the compositor offers no cursor-shape-v1 and offers
// wl_shm. Where the library is missing, the pointer keeps the compositor's
// cursor, hidden as asked.
func (c *waylandConnection) loadCursorTheme() {
	cursor := &c.cursor
	if cursor.shapeManager != 0 || cursor.shm == 0 || wayland.LoadCursorLibrary() != nil {
		return
	}
	cursor.themeName = os.Getenv("XCURSOR_THEME")
	cursor.themeSize = waylandCursorSize
	if size, err := strconv.Atoi(os.Getenv("XCURSOR_SIZE")); err == nil && size > 0 {
		cursor.themeSize = int32(size)
	}
	cursor.themes = make([]waylandCursorTheme, 0, 4)
	cursor.surface = wayland.CreateSurface(c.compositor)
}

// followCursorDevices asks for the pointer's cursor-shape device and
// relative pointer where the compositor offers their globals, as the seat
// gives the pointer.
func (c *waylandConnection) followCursorDevices() {
	cursor := &c.cursor
	if cursor.shapeManager != 0 {
		cursor.shapeDevice = wayland.GetCursorShapeDevice(cursor.shapeManager, c.pointer.proxy)
	}
	if cursor.relativeManager != 0 {
		cursor.relative = wayland.GetRelativePointer(cursor.relativeManager, c.pointer.proxy)
		wayland.Listen(cursor.relative, waylandRelativePointerTag)
	}
}

// releaseCursorDevices lifts every constraint of the pointer and the warp's
// lock, and destroys the pointer's cursor-shape device and relative
// pointer, before the pointer is released.
func (c *waylandConnection) releaseCursorDevices() {
	for index := range c.windows {
		c.windows[index].releaseConstraint()
	}
	c.releaseWarpLock()
	cursor := &c.cursor
	if cursor.shapeDevice != 0 {
		wayland.DestroyCursorShapeDevice(cursor.shapeDevice)
	}
	if cursor.relative != 0 {
		wayland.DestroyRelativePointer(cursor.relative)
	}
	cursor.shapeDevice = 0
	cursor.relative = 0
}

// releaseCursor destroys what the connection keeps of the cursor, the
// pointer's devices released before: the theme's cursors, the cursor
// surface and the globals.
func (c *waylandConnection) releaseCursor() {
	cursor := &c.cursor
	for _, loaded := range cursor.themes {
		loaded.theme.Destroy()
	}
	if cursor.surface != 0 {
		wayland.DestroySurface(cursor.surface)
	}
	if cursor.shapeManager != 0 {
		wayland.DestroyCursorShapeManager(cursor.shapeManager)
	}
	if cursor.constraints != 0 {
		wayland.DestroyPointerConstraints(cursor.constraints)
	}
	if cursor.relativeManager != 0 {
		wayland.DestroyRelativePointerManager(cursor.relativeManager)
	}
	if cursor.warp != 0 {
		wayland.DestroyPointerWarp(cursor.warp)
	}
	if cursor.shm != 0 {
		wayland.Destroy(cursor.shm)
	}
}

// constrain constrains the pointer to the window at index as its request
// asks, while it is shown and the compositor offers pointer-constraints and
// a pointer, persistently, so that the compositor holds it in force
// whenever the window has the focus: a lock for Locked and a confinement
// for Confined. It lifts the constraint it made before where the request
// asks another mode or the window can be constrained no more, and the lock
// a warp left before it makes one, since the compositor takes one
// constraint of the pointer per surface. The cursor a lock lifted hid is
// for its caller to show.
func (c *waylandConnection) constrain(index int) {
	w := &c.windows[index]
	mode := w.cursor.Mode
	if (w.toplevel == 0 && w.libdecorFrame == 0) || c.pointer.proxy == 0 || c.cursor.constraints == 0 {
		mode = platform.CursorModeNormal
	}
	if w.constrained == mode {
		return
	}
	w.releaseConstraint()
	if mode == platform.CursorModeNormal {
		return
	}
	c.releaseWarpLock()
	if mode == platform.CursorModeLocked {
		w.constraint = wayland.LockPointer(c.cursor.constraints, w.surface, c.pointer.proxy, false)
	} else {
		w.constraint = wayland.ConfinePointer(c.cursor.constraints, w.surface, c.pointer.proxy)
	}
	w.constrained = mode
	wayland.Listen(w.constraint, makeWaylandTag(waylandConstraintTag, w.id))
}

// holdCursor follows the constraint of the window at index taking effect,
// or leaving it where held is false, and shows the cursor anew where the
// pointer is in the window, as a lock in force hides it.
func (c *waylandConnection) holdCursor(index int, held bool) {
	w := &c.windows[index]
	w.held = platform.CursorModeNormal
	if held {
		w.held = w.constrained
	}
	if c.pointer.inside && c.pointer.window == w.window {
		c.showCursor()
	}
}

// moveLockedPointer reports the mouse's motion by delta, its unaccelerated
// relative motion, as a move of the pointer kept where it is, where the
// pointer is in a window whose lock is in force: the compositor moves a
// locked pointer no more, and tells its motion through relative-pointer
// alone.
func (c *waylandConnection) moveLockedPointer(delta platform.Point) {
	if !c.pointerLocked() {
		return
	}
	pointer := &c.pointer
	c.keyboard.appendInput(input.Change{Kind: input.ChangePointerMove, Window: pointer.window, Position: pointer.position, PointerDelta: delta})
}

// pointerLocked answers whether the pointer is in a window whose lock is in
// force.
func (c *waylandConnection) pointerLocked() bool {
	index := c.findWindow(c.pointer.window)
	return c.pointer.inside && index >= 0 && c.windows[index].held == platform.CursorModeLocked
}

// showCursor gives the pointer the cursor of the window it is in, as the
// window's request asks: none where the request hides it or the window's
// lock is in force, and otherwise its shape, through cursor-shape-v1 where
// the compositor offers it, and otherwise as the theme's image on the
// cursor surface, at the window's scale. It keeps what it gave for the
// driver, also where the seat has no pointer to give it to.
func (c *waylandConnection) showCursor() {
	pointer := &c.pointer
	index := c.findWindow(pointer.window)
	if !pointer.inside || index < 0 {
		return
	}
	w := &c.windows[index]
	shown := waylandShownCursor{shape: w.cursor.Shape, visible: !w.cursor.Hidden && w.held != platform.CursorModeLocked}
	if int(shown.shape) >= len(waylandCursorShapes) {
		shown.shape = platform.CursorShapeDefault
	}
	c.cursor.shown = shown
	switch {
	case pointer.proxy == 0:
	case !shown.visible:
		wayland.SetCursor(pointer.proxy, pointer.serial, 0, 0, 0)
	case c.cursor.shapeDevice != 0:
		wayland.SetCursorShape(c.cursor.shapeDevice, pointer.serial, waylandCursorShapes[shown.shape])
	case c.cursor.surface != 0:
		c.showThemeCursor(shown.shape, c.scaleOf(w))
	}
}

// showThemeCursor shows the theme's cursor of shape on the cursor surface
// and gives it the pointer, at scale, the window's: its image is read at
// the theme's size times the scale rounded up, and shown at that buffer
// scale, or at 1 where its size is no multiple of it. A shape the theme has
// no cursor of shows its default cursor, and a theme with neither leaves
// the cursor as it is.
func (c *waylandConnection) showThemeCursor(shape platform.CursorShape, scale float32) {
	cursor := &c.cursor
	bufferScale := max(int32(math.Ceil(float64(scale))), 1)
	theme := cursor.findTheme(cursor.themeSize * bufferScale)
	if theme == 0 {
		return
	}
	image, found := findCursorImage(theme, shape)
	if !found {
		return
	}
	if image.Width%bufferScale != 0 || image.Height%bufferScale != 0 {
		bufferScale = 1
	}
	wayland.SetBufferScale(cursor.surface, bufferScale)
	wayland.AttachBuffer(cursor.surface, image.Buffer)
	wayland.Damage(cursor.surface, image.Width/bufferScale, image.Height/bufferScale)
	wayland.Commit(cursor.surface)
	wayland.SetCursor(c.pointer.proxy, c.pointer.serial, cursor.surface, image.HotspotX/bufferScale, image.HotspotY/bufferScale)
}

// releaseWarpLock destroys the one-shot lock a warp left, where there is
// one.
func (c *waylandConnection) releaseWarpLock() {
	if c.cursor.warpLock != 0 {
		wayland.DestroyLockedPointer(c.cursor.warpLock)
	}
	c.cursor.warpLock = 0
	c.cursor.warpLockPumped = false
}

// ageWarpLock destroys the one-shot lock a warp left at the second pump
// after it, once gfx's present between them has committed its position
// hint: the pump of the run that made it, which platform applies its
// requests before, marks it pumped.
func (c *waylandConnection) ageWarpLock() {
	switch {
	case c.cursor.warpLock == 0:
	case c.cursor.warpLockPumped:
		c.releaseWarpLock()
	default:
		c.cursor.warpLockPumped = true
	}
}

// releaseConstraint lifts the window's constraint, where it has one, which
// holds its cursor in no mode then.
func (w *waylandWindow) releaseConstraint() {
	switch w.constrained {
	case platform.CursorModeLocked:
		wayland.DestroyLockedPointer(w.constraint)
	case platform.CursorModeConfined:
		wayland.DestroyConfinedPointer(w.constraint)
	}
	w.constraint = 0
	w.constrained = platform.CursorModeNormal
	w.held = platform.CursorModeNormal
}

// findCursorImage answers theme's image of shape's cursor, by its CSS name
// or its X cursor font name, or where theme has neither, of the default
// cursor's, and false where it has none of them.
func findCursorImage(theme wayland.CursorTheme, shape platform.CursorShape) (wayland.CursorImage, bool) {
	for _, names := range [...][2]string{waylandCursorNames[shape], waylandCursorNames[platform.CursorShapeDefault]} {
		for _, name := range names {
			if image, found := theme.Image(name); found {
				return image, true
			}
		}
	}
	return wayland.CursorImage{}, false
}
