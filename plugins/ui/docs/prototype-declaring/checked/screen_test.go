package checked_test

import (
	"fmt"
	"testing"
	"unsafe"

	ui "declaring/checked"
	"declaring/common"
)

// The names a game gives ui's types once, with its ID type in them.
type (
	Frame   = ui.Frame[common.ID]
	Element = ui.Element[common.ID]
)

//go:noinline
func header(f *Frame, gold string) Element {
	return f.Row(
		f.Image(common.ImageParams{Path: "coin"}),
		f.Label(common.LabelParams{Text: gold, Size: 16}),
		f.Spacer(),
		f.Button(common.ID{Name: "close"},
			f.Label(common.LabelParams{Text: "Close", Size: 14})),
	).Gap(8).ChildrenAlignment(common.AlignCenter)
}

//go:noinline
func slot(f *Frame, index int, item *common.Item, hovered bool) Element {
	row := f.Button(common.ID{Name: "slot", Index: index},
		f.Image(common.ImageParams{Path: item.Icon}),
		f.Label(common.LabelParams{Text: item.Name, Size: 14}),
		f.Visual(common.Durability{}, common.DurabilityParams{Ratio: item.Durability}),
	).Gap(6)
	if hovered {
		row.Children(tooltip(f, item.Description))
	}
	return row
}

//go:noinline
func tooltip(f *Frame, text string) Element {
	return f.Overlay(
		f.Visual(common.Panel{}, common.PanelParams{Tint: 0x202020ff}),
		f.Label(common.LabelParams{Text: text, Size: 12}),
	).IgnoreLayout().IgnoreClip().Layer(500)
}

func screen(f *Frame, items []common.Item, gold string, hovered int) {
	list := f.Column().MaxWidth(300).ChildrenAlignment(common.AlignStretch)
	for i := range items {
		list.Children(slot(f, i, &items[i], i == hovered))
	}
	f.Add(f.Column(header(f, gold), list).Padding(8).Gap(4))
}

func TestScreen(t *testing.T) {
	var f Frame
	screen(&f, common.Items(2), "1240", 1)
	if got := f.Dump(); got != common.WantTree {
		t.Fatalf("declared tree:\n%s", got)
	}
	t.Logf("an element's handle is %d bytes", unsafe.Sizeof(Element{}))
	for _, rows := range []int{10, 100, 1000} {
		items := common.Items(rows)
		declare := func() { f.Reset(); screen(&f, items, "1240", 1) }
		declare()
		t.Logf("%4d items: %4.0f allocations a frame", rows, testing.AllocsPerRun(100, declare))
	}
}

func TestKeptElement(t *testing.T) {
	var f Frame
	kept := f.Spacer()
	f.Add(kept)
	f.Reset()
	f.Add(f.Column())
	defer func() {
		if recovered := recover(); recovered == nil {
			t.Fatal("an element of an earlier frame was accepted")
		}
	}()
	kept.Gap(99)
}

// Any comparable type is an ID, its zero value too.
func TestOwnIDType(t *testing.T) {
	type widget uint8
	var f ui.Frame[widget]
	declare := func() { f.Reset(); f.Add(f.Button(0, f.Spacer())) }
	declare()
	if allocations := testing.AllocsPerRun(100, declare); allocations != 0 {
		t.Fatalf("%v allocations a frame", allocations)
	}
}

func BenchmarkScreen(b *testing.B) {
	for _, rows := range []int{10, 100} {
		b.Run(fmt.Sprint(rows), func(b *testing.B) {
			items := common.Items(rows)
			var f Frame
			b.ReportAllocs()
			for b.Loop() {
				f.Reset()
				screen(&f, items, "1240", 1)
			}
		})
	}
}

func BenchmarkSixModifiers(b *testing.B) {
	var f Frame
	b.ReportAllocs()
	for b.Loop() {
		f.Reset()
		for range 100 {
			f.Add(f.Spacer().Padding(1).Gap(2).MaxWidth(3).Layer(4).IgnoreLayout().IgnoreClip())
		}
	}
	b.ReportMetric(float64(b.Elapsed().Nanoseconds())/float64(b.N)/100, "ns/element")
}
