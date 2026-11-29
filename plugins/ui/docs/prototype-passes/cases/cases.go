package cases

import (
	"fmt"

	"passes/engine"

	"github.com/dvoyni/cog/libs/m"
)

type Knob struct {
	Key, Label            string
	Min, Max, Step, Value float32
}

type Step struct {
	Label  string
	Values map[string]float32
}

// Check is one thing a case has to hold, and whether it does.
type Check struct {
	Say   string
	Holds bool
}

type Case struct {
	Key, Title, About string
	Screen            m.Vec2
	Knobs             []Knob
	Steps             []Step
	Build             func(t *Tree, v Values)
	Check             func(t *Tree, v Values) []Check
}

type Values map[string]float32

// Defaults are a case's knobs as they start.
func (c *Case) Defaults() Values {
	v := Values{}
	for _, knob := range c.Knobs {
		v[knob.Key] = knob.Value
	}
	return v
}

// Run declares and lays out a case.
func (c *Case) Run(v Values, rule engine.ShortfallRule, scale float32) *Tree {
	t := &Tree{Measure: &Measurer{}, Scale: scale, Shortfall: rule}
	c.Build(t, v)
	t.Layout(c.Screen)
	return t
}

// Find is the first element of that name.
func Find(t *Tree, name string) *Element {
	var walk func(e *Element) *Element
	walk = func(e *Element) *Element {
		if e.Label() == name {
			return e
		}
		for c := e.FirstChild(); c != nil; c = c.Next() {
			if found := walk(c); found != nil {
				return found
			}
		}
		return nil
	}
	for _, root := range t.Roots() {
		if found := walk(root); found != nil {
			return found
		}
	}
	panic("cases: no element named " + name)
}

func rect(t *Tree, name string) m.Rect { return t.Rect(Find(t, name)) }

func width(t *Tree, name string) float32  { return rect(t, name).Width }
func height(t *Tree, name string) float32 { return rect(t, name).Height }

func check(holds bool, say string, values ...any) Check {
	return Check{Say: fmt.Sprintf(say, values...), Holds: holds}
}

// list is the map's acceptance case.
func list(t *Tree, v Values) {
	t.Add(t.Vertical(
		wrapped(t, "Sword").Name("first"),
		wrapped(t, "Healing potion").Name("second"),
		wrapped(t, Words(int(v["longest"]/characterWidth))).Name("longest"),
	).Name("list").MaxWidth(v["maximum"]).ChildrenAlignmentX(engine.AlignStretch))
}

func iconRow(t *Tree, text string, name string) *Element {
	return t.Horizontal(
		image(t, 32, 32).Name(name+" icon"),
		wrapped(t, text).Name(name+" text"),
	).Name(name).GapX(8).ChildrenAlignmentY(engine.AlignCenter)
}

// All are the screens, in the order the page shows them.
var All = []*Case{
	{
		Key:    "list",
		Title:  "The list",
		About:  "The map's acceptance case: a vertical list with a maximum width, its items stretched across it. A short longest item makes the list and every item that wide. A long one stops the list at its maximum, wraps, and the list grows taller.",
		Screen: m.Vec2{X: 640, Y: 360},
		Knobs: []Knob{
			{"longest", "Longest item's own width", 140, 900, 10, 200},
			{"maximum", "List's maximum width", 100, 600, 10, 300},
		},
		Steps: []Step{
			{"Longest item 200", Values{"longest": 200, "maximum": 300}},
			{"Longest item 500", Values{"longest": 500, "maximum": 300}},
			{"Longest item 900", Values{"longest": 900, "maximum": 300}},
		},
		Build: list,
		Check: func(t *Tree, v Values) []Check {
			want := min(max(v["longest"], 140), v["maximum"])
			return []Check{
				check(width(t, "list") == want, "the list is %g wide", want),
				check(width(t, "first") == want && width(t, "longest") == want, "every item is %g wide", want),
				check(height(t, "list") == height(t, "first")+height(t, "second")+height(t, "longest"), "the list is as tall as its items (%g)", height(t, "list")),
				check((height(t, "longest") > lineHeight) == (v["longest"] > v["maximum"]), "the long item wraps only when it does not fit"),
			}
		},
	},
	{
		Key:    "icons",
		Title:  "A list of icon rows",
		About:  "The same list with an icon before each item. Nothing is set on the icon. An image's minimum is zero and shrinking is on by default. What a row is short of comes from the largest first, so the text gives way and the icon keeps its size. Try the other split rules.",
		Screen: m.Vec2{X: 640, Y: 360},
		Knobs: []Knob{
			{"longest", "Longest text's own width", 100, 900, 10, 500},
			{"maximum", "List's maximum width", 100, 600, 10, 300},
		},
		Steps: []Step{
			{"Everything fits", Values{"longest": 200, "maximum": 300}},
			{"Text longer than the list", Values{"longest": 500, "maximum": 300}},
			{"A narrow list", Values{"longest": 500, "maximum": 140}},
		},
		Build: func(t *Tree, v Values) {
			t.Add(t.Vertical(
				iconRow(t, "Sword", "first"),
				iconRow(t, Words(int(v["longest"]/characterWidth)), "long"),
			).Name("list").MaxWidth(v["maximum"]).ChildrenAlignmentX(engine.AlignStretch).GapY(4))
		},
		Check: func(t *Tree, v Values) []Check {
			icon := rect(t, "long icon")
			return []Check{
				check(width(t, "list") <= v["maximum"], "the list stays within its maximum"),
				check(icon.Width == 32 && icon.Height == 32, "the long row's icon keeps its 32 × 32 (it is %g × %g)", icon.Width, icon.Height),
			}
		},
	},
	{
		Key:    "tooltip",
		Title:  "A wrapped tooltip",
		About:  "A button with a tooltip hung on it. The tooltip is given a maximum width and nothing else: no wrap width, no minimum. It sizes itself, and the button is the same size with it as without it. The button centres what it holds, so the tooltip, which sets no edge across, is centred under it too: v1 put it flush left.",
		Screen: m.Vec2{X: 640, Y: 360},
		Knobs: []Knob{
			{"length", "Tooltip text's own width", 40, 1200, 10, 600},
			{"maximum", "Tooltip's maximum width", 80, 500, 10, 220},
			{"shown", "Tooltip shown", 0, 1, 1, 1},
		},
		Steps: []Step{
			{"No tooltip", Values{"shown": 0}},
			{"Short tooltip", Values{"shown": 1, "length": 90}},
			{"Long tooltip", Values{"shown": 1, "length": 600}},
		},
		Build: func(t *Tree, v Values) {
			button := t.Vertical(label(t, "Drink").Name("caption")).Name("button").
				Padding(8, 16).ChildrenAlignmentX(engine.AlignCenter).Left(240).Top(40)
			if v["shown"] > 0 {
				engine.WithFloating(button, t.Vertical(
					wrapped(t, Words(int(v["length"]/characterWidth))).Name("tip text"),
				).Name("tip").Padding(6).MaxWidth(v["maximum"]).TopRel(1))
			}
			t.Add(button)
		},
		Check: func(t *Tree, v Values) []Check {
			button := rect(t, "button")
			checks := []Check{check(button.Width == 82 && button.Height == 36, "the button is 82 × 36 (it is %g × %g)", button.Width, button.Height)}
			if v["shown"] > 0 {
				want := min(v["length"]+12, v["maximum"])
				checks = append(checks,
					check(width(t, "tip") == want, "the tooltip is %g wide", want),
					check(height(t, "tip") == height(t, "tip text")+12, "the tooltip is as tall as its wrapped text plus padding (%g)", height(t, "tip")),
				)
			}
			return checks
		},
	},
	{
		Key:    "images",
		Title:  "Images in a row",
		About:  "A 2:1 picture beside a text, three ways. The first row has its height set, and the picture is stretched to it. In the second the height is set on the picture. In the third nothing is set and the row takes its height from the text, which the picture does not follow.",
		Screen: m.Vec2{X: 640, Y: 360},
		Knobs: []Knob{
			{"height", "Height set on the first row and the second picture", 20, 100, 1, 60},
			{"text", "Third row's text's own width", 100, 600, 10, 400},
			{"maximum", "Third row's maximum width", 100, 600, 10, 260},
		},
		Steps: []Step{
			{"Short row", Values{"height": 30}},
			{"Tall row", Values{"height": 80}},
			{"Text wraps to many lines", Values{"text": 600, "maximum": 160}},
		},
		Build: func(t *Tree, v Values) {
			t.Add(t.Vertical(
				t.Horizontal(image(t, 40, 20).Name("stretched"), label(t, "row's height set")).
					Name("set row").Height(v["height"]).GapX(8).ChildrenAlignmentY(engine.AlignStretch),
				t.Horizontal(image(t, 40, 20).Name("sized").Height(v["height"]), label(t, "picture's height set")).
					Name("sized row").GapX(8),
				t.Horizontal(image(t, 40, 20).Name("follower").ShrinkX(0), wrapped(t, Words(int(v["text"]/characterWidth))).Name("beside")).
					Name("free row").GapX(8).MaxWidth(v["maximum"]).ChildrenAlignmentY(engine.AlignStretch),
			).GapY(12).Left(10).Top(10))
		},
		Check: func(t *Tree, v Values) []Check {
			h := v["height"]
			follower := rect(t, "follower")
			return []Check{
				check(width(t, "stretched") == 2*h && height(t, "stretched") == h, "stretched picture is %g × %g", 2*h, h),
				check(width(t, "sized") == 2*h && height(t, "sized") == h, "sized picture is %g × %g", 2*h, h),
				check(follower.Width == 40 && follower.Height == height(t, "free row"), "third picture keeps its own 40 width in a box %g tall: it does not follow the row", follower.Height),
			}
		},
	},
	{
		Key:    "relative",
		Title:  "Relative caps",
		About:  "Two caps given as a share of the parent. The first is on a tooltip on the screen. The second is on a long line inside a column that takes its width from that same line: the column is sized first, from the line's own width, and the cap applies afterwards.",
		Screen: m.Vec2{X: 640, Y: 360},
		Knobs: []Knob{
			{"share", "The cap, as a share of the parent", 0.2, 1, 0.05, 0.5},
			{"length", "Text's own width", 100, 600, 10, 500},
		},
		Steps: []Step{
			{"Half", Values{"share": 0.5}},
			{"A quarter", Values{"share": 0.25}},
			{"Whole", Values{"share": 1}},
		},
		Build: func(t *Tree, v Values) {
			t.Add(t.Vertical(wrapped(t, Words(int(v["length"]/characterWidth))).Name("on screen text")).
				Name("on screen").MaxWidthRel(v["share"]).Left(10).Top(10))
			t.Add(t.Vertical(wrapped(t, Words(int(v["length"]/characterWidth))).Name("capped").MaxWidthRel(v["share"])).
				Name("column").Left(10).Top(180))
		},
		Check: func(t *Tree, v Values) []Check {
			screen := min(v["length"], 640*v["share"])
			return []Check{
				check(abs(width(t, "on screen")-screen) <= 1, "on the screen the cap gives %g", screen),
				check(width(t, "column") == v["length"], "the column keeps the line's own width, %g", v["length"]),
				check(abs(width(t, "capped")-v["length"]*v["share"]) <= 1, "the line is capped to its share of the column, %g", v["length"]*v["share"]),
				check(height(t, "column") == height(t, "capped"), "the column is as tall as the wrapped line"),
			}
		},
	},
	{
		Key:    "thirds",
		Title:  "Thirds of a hundred",
		About:  "Three children each asking for a third. A line rounds its sizes by their running sum, so they fill the room exactly. The second row gets the same widths from stretch, and the third from a three-column grid.",
		Screen: m.Vec2{X: 320, Y: 200},
		Knobs: []Knob{
			{"width", "Row width", 90, 300, 1, 100},
			{"gap", "Gap", 0, 10, 1, 0},
		},
		Steps: []Step{
			{"100", Values{"width": 100, "gap": 0}},
			{"101", Values{"width": 101, "gap": 0}},
			{"100 with a gap of 2", Values{"width": 100, "gap": 2}},
		},
		Build: func(t *Tree, v Values) {
			third := func(name string) *Element { return panel(t).Name(name).Height(30).WidthRel(1.0 / 3) }
			stretched := func(name string) *Element { return panel(t).Name(name).Height(30).StretchX(1) }
			cell := func(name string) *Element { return panel(t).Name(name).Height(30) }
			t.Add(t.Vertical(
				t.Horizontal(third("a"), third("b"), third("c")).Width(v["width"]).GapX(v["gap"]),
				t.Horizontal(stretched("d"), stretched("e"), stretched("f")).Width(v["width"]).GapX(v["gap"]),
				t.Grid(cell("g"), cell("h"), cell("i")).Width(v["width"]).GapX(v["gap"]).Columns(3).
					ChildrenAlignmentX(engine.AlignStretch),
			).GapY(8).Left(10).Top(10))
		},
		Check: func(t *Tree, v Values) []Check {
			room := v["width"] - 2*v["gap"]
			sum := func(names ...string) (total float32) {
				for _, name := range names {
					total += width(t, name)
				}
				return total
			}
			say := func(names ...string) string {
				return fmt.Sprintf("%g, %g, %g", width(t, names[0]), width(t, names[1]), width(t, names[2]))
			}
			relative := sum("a", "b", "c")
			return []Check{
				check(relative <= v["width"] && relative >= room-1, "thirds by share: %s", say("a", "b", "c")),
				check(sum("d", "e", "f") == room, "thirds by stretch fill %g: %s", room, say("d", "e", "f")),
				check(sum("g", "h", "i") == room || width(t, "g") == 0, "grid columns fill %g: %s", room, say("g", "h", "i")),
			}
		},
	},
	{
		Key:    "wrapping",
		Title:  "A wrapping row",
		About:  "Tags in a horizontal element that wraps. It counts as one line while its parent is sized, and breaks at the width it ends up with. The panel under it moves down as the lines multiply.",
		Screen: m.Vec2{X: 760, Y: 360},
		Knobs:  []Knob{{"maximum", "The column's maximum width", 80, 740, 10, 300}},
		Steps: []Step{
			{"One line", Values{"maximum": 740}},
			{"Two lines", Values{"maximum": 300}},
			{"Narrower than a tag", Values{"maximum": 80}},
		},
		Build: func(t *Tree, v Values) {
			tags := t.Horizontal().Name("tags").Wrap().GapX(6).GapY(6)
			for _, name := range []string{"fire", "water resistant", "two handed", "cursed", "light", "quest item", "stolen"} {
				tags.Children(t.Vertical(label(t, name)).Name(name).Padding(4, 8))
			}
			t.Add(t.Vertical(tags, box(t, 40, 20).Name("below")).Name("column").GapY(8).MaxWidth(v["maximum"]).Left(10).Top(10))
		},
		Check: func(t *Tree, v Values) []Check {
			return []Check{
				check(rect(t, "below").Y == rect(t, "tags").Y+height(t, "tags")+8, "what is below follows the tags' height (%g)", height(t, "tags")),
				check(rect(t, "stolen").Y+height(t, "stolen") <= rect(t, "below").Y, "no tag runs into it"),
			}
		},
	},
	{
		Key:    "grid",
		Title:  "A grid",
		About:  "Columns as wide as what is in them. A narrower grid takes from each by its room above its minimum, and a wider one gives by content width. Rows wrap their text at the width their column ended up with.",
		Screen: m.Vec2{X: 640, Y: 360},
		Knobs:  []Knob{{"width", "Grid width (0 leaves it unset)", 0, 620, 10, 500}},
		Steps: []Step{
			{"Unset", Values{"width": 0}},
			{"500, wider than its content", Values{"width": 500}},
			{"260, narrower", Values{"width": 260}},
		},
		Build: func(t *Tree, v Values) {
			grid := t.Grid(
				box(t, 80, 20).Name("one"), box(t, 80, 20).Name("two"), wrapped(t, Words(20)).Name("three"),
				box(t, 60, 20).Name("four"), box(t, 80, 20).Name("five"), wrapped(t, "ok").Name("six"),
			).Name("grid").Columns(3).GapY(4).ChildrenAlignmentX(engine.AlignStretch).Left(10).Top(10)
			if v["width"] > 0 {
				grid.Width(v["width"])
			}
			t.Add(grid)
		},
		Check: func(t *Tree, v Values) []Check {
			total := width(t, "one") + width(t, "two") + width(t, "three")
			want := v["width"]
			if want == 0 {
				want = 360
			}
			return []Check{check(total == want, "columns are %g, %g, %g", width(t, "one"), width(t, "two"), width(t, "three"))}
		},
	},
}

func abs(v float32) float32 { return max(v, -v) }
