package canvas

import "github.com/dvoyni/cog/libs/m"

// Text is a run of text: its string, the font set and size it is shaped
// in, and how its lines wrap, align and are spaced, which FontLibrary.Layout
// lays it out by; and, for DrawText, an entry drawing its glyphs through a
// transform about a pivot of its layout's box, as a sprite draws its image.
// It is a literal, like every other entry: canvas.Text{String: name,
// Transform: m.Translation2x3(x, y), Pivot: canvas.PivotBottom, Layer: l}.
type Text struct {
	// String is the run's text. A newline in it is a hard break, as are a
	// carriage return, a line or paragraph separator and Unicode's other
	// mandatory breaks (UAX #14), and each paragraph between them takes its
	// own direction.
	String string
	// Markup is whether String is read as markup, the string form of
	// spans: `\i:name` is an icon registered under name, of letters,
	// digits, _, - and /, so "Press \i:a." keeps its full stop, and
	// `\i{name}` is one whose name ends at its brace, so a letter may follow
	// it, as Japanese puts no space after an icon: `\i{food}を集める`;
	// `\c:colour{text}` is text in colour, `#rgb`, `#rrggbb` or `#rrggbbaa`
	// in sRGB, or a name given to WriteFontLibrary.RegisterColor, read as
	// the run is drawn, so a theme changes it in one place; `\l:tag{text}`
	// is text in the language of that tag, such as "ja", its tag of the
	// letters an icon's name takes, as Span.Language reads it; spans nest,
	// and icons sit in them; `\\` is a backslash, braces are counted within a
	// span, so balanced ones pass, and `\{` and `\}` are lone ones. Markup
	// that does not parse is drawn as written, reported once for the string
	// as ReportKindMarkupMalformed; a run without it, such as a name a
	// player typed, is drawn as written. Spans, when given, are read
	// instead.
	Markup bool
	// Spans, when given, are the run instead of its String: their texts and
	// icons end to end, shaped and wrapped as one paragraph or more, so a
	// coloured word wraps with its sentence. Each is drawn in its own tint,
	// and DrawText copies them, so a caller may reuse the slice once it
	// returns.
	Spans []Span
	// Font is the font set the run is shaped in, zero meaning the default
	// set. A set canvas does not hold is laid out as the default set,
	// reported once as ReportKindFontSetNotHeld.
	Font FontSet
	// Size is the run's em in world units, zero meaning Config.TextSize,
	// rounded to a whole multiple of its pixel size, one at least, where a
	// bitmap font measures its language.
	Size float32
	// Language is the tag of the language the run is written in, matched
	// exactly, zero meaning the current language: a character is drawn by
	// the first of its set's fonts for the language that has it, else by
	// the set's default font, else by the first other font of the set that
	// has it, and the language goes to the shaper, so a font draws its own
	// forms of it. A name in another language takes its own forms, not
	// those of the font the set lists first, as a run of its own or as a
	// Span of this one.
	Language string
	// WrapWidth is the width, in world units, its lines break at, on
	// Unicode's line-break opportunities (UAX #14), so text in Chinese or
	// Japanese breaks between ideographs and never starts a line with
	// closing punctuation; a word too long for a line of its own breaks
	// between grapheme clusters. A line breaks before a piece only where,
	// with it, it would be wider than WrapWidth, its trailing spaces left
	// out. Zero means no wrapping. A run wrapped at
	// the width it measures without wrapping keeps its lines; a wrapped
	// one, wrapped again at its widest line, may break differently.
	WrapWidth float32
	// Align is how the lines align in the layout's box.
	Align TextAlign
	// LineHeight multiplies the font's line height, its ascent, descent and
	// line gap, zero meaning 1; the leading it adds or takes is split above
	// and below each line.
	LineHeight float32
	// Tracking is the space added between letters, in em, zero meaning none.
	Tracking float32
	// Transform maps the run's own space, its layout's box from its top
	// left, y pointing down, about Pivot, into the world, a zero one read
	// as the identity, so a run turns and scales as a sprite does.
	Transform m.Mat2x3
	// Pivot is the point of the layout's box the run is placed, turned and
	// scaled about, zero meaning its centre, its Texels in em: PivotBottom
	// stands a label over a unit, and PivotTopLeft lays out a UI.
	Pivot Pivot
	// Tint is the fill's colour: straight alpha, premultiplied by canvas,
	// zero meaning white, and the colour of each span of no tint of its
	// own. An outline's colour is its profile's, faded by
	// the tint's alpha alone.
	Tint m.Color
	// Material is the 2D material the run's glyphs are drawn with, zero
	// meaning TextMaterial, sampling the glyph atlas: each glyph is a quad
	// of its distance field, its instance data's width the field's spread
	// in field texels, half its font's field range, a bitmap font's glyph a
	// quad of its coverage, its width -1, and an icon a quad of its region
	// of the sRGB sprite atlas, canvas_sprite_atlas, its width zero.
	Material Material
	// Clip is a rectangle of the world outside which the run draws nothing,
	// zero meaning none, as a Shape's Clip is.
	Clip m.Rect
	// Filter is how the glyphs' fields are read between their texels, zero
	// meaning their font's, linear for a distance field and nearest for a
	// bitmap font measuring the run's language, never Config.DefaultFilter,
	// since nearest filtering breaks a field. A run's glyphs are read with
	// one filter, so a fallback font's fields in a run of a bitmap font are
	// read nearest too.
	Filter Filter
	// Layer and Order are the run's sort key, as a Shape's are: its glyphs
	// draw together, in order, at its place among the frame's entries.
	Layer int32
	Order int32
}

// Span is a part of a run of text: its text, drawn in its tint, or an icon.
// canvas.Span{Text: "fire", Tint: red} colours a word, and
// canvas.Span{Icon: "button-a"} places the icon registered as "button-a".
type Span struct {
	// Text is the span's text, shaped with the spans beside it, so a
	// ligature or a word may run across them.
	Text string
	// Tint is the colour of the span's text, and of its icon when the icon
	// is Tinted: straight alpha, zero meaning the run's Tint.
	Tint m.Color
	// Icon, when set, makes the span the icon registered under it with
	// WriteFontLibrary.RegisterIcon, its Text unread: the font's cap height
	// times its Scale tall, its width by its image's aspect, its bottom on
	// the baseline moved by its Offset, and a line breaks around it as
	// around a letter, never inside it. A name no icon is registered under
	// draws the default font's missing-glyph box, reported once for the
	// name as ReportKindIconNotRegistered.
	Icon string
	// Language is the tag of the language the span's text is written in,
	// matched exactly, zero meaning the run's: its characters are drawn by
	// the first of the set's fonts for it that has them, else by the set's
	// default font, else by the first other font of the set that has them,
	// and it goes to the shaper, so a name in another script takes its own
	// forms. The run's language alone measures the lines,
	// sizes icons, rounds the size and picks the filter, as Text.Size and
	// Text.Filter say. The text is shaped apart from that beside it in
	// another language, so no kern or ligature forms across the change.
	Language string
}

// TextMaterial is canvas's text material, a run's when its Material is zero:
// each glyph's distance field filled with the run's tint, small text, whose
// field spans more than 2 texels a pixel, read at four points a pixel and
// its unturned glyphs' pens placed on whole pixels, over a Profile,
// its argument, drawn under the fill in the same entry, so each label's
// outline lies under its own fill and every label batches: an outline,
// halo, glow or drop shadow, its distances in the font's field texels, half
// the font's field range reaching furthest, and its colour faded by the
// tint's alpha alone; its Spread is ignored, the field's own read instead.
// Its zero Profile draws the fill alone. An icon is drawn from the sRGB
// sprite atlas, which it binds beside the glyph atlas, so a run with icons
// is one batch, multiplied by its tint and with no profile. canvas holds it, so it is never
// released and its parameters are canvas's.
var TextMaterial = Material{index: 2}

// textMaterialDescriptor is what canvas makes TextMaterial of.
var textMaterialDescriptor = MaterialDescriptor{
	Label:              "canvas text",
	Shader:             textShaderPath,
	VertexEntryPoint:   textVertexEntryPoint,
	FragmentEntryPoint: textFragmentEntryPoint,
	Argument:           ArgumentOf[Profile](),
}

// TextAlign is how a run's lines align in its layout's box. A paragraph's
// direction is its first strong character's, so a paragraph in Arabic or
// Hebrew starts at the right.
type TextAlign uint8

const (
	// TextAlignStart aligns each line to its paragraph's start: the left of
	// a left-to-right paragraph, the right of a right-to-left one.
	TextAlignStart TextAlign = iota
	// TextAlignCenter centres each line.
	TextAlignCenter
	// TextAlignEnd aligns each line to its paragraph's end.
	TextAlignEnd
)
