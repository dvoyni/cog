package canvas

import "errors"

// ReportKind names what kind of mistake a Report is, for a test to name the
// reports it expects.
type ReportKind uint8

const (
	// ReportKindRecordedOutsideFrame is an entry recorded or a camera set
	// while no frame is recording: by a task on another beat, or by one
	// hung off render.FrameEvent that runs once canvas's drawing has begun.
	// It is reported once for each task.
	ReportKindRecordedOutsideFrame ReportKind = iota + 1
	// ReportKindCameraTargetRefused is a camera naming both a window and a
	// texture, or a texture render does not hold, which is skipped. It is
	// reported once for each target.
	ReportKindCameraTargetRefused
	// ReportKindPixelPerfectStretch is a pixel-perfect camera's FitStretch,
	// whose pixels would not be square, which is drawn as FitInscribe. It
	// is reported once.
	ReportKindPixelPerfectStretch
	// ReportKindImageOptionsIgnored is an image ImageFromFile or
	// ImageFromTexture was given more than one set of options for, drawn
	// with the first. It is reported once for each path or texture, at the
	// image's first draw, and again after the path is unloaded.
	ReportKindImageOptionsIgnored
	// ReportKindAtlasFull is a sprite atlas at its ceiling of pages, every
	// image it holds drawn this frame, so an image that fits on none of its
	// pages is drawn from a texture of its own; or the glyph atlas at its
	// ceiling, every glyph it holds drawn this frame, or of pages too small
	// for a glyph's field, which then draws nothing. It is reported once for
	// each atlas.
	ReportKindAtlasFull
	// ReportKindImageHeaderUnread is an image whose file's header
	// Assets.ImageSize could not read, which it answered false. It is
	// reported once for each path, until the path is unloaded.
	ReportKindImageHeaderUnread
	// ReportKindAtlasPageSizeRaised is a Config.AtlasPageSize that is no
	// multiple of the atlas grid Config.MipLevels sets holding the white texel's
	// cell, one texel rounded up to the atlas grid and its gutter, so pages are
	// made the next side that is instead. It is reported once, as canvas
	// starts.
	ReportKindAtlasPageSizeRaised
	// ReportKindMipLevelsLowered is a Config.MipLevels of more than 12,
	// whose smallest page would pass WebGPU's default limit of 8192 texels
	// on a texture's side, so pages are made of 12 levels instead. It is
	// reported once, as canvas starts.
	ReportKindMipLevelsLowered
	// ReportKindFrameOutOfBounds is an image whose ImageOptions.SourceRect
	// reaches past its file or texture, or holds no texel of a frame, or a
	// sprite's Frame past its image's sheet's last, which draws nothing. It
	// is reported once for each path or texture, and again after the path
	// is unloaded.
	ReportKindFrameOutOfBounds
	// ReportKindImageTextureRefused is an image ImageFromTexture made of a
	// texture render does not hold at the image's first draw, the zero
	// Texture among them, which draws nothing. It is reported once for each
	// texture.
	ReportKindImageTextureRefused
	// ReportKindConverterRefused is an image given a Converter that is not
	// comparable, or an image of a render texture given one, which is
	// drawn unconverted. It is reported once for each path or texture, at
	// the image's first draw, and again after the path is unloaded.
	ReportKindConverterRefused
	// ReportKindMaterialNotHeld is a Material canvas does not hold, never
	// made by Assets.MakeMaterial or released, that an entry is drawn with,
	// whose entry is skipped, or that is released or has a parameter set;
	// or the default material, the zero Material, released or given a
	// parameter, which are canvas's. It is reported once for each material.
	ReportKindMaterialNotHeld
	// ReportKindArgumentRefused is an entry's material argument of another
	// type than its material's, or given a material that takes none, the
	// default material among them, whose entry is skipped. It is reported
	// once for each material and type.
	ReportKindArgumentRefused
	// ReportKindArgumentLayoutMismatch is a material's argument type whose
	// layout does not match its shader's struct Argument, as render's
	// Inventory.CheckLayout checks it, whose entries are skipped. It is
	// reported once for each shader and type, as the material is made.
	ReportKindArgumentLayoutMismatch
	// ReportKindSliceLengthsDiffer is a bulk call given parallel slices of
	// different lengths, such as DrawSpritesWith's sprites and arguments,
	// which records none of them. It is reported once for each command list.
	ReportKindSliceLengthsDiffer
	// ReportKindFontNotLoaded is a font file a font set names that fails
	// to read or parse as it is made, or whose collection has no font at its
	// Index: the set is made without it, and a failed default font replaced
	// by canvas's JetBrains Mono. It is reported once for the font's path.
	ReportKindFontNotLoaded
	// ReportKindFontSetNotHeld is a FontSet canvas does not hold, never made
	// or destroyed, which is measured with the default set, or the default
	// set given to WriteFontLibrary.DestroyFontSet, which is never destroyed. It
	// is reported once for the set.
	ReportKindFontSetNotHeld
	// ReportKindVariationIgnored is a font's font.Variation of the zero Axis
	// and a non-zero Value, such as font.AxisTagFromName answers for a name
	// of other than four bytes, which names no axis and is ignored. It is
	// reported once for the font's path as its set is made.
	ReportKindVariationIgnored
	// ReportKindCharacterMissing is a character laid out in a font set none
	// of whose fonts has it, neither its language's, nor its default font,
	// nor any other, which is drawn as the default font's missing-glyph box.
	// It is reported once for the set.
	ReportKindCharacterMissing
	// ReportKindIconNotRegistered is an icon a run of text names under a
	// name no icon is registered under, which is drawn as the default
	// font's missing-glyph box. It is reported once for the name.
	ReportKindIconNotRegistered
	// ReportKindIconRefused is an icon WriteFontLibrary.RegisterIcon
	// refused, its name left unregistered: an image of a render texture or
	// of linear colour, which the text material cannot draw from the sRGB
	// sprite atlas, or one whose file's header cannot be read or whose frame
	// does not lie within its file. It is reported once for the name.
	ReportKindIconRefused
	// ReportKindMarkupMalformed is a run of text whose Markup is set and
	// whose String does not parse as markup, drawn as written, reported
	// once for the string.
	ReportKindMarkupMalformed
	// ReportKindBoundsMissing is a per-frame mesh given to DrawTriangles
	// with zero bounds, which records nothing, so forgetting them shows at
	// once rather than as a mesh vanishing when its origin leaves the view.
	// It is reported once for each command list.
	ReportKindBoundsMissing
	// ReportKindMeshFileNotLoaded is a mesh file a Mesh draws that is
	// missing, is no mesh file, is of a version canvas does not know, is cut
	// short, or has zero bounds, which draws nothing. It is reported once
	// for each path, at its first draw, and again after the path is
	// unloaded.
	ReportKindMeshFileNotLoaded
	// ReportKindVertexStageMissing is a mesh file or per-frame triangles of
	// a layout other than canvas.Vertex's drawn with a material whose
	// vertex stage is canvas's own, as a fragment-only material's is, which
	// reads no vertex of theirs, so the entry is skipped. It is reported
	// once for each material.
	ReportKindVertexStageMissing
)

// The keys canvas logs a report once under are one of these, then the
// report's subject: an image's path or texture, a mesh file's path, a
// sprite atlas's label, a material, a shader or material and an argument's
// type, a font's path, a font set, or an icon's name.
const (
	imageOptionsIgnoredLogKey    = "canvas: image options ignored: "
	imageHeaderUnreadLogKey      = "canvas: image header unread: "
	atlasFullLogKey              = "canvas: sprite atlas full: "
	frameOutOfBoundsLogKey       = "canvas: frame out of bounds: "
	imageTextureRefusedLogKey    = "canvas: image texture refused: "
	converterRefusedLogKey       = "canvas: converter refused: "
	materialNotHeldLogKey        = "canvas: material not held: "
	argumentRefusedLogKey        = "canvas: argument refused: "
	argumentLayoutMismatchLogKey = "canvas: argument layout mismatch: "
	fontNotLoadedLogKey          = "canvas: font not loaded: "
	fontSetNotHeldLogKey         = "canvas: font set not held: "
	variationIgnoredLogKey       = "canvas: variation ignored: "
	characterMissingLogKey       = "canvas: character missing: "
	iconNotRegisteredLogKey      = "canvas: icon not registered: "
	iconRefusedLogKey            = "canvas: icon refused: "
	markupMalformedLogKey        = "canvas: markup malformed: "
	meshFileNotLoadedLogKey      = "canvas: mesh file not loaded: "
	vertexStageMissingLogKey     = "canvas: vertex stage missing: "
)

// pixelPerfectStretchReport is the report of a pixel-perfect camera's
// FitStretch, made once, so that a camera drawing it each frame allocates
// nothing.
var pixelPerfectStretchReport error = Report{Kind: ReportKindPixelPerfectStretch, Err: errors.New("canvas: a pixel-perfect camera's FitStretch, whose pixels would not be square, is drawn as FitInscribe")}

// Report is a mistake canvas found at run time and carried past, logged
// through the kernel's LogErrOnce, so each is logged once for its subject,
// and typed, so a test can tell which it is.
type Report struct {
	Kind ReportKind
	Err  error
}

// Error answers Err's message.
func (r Report) Error() string { return r.Err.Error() }

// Unwrap answers Err.
func (r Report) Unwrap() error { return r.Err }
