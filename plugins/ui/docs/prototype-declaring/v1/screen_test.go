package v1_test

import (
	"fmt"
	"testing"
	"unsafe"

	"declaring/common"
	ui "declaring/v1"
)

// The components are noinline, as real ones are too large to inline: inlined,
// they would hide what returning an element costs.

//go:noinline
func header(gold string) ui.Element {
	return ui.Row(
		ui.Image(common.ImageParams{Path: "coin"}),
		ui.Label(common.LabelParams{Text: gold, Size: 16}),
		ui.Spacer(),
		ui.Button(common.ID{Name: "close"},
			ui.Label(common.LabelParams{Text: "Close", Size: 14})),
	).Gap(8).ChildrenAlignment(common.AlignCenter)
}

//go:noinline
func slot(index int, item *common.Item, hovered bool) ui.Element {
	row := ui.Button(common.ID{Name: "slot", Index: index},
		ui.Image(common.ImageParams{Path: item.Icon}),
		ui.Label(common.LabelParams{Text: item.Name, Size: 14}),
		ui.Element{}.Visual(common.Durability{}, common.DurabilityParams{Ratio: item.Durability}),
	).Gap(6)
	if hovered {
		row = row.Children(tooltip(item.Description))
	}
	return row
}

//go:noinline
func tooltip(text string) ui.Element {
	return ui.Overlay(
		ui.Element{}.Visual(common.Panel{}, common.PanelParams{Tint: 0x202020ff}),
		ui.Label(common.LabelParams{Text: text, Size: 12}),
	).IgnoreLayout().IgnoreClip().Layer(500)
}

func screen(f *ui.Frame, items []common.Item, gold string, hovered int) {
	rows := make([]ui.Element, len(items))
	for i := range items {
		rows[i] = slot(i, &items[i], i == hovered)
	}
	f.Add(ui.Column(
		header(gold),
		ui.Column(rows...).MaxWidth(300).ChildrenAlignment(common.AlignStretch),
	).Padding(8).Gap(4))
}

func TestScreen(t *testing.T) {
	var f ui.Frame
	screen(&f, common.Items(2), "1240", 1)
	if got := f.Dump(); got != common.WantTree {
		t.Fatalf("declared tree:\n%s", got)
	}
	t.Logf("an element is %d bytes", unsafe.Sizeof(ui.Element{}))
	for _, rows := range []int{10, 100} {
		items := common.Items(rows)
		declare := func() { f.Reset(); screen(&f, items, "1240", 1) }
		declare()
		t.Logf("%3d items: %4.0f allocations a frame", rows, testing.AllocsPerRun(100, declare))
	}
}

//go:noinline
func bare() ui.Element { return ui.Row(ui.Spacer(), ui.Spacer()) }

// A component that returns a container keeps its children somewhere that
// outlives it, with no visual involved.
func TestChildrenAloneAllocate(t *testing.T) {
	var f ui.Frame
	declare := func() { f.Reset(); f.Add(bare()) }
	declare()
	t.Logf("a component returning a container of two spacers: %v allocations", testing.AllocsPerRun(100, declare))
}

func BenchmarkScreen(b *testing.B) {
	for _, rows := range []int{10, 100} {
		b.Run(fmt.Sprint(rows), func(b *testing.B) {
			items := common.Items(rows)
			var f ui.Frame
			b.ReportAllocs()
			for b.Loop() {
				f.Reset()
				screen(&f, items, "1240", 1)
			}
		})
	}
}
