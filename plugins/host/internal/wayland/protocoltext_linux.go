//go:build amd64 || arm64

package wayland

import "unsafe"

// What the package's users read of text-input-unstable-v3, and the
// requests the package sends of it, as the protocol's XML numbers them.
const (
	textInputManagerDestroy      = 0
	textInputManagerGetTextInput = 1

	textInputDestroy            = 0
	textInputEnable             = 1
	textInputDisable            = 2
	textInputSetCursorRectangle = 6
	textInputCommit             = 7

	// The events of zwp_text_input_v3: the seat's text input entering a
	// surface and leaving it, the input method's preedit, its text
	// committed, the text it deletes around the cursor, and done, which
	// applies the ones before it.
	TextInputEnter                 = 0
	TextInputLeave                 = 1
	TextInputPreeditString         = 2
	TextInputCommitString          = 3
	TextInputDeleteSurroundingText = 4
	TextInputDone                  = 5
)

// The text-input-unstable-v3 interfaces, built in Go at version 1 as
// xdg-shell's are. Their events' object arguments, a surface, name no
// interface, which libwayland then does not check.
var (
	TextInputManagerInterface = Interface(uintptr(unsafe.Pointer(&textProtocols.manager)))
	TextInputInterface        = Interface(uintptr(unsafe.Pointer(&textProtocols.textInput)))
)

// textProtocols holds text-input-unstable-v3's tables, as xdgShell holds
// xdg-shell's.
var textProtocols struct {
	managerRequests    [2]message
	textInputRequests  [8]message
	textInputEvents    [6]message
	manager, textInput interfaceTable
}

// init fills the tables in place.
func init() {
	p := &textProtocols
	p.managerRequests = [2]message{makeMessage("destroy\x00", "\x00"), makeMessage("get_text_input\x00", "no\x00")}
	p.textInputRequests = [8]message{
		makeMessage("destroy\x00", "\x00"),
		makeMessage("enable\x00", "\x00"),
		makeMessage("disable\x00", "\x00"),
		makeMessage("set_surrounding_text\x00", "sii\x00"),
		makeMessage("set_text_change_cause\x00", "u\x00"),
		makeMessage("set_content_type\x00", "uu\x00"),
		makeMessage("set_cursor_rectangle\x00", "iiii\x00"),
		makeMessage("commit\x00", "\x00"),
	}
	p.textInputEvents = [6]message{
		makeMessage("enter\x00", "o\x00"),
		makeMessage("leave\x00", "o\x00"),
		makeMessage("preedit_string\x00", "?sii\x00"),
		makeMessage("commit_string\x00", "?s\x00"),
		makeMessage("delete_surrounding_text\x00", "uu\x00"),
		makeMessage("done\x00", "u\x00"),
	}
	p.manager = makeInterfaceTable("zwp_text_input_manager_v3\x00", 1, p.managerRequests[:], nil)
	p.textInput = makeInterfaceTable("zwp_text_input_v3\x00", 1, p.textInputRequests[:], p.textInputEvents[:])
}

// GetTextInput asks manager for the zwp_text_input_v3 of seat, and answers
// it.
func GetTextInput(manager, seat Proxy) Proxy {
	requestArguments[0] = 0
	requestArguments[1] = uint64(seat)
	return marshal(manager, textInputManagerGetTextInput, TextInputInterface, Version(manager))
}

// EnableTextInput asks for textInput's input method on the surface it
// entered, from its next commit, the state given before reset.
func EnableTextInput(textInput Proxy) { marshal(textInput, textInputEnable, 0, 0) }

// DisableTextInput gives up textInput's input method, from its next commit.
func DisableTextInput(textInput Proxy) { marshal(textInput, textInputDisable, 0, 0) }

// SetTextInputCursorRectangle tells the input method where the text's
// cursor is, x, y, width and height in the surface's coordinates, for its
// candidates to sit beside, from textInput's next commit.
func SetTextInputCursorRectangle(textInput Proxy, x, y, width, height int32) {
	requestArguments[0] = uint64(uint32(x))
	requestArguments[1] = uint64(uint32(y))
	requestArguments[2] = uint64(uint32(width))
	requestArguments[3] = uint64(uint32(height))
	marshal(textInput, textInputSetCursorRectangle, 0, 0)
}

// CommitTextInput applies textInput's state requested since its last
// commit.
func CommitTextInput(textInput Proxy) { marshal(textInput, textInputCommit, 0, 0) }

// DestroyTextInput destroys textInput.
func DestroyTextInput(textInput Proxy) { destroy(textInput, textInputDestroy) }

// DestroyTextInputManager destroys manager.
func DestroyTextInputManager(manager Proxy) { destroy(manager, textInputManagerDestroy) }
