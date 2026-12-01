package storefront

// TextFieldBounds is where the player is typing, so that the on-screen
// keyboard opens where it does not cover it. It is in platform's framebuffer
// space, in pixels from the top left corner of the window the player is
// typing in; a game using ui multiplies by the window's scale. No window is
// named, since a storefront's keyboard takes none.
type TextFieldBounds struct {
	X, Y, Width, Height int
}
