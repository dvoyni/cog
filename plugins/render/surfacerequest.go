package render

// SurfaceRequest is what Surface.Request asks every window's surface to be
// configured with, from the next configure on. A part a surface cannot
// honour falls back, with an error logged: the format to zero's and the
// present mode to PresentModeFifo. Inventory.FramebufferFormat answers the
// format each window got.
type SurfaceRequest struct {
	// Format is the framebuffer's format; zero is TextureFormatBGRA8Unorm
	// where the surface offers it, else the first format it offers, as
	// Android's TextureFormatRGBA8Unorm; either leaves sRGB encoding to the
	// last pass. TextureFormatBGRA8UnormSrgb is honoured where the backend's
	// surfaces offer it; gogpu's offer the one format gogpu chose for the
	// window.
	Format TextureFormat
	// PresentMode is the present mode; zero is PresentModeFifo. gogpu's
	// surfaces offer Fifo alone.
	PresentMode PresentMode
}
