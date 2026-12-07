//go:build amd64 || arm64

package platformnative

import (
	"errors"
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/x11"
)

// x11CursorShape is how a shape's cursor is found: by its name in a cursor
// theme, CSS's, else by the name older themes give it, the core cursor
// font's, else as that font's glyph, as SDL finds it.
type x11CursorShape struct {
	name, legacyName string
	glyph            uint16
}

// x11CursorShapes is how each of platform's shapes' cursor is found.
var x11CursorShapes = [...]x11CursorShape{
	platform.CursorShapeDefault:                  {"default", "left_ptr", 68},
	platform.CursorShapePointer:                  {"pointer", "hand2", 60},
	platform.CursorShapeText:                     {"text", "xterm", 152},
	platform.CursorShapeCrosshair:                {"crosshair", "tcross", 130},
	platform.CursorShapeMove:                     {"move", "fleur", 52},
	platform.CursorShapeResizeNorthSouth:         {"ns-resize", "sb_v_double_arrow", 116},
	platform.CursorShapeResizeEastWest:           {"ew-resize", "sb_h_double_arrow", 108},
	platform.CursorShapeResizeNorthwestSoutheast: {"nwse-resize", "top_left_corner", 134},
	platform.CursorShapeResizeNortheastSouthwest: {"nesw-resize", "top_right_corner", 136},
	platform.CursorShapeNotAllowed:               {"not-allowed", "pirate", 88},
	platform.CursorShapeWait:                     {"wait", "watch", 150},
}

// x11BlankCursorName is the name of the cursor that shows nothing, CSS's
// for no cursor.
const x11BlankCursorName = "none"

// x11BlankBitmap is the pixels of the blank cursor's 1x1 bitmap, its row
// padded to four bytes: none set, so that its mask shows nothing.
var x11BlankBitmap [4]byte

// errX11CursorWindowNotOpen is what moving the cursor answers for a window
// not open.
var errX11CursorWindowNotOpen = errors.New("platformnative: moving the cursor in a window not open")

// x11Cursor is what X11's connection keeps of the cursor across its windows:
// how its shapes are found and the cursors made of them, the window the
// pointer is grabbed to and whether it is locked there, and where the last
// warp went. Each window's request and the cursor it shows are its
// x11Window's.
type x11Cursor struct {
	// theme is the theme the root's RESOURCE_MANAGER names, as last read.
	theme x11CursorTheme
	// pictureFormat is RENDER's ARGB32 format a theme's cursors are made
	// in, 0 where the server has no RENDER, which leaves the core cursor
	// font's.
	pictureFormat uint32
	// shapes are the cursor made of each shape, blank the one that shows
	// nothing, and font the core cursor font, each made as it is first
	// needed, 0 until then.
	shapes [len(x11CursorShapes)]uint32
	blank  uint32
	font   uint32
	// frames, frameCursors and frameDelays hold a cursor file's frames as
	// they are made into a cursor, kept for their storage.
	frames       []xcursorFrame
	frameCursors []uint32
	frameDelays  []uint32
	// held is the XID of the window the pointer is grabbed to, the grab in
	// force, and grabbing that of the window a grab was asked for whose
	// answer has not come, each 0 while none is.
	held, grabbing uint32
	// locked is whether held is locked: the cursor hidden, and the mouse's
	// raw motion selected and reported as held's motion.
	locked bool
	// lockX and lockY are where the pointer was in held as the lock came in
	// force, in pixels, which it is put back to as the lock ends, and
	// lockPlaced whether the server has told it.
	lockX, lockY int16
	lockPlaced   bool
	// absolutePointers are the master pointers that report where they are
	// rather than how they moved, as the server told as the lock came in
	// force, whose raw motion moves no locked window.
	absolutePointers []uint16
	// warped is whether a warp's motion is still to come, to warpX, warpY
	// in the window whose XID is warpWindow, in pixels.
	warped       bool
	warpWindow   uint32
	warpX, warpY int16
}

// startCursor reads, as the connection starts, waiting for the server's
// answer, RENDER's ARGB32 picture format, which a theme's cursors are made
// in. The theme is read from the root's RESOURCE_MANAGER with the scale.
func (c *x11Connection) startCursor() error {
	if !c.conn.Extensions().Render.Present {
		return nil
	}
	if err := c.conn.QueryPictFormats(func(_ uint64, reply []byte) { c.cursor.pictureFormat, _ = x11.ARGB32FormatOf(reply) }, 0); err != nil {
		return err
	}
	return c.conn.Sync()
}

// setCursor keeps request for window, the window's cursor showing as it
// asks while the pointer is in it, and holds the cursor as its mode asks
// while window has the focus.
func (c *x11Connection) setCursor(window platform.Window, request platform.CursorRequest) {
	index := c.findWindow(window)
	if c.conn == nil || index < 0 {
		return
	}
	c.windows[index].cursor = request
	c.showWindowCursor(index)
	c.holdCursor()
}

// effectiveCursorMode answers the mode of window's request while the
// pointer is grabbed to window, and Normal otherwise: while window lacks the
// focus, and while the server refused the grab or has yet to answer it.
func (c *x11Connection) effectiveCursorMode(window platform.Window) platform.CursorMode {
	index := c.findWindow(window)
	if index < 0 || c.windows[index].id != c.cursor.held {
		return platform.CursorModeNormal
	}
	return c.windows[index].cursor.Mode
}

// setCursorPosition warps the pointer to position in window, in pixels at
// the window's scale, the cursor hidden around the warp on XWayland, which
// moves its pointer only where the cursor is hidden, as SDL does, and keeps
// where it went, so that the motion the warp makes is dropped. It answers
// why it could not.
func (c *x11Connection) setCursorPosition(window platform.Window, position platform.Point) error {
	if c.conn == nil {
		return errX11NotConnected
	}
	index := c.findWindow(window)
	if index < 0 {
		return errX11CursorWindowNotOpen
	}
	warped := &c.windows[index]
	scale := float64(warped.scale)
	x := int16(math.Round(float64(position.X) * scale))
	y := int16(math.Round(float64(position.Y) * scale))
	extensions := c.conn.Extensions()
	hide := extensions.XWayland.Present && extensions.XFixes.Present && !(c.cursor.locked && warped.id == c.cursor.held)
	if hide {
		_ = c.conn.HideCursor(warped.id)
	}
	if err := c.conn.WarpPointer(warped.id, x, y); err != nil {
		return fmt.Errorf("platformnative: moving the cursor: %w", err)
	}
	if hide {
		_ = c.conn.ShowCursor(warped.id)
	}
	c.cursor.warped = true
	c.cursor.warpWindow = warped.id
	c.cursor.warpX = x
	c.cursor.warpY = y
	return nil
}

// dropsWarpMotion answers whether a motion of the pointer to x, y in the
// window whose XID is id, in pixels, is the one the last warp made, which
// is then no longer to come.
func (c *x11Connection) dropsWarpMotion(id uint32, x, y float64) bool {
	cursor := &c.cursor
	if !cursor.warped || id != cursor.warpWindow || int16(math.Round(x)) != cursor.warpX || int16(math.Round(y)) != cursor.warpY {
		return false
	}
	cursor.warped = false
	return true
}

// holdCursor holds the pointer as the request of the window with the focus
// asks, where it asks Confined or Locked, and lets it go otherwise, as it
// does for a window closed: a grab confining it to the window, asked again
// at each call while the server refuses it, its answer decoded by
// receiveGrab, and, for Locked, the cursor hidden and the mouse's raw
// motion reported as the window's. Where the server has no XInput 2, a lock
// is refused. The pump calls it after reading, as the focus moves.
func (c *x11Connection) holdCursor() {
	target := slices.IndexFunc(c.windows, func(open x11Window) bool {
		return open.focused && (open.cursor.Mode == platform.CursorModeConfined ||
			open.cursor.Mode == platform.CursorModeLocked && c.conn.Extensions().XInput.Present)
	})
	cursor := &c.cursor
	if cursor.held != 0 && (target < 0 || c.windows[target].id != cursor.held) {
		c.releaseCursor()
	}
	switch {
	case target < 0:
	case cursor.held == 0:
		if cursor.grabbing == 0 && c.conn.GrabPointer(c.windows[target].id, c.readHandler, x11ReadGrab<<x11ReadShift|uint64(c.windows[target].id)) == nil {
			cursor.grabbing = c.windows[target].id
		}
	case c.windows[target].cursor.Mode == platform.CursorModeLocked && !cursor.locked:
		c.lockCursor(target)
	case c.windows[target].cursor.Mode != platform.CursorModeLocked && cursor.locked:
		c.unlockCursor()
	}
}

// receiveGrab handles reply, to a grab of the pointer to the window whose
// XID is id: the window is held where the server took it, which the next
// holdCursor lets go again where the window no longer asks it, and
// otherwise asks again.
func (c *x11Connection) receiveGrab(id uint32, reply []byte) {
	c.cursor.grabbing = 0
	if x11.GrabStatusOf(reply) == x11.GrabSuccess {
		c.cursor.held = id
	}
}

// receiveLockPlace handles reply, to a read of where the pointer is in the
// window whose XID is id as its lock came in force: it keeps it, to put the
// pointer back there as the lock ends, while that lock holds.
func (c *x11Connection) receiveLockPlace(id uint32, reply []byte) {
	cursor := &c.cursor
	if x, y, ok := x11.PointerInWindow(reply); ok && cursor.locked && id == cursor.held {
		cursor.lockX = x
		cursor.lockY = y
		cursor.lockPlaced = true
	}
}

// lockCursor locks the pointer in the window at index, which it is grabbed
// to: it hides the cursor there, with XFixes too, by which XWayland locks
// its pointer, selects the mouse's raw motion, and asks where the pointer
// is, to put it back there as the lock ends, and which master pointers
// report where they are.
func (c *x11Connection) lockCursor(index int) {
	cursor := &c.cursor
	id := c.windows[index].id
	cursor.locked = true
	cursor.lockPlaced = false
	c.showWindowCursor(index)
	// The requests fail only where the connection has, which the next Poll
	// reports.
	if c.conn.Extensions().XFixes.Present {
		_ = c.conn.HideCursor(id)
	}
	_ = c.conn.SelectRawMotion(c.conn.Setup().Screen.Root, true)
	_ = c.conn.QueryPointer(id, c.readHandler, x11ReadLockPlace<<x11ReadShift|uint64(id))
	_ = c.conn.QueryMasterDevices(c.readHandler, x11ReadPointerAxes<<x11ReadShift)
}

// unlockCursor ends the lock of the pointer in the window it is grabbed to,
// keeping the grab: the mouse's raw motion no longer selected, the cursor
// shown again and put back where it was as the lock came in force, unless
// the window is gone.
func (c *x11Connection) unlockCursor() {
	cursor := &c.cursor
	cursor.locked = false
	_ = c.conn.SelectRawMotion(c.conn.Setup().Screen.Root, false)
	index := c.findWindowByID(cursor.held)
	if index < 0 {
		return
	}
	if c.conn.Extensions().XFixes.Present {
		_ = c.conn.ShowCursor(cursor.held)
	}
	if cursor.lockPlaced {
		_ = c.conn.WarpPointer(cursor.held, cursor.lockX, cursor.lockY)
	}
	c.showWindowCursor(index)
}

// releaseCursor lets the pointer go, unlocked first where it is locked.
func (c *x11Connection) releaseCursor() {
	if c.cursor.locked {
		c.unlockCursor()
	}
	_ = c.conn.UngrabPointer()
	c.cursor.held = 0
}

// receiveRawMotion handles packet, an XInput 2 raw motion, while the
// pointer is locked in a window with the focus: the window's pointer move
// by the mouse's own motion, in window space at the window's scale, where
// the master pointer reports how it moved rather than where it is.
func (c *x11Connection) receiveRawMotion(packet []byte) {
	cursor := &c.cursor
	if !cursor.locked {
		return
	}
	index := c.findWindowByID(cursor.held)
	if index < 0 || !c.windows[index].focused {
		return
	}
	motion := x11.RawMotionOf(packet)
	if motion.X == 0 && motion.Y == 0 || slices.Contains(cursor.absolutePointers, motion.Device) {
		return
	}
	locked := &c.windows[index]
	c.inputChanges = append(c.inputChanges, input.Change{
		Kind:         input.ChangePointerMove,
		Window:       locked.window,
		PointerDelta: platform.Point{X: float32(motion.X) / locked.scale, Y: float32(motion.Y) / locked.scale},
	})
}

// showWindowCursor sets the cursor the window at index shows, where it
// changed: none while its request hides it or it is locked, and its shape's
// otherwise.
func (c *x11Connection) showWindowCursor(index int) {
	shown := &c.windows[index]
	var cursor uint32
	if shown.cursor.Hidden || c.cursor.locked && shown.id == c.cursor.held {
		cursor = c.makeBlankCursor()
	} else {
		cursor = c.makeShapeCursor(shown.cursor.Shape)
	}
	if cursor != shown.shownCursor {
		// It fails only where the connection has, which the next Poll
		// reports.
		_ = c.conn.SetWindowCursor(shown.id, cursor)
		shown.shownCursor = cursor
	}
}

// makeShapeCursor answers the cursor of shape, Default for a shape platform
// has not, made the first time it is asked for: the theme's, read from its
// file and made with RENDER, an animated cursor where the file has several
// frames of the size picked, else the core cursor font's glyph, as SDL
// falls back to it. It is named its CSS name, as libXcursor names a theme's
// cursors. It answers 0, the parent's cursor, where it could not be made.
// The first time, it allocates, reading the file.
func (c *x11Connection) makeShapeCursor(shape platform.CursorShape) uint32 {
	if int(shape) >= len(x11CursorShapes) {
		shape = platform.CursorShapeDefault
	}
	cursor := &c.cursor
	if cursor.shapes[shape] != 0 {
		return cursor.shapes[shape]
	}
	found := x11CursorShapes[shape]
	cursor.frames = cursor.frames[:0]
	if cursor.pictureFormat != 0 {
		content := cursor.theme.readFile(found.name)
		if content == nil {
			content = cursor.theme.readFile(found.legacyName)
		}
		cursor.frames = readXcursorFrames(content, cursor.theme.size, cursor.frames)
	}
	made := c.makeFramesCursor(cursor.frames)
	if made == 0 {
		made = c.makeGlyphCursor(found.glyph)
	}
	if made != 0 {
		_ = c.conn.SetCursorName(made, found.name)
	}
	cursor.shapes[shape] = made
	return made
}

// makeFramesCursor answers a cursor of frames, a cursor file's, made with
// RENDER: the one frame's, or one showing each in turn, and 0 where there
// are none or it could not be made.
func (c *x11Connection) makeFramesCursor(frames []xcursorFrame) uint32 {
	if len(frames) == 0 {
		return 0
	}
	if len(frames) == 1 {
		return c.makeFrameCursor(frames[0])
	}
	cursor := &c.cursor
	cursor.frameCursors = cursor.frameCursors[:0]
	cursor.frameDelays = cursor.frameDelays[:0]
	for _, frame := range frames {
		made := c.makeFrameCursor(frame)
		if made == 0 {
			break
		}
		cursor.frameCursors = append(cursor.frameCursors, made)
		cursor.frameDelays = append(cursor.frameDelays, frame.delay)
	}
	var animated [1]uint32
	if len(cursor.frameCursors) == len(frames) && c.newIDs(animated[:]) {
		// It fails only where the connection has, which the next Poll
		// reports.
		_ = c.conn.CreateAnimatedCursor(animated[0], cursor.frameCursors, cursor.frameDelays)
	}
	// The animated cursor keeps the frames it shows.
	for _, made := range cursor.frameCursors {
		_ = c.conn.FreeCursor(made)
		c.conn.FreeID(made)
	}
	return animated[0]
}

// makeFrameCursor answers a cursor of frame, made with RENDER: its pixels
// written into a 32-bit pixmap, read as a picture in ARGB32, which the
// cursor is made of, the pixmap and the picture freed after. It answers 0
// where it could not be made. A server's image byte order is taken as
// little-endian, as on every machine Linux runs a desktop on.
func (c *x11Connection) makeFrameCursor(frame xcursorFrame) uint32 {
	var ids [4]uint32
	if !c.newIDs(ids[:]) {
		return 0
	}
	pixmap := ids[0]
	gc := ids[1]
	picture := ids[2]
	cursor := ids[3]
	// The requests fail only where the connection has, which the next Poll
	// reports.
	_ = c.conn.CreatePixmap(pixmap, c.conn.Setup().Screen.Root, 32, frame.width, frame.height)
	_ = c.conn.CreateGC(gc, pixmap)
	_ = c.conn.PutImage(pixmap, gc, 32, frame.width, frame.pixels)
	_ = c.conn.FreeGC(gc)
	_ = c.conn.CreatePicture(picture, pixmap, c.cursor.pictureFormat)
	_ = c.conn.CreatePictureCursor(cursor, picture, frame.hotX, frame.hotY)
	_ = c.conn.FreePicture(picture)
	_ = c.conn.FreePixmap(pixmap)
	c.conn.FreeID(gc)
	c.conn.FreeID(picture)
	c.conn.FreeID(pixmap)
	return cursor
}

// makeGlyphCursor answers a cursor of the core cursor font's glyph, the
// font opened the first time, and 0 where it could not be made.
func (c *x11Connection) makeGlyphCursor(glyph uint16) uint32 {
	cursor := &c.cursor
	if cursor.font == 0 {
		font, err := c.conn.NewID()
		if err != nil {
			return 0
		}
		_ = c.conn.OpenFont(font, "cursor")
		cursor.font = font
	}
	made, err := c.conn.NewID()
	if err != nil {
		return 0
	}
	_ = c.conn.CreateGlyphCursor(made, cursor.font, glyph)
	return made
}

// makeBlankCursor answers the cursor that shows nothing, made the first
// time as SDL makes it, of a 1x1 bitmap that is both its source and its
// mask, none of whose pixels is set, and named "none". It answers 0, the
// parent's cursor, where it could not be made.
func (c *x11Connection) makeBlankCursor() uint32 {
	cursor := &c.cursor
	if cursor.blank != 0 {
		return cursor.blank
	}
	var ids [3]uint32
	if !c.newIDs(ids[:]) {
		return 0
	}
	bitmap := ids[0]
	gc := ids[1]
	blank := ids[2]
	_ = c.conn.CreatePixmap(bitmap, c.conn.Setup().Screen.Root, 1, 1, 1)
	_ = c.conn.CreateGC(gc, bitmap)
	_ = c.conn.PutImage(bitmap, gc, 1, 1, x11BlankBitmap[:])
	_ = c.conn.FreeGC(gc)
	_ = c.conn.CreatePixmapCursor(blank, bitmap, bitmap)
	_ = c.conn.FreePixmap(bitmap)
	_ = c.conn.SetCursorName(blank, x11BlankCursorName)
	c.conn.FreeID(gc)
	c.conn.FreeID(bitmap)
	cursor.blank = blank
	return blank
}

// newIDs fills ids with resource IDs NewID answers, and answers whether it
// could, giving back the IDs it took where one ran out.
func (c *x11Connection) newIDs(ids []uint32) bool {
	for i := range ids {
		id, err := c.conn.NewID()
		if err != nil {
			for _, taken := range ids[:i] {
				c.conn.FreeID(taken)
			}
			return false
		}
		ids[i] = id
	}
	return true
}
