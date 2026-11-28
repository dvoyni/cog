package chain_test

import (
	"fmt"
	"testing"
	"unsafe"

	ui "declaring/chain"
	"declaring/common"
)

//go:noinline
func header(f *ui.Frame, gold string) ui.Element {
	return f.Row(
		f.Image(common.ImageParams{Path: "coin"}),
		f.Label(common.LabelParams{Text: gold, Size: 16}),
		f.Spacer(),
		f.Button(common.ID{Name: "close"},
			f.Label(common.LabelParams{Text: "Close", Size: 14})),
	).Gap(8).ChildrenAlignment(common.AlignCenter)
}

//go:noinline
func slot(f *ui.Frame, index int, item *common.Item, hovered bool) ui.Element {
	row := f.Button(common.ID{Name: "slot", Index: index},
		f.Image(common.ImageParams{Path: item.Icon}),
		f.Label(common.LabelParams{Text: item.Name, Size: 14}),
		f.Visual(common.Durability{}, common.DurabilityParams{Ratio: item.Durability}),
	).Gap(6)
	if hovered {
		row = row.Children(tooltip(f, item.Description))
	}
	return row
}

//go:noinline
func tooltip(f *ui.Frame, text string) ui.Element {
	return f.Overlay(
		f.Visual(common.Panel{}, common.PanelParams{Tint: 0x202020ff}),
		f.Label(common.LabelParams{Text: text, Size: 12}),
	).IgnoreLayout().IgnoreClip().Layer(500)
}

func screen(f *ui.Frame, items []common.Item, gold string, hovered int) {
	list := f.Column().MaxWidth(300).ChildrenAlignment(common.AlignStretch)
	for i := range items {
		list = list.Children(slot(f, i, &items[i], i == hovered))
	}
	f.Add(f.Column(header(f, gold), list).Padding(8).Gap(4))
}

func TestScreen(t *testing.T) {
	var f ui.Frame
	screen(&f, common.Items(2), "1240", 1)
	if got := f.Dump(); got != common.WantTree {
		t.Fatalf("declared tree:\n%s", got)
	}
	t.Logf("an element's handle is %d bytes", unsafe.Sizeof(ui.Element{}))
	for _, rows := range []int{10, 100} {
		items := common.Items(rows)
		declare := func() { f.Reset(); screen(&f, items, "1240", 1) }
		declare()
		t.Logf("%3d items: %4.0f allocations a frame, %d records", rows, testing.AllocsPerRun(100, declare), f.Records())
	}
}

// An element is a value: one used twice is two elements, and a change to one
// copy is not seen by another, as in v1.
func TestValuesAreIndependent(t *testing.T) {
	var f ui.Frame
	separator := f.Spacer()
	narrow := separator.MaxWidth(1)
	wide := separator.MaxWidth(2)
	f.Add(f.Column(separator, narrow, wide, separator))
	const want = "column\n  spacer\n  spacer maxw=1\n  spacer maxw=2\n  spacer\n"
	if got := f.Dump(); got != want {
		t.Fatalf("declared tree:\n%s", got)
	}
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

func BenchmarkSixModifiers(b *testing.B) {
	var f ui.Frame
	b.ReportAllocs()
	for b.Loop() {
		f.Reset()
		for range 100 {
			f.Add(f.Spacer().Padding(1).Gap(2).MaxWidth(3).Layer(4).IgnoreLayout().IgnoreClip())
		}
	}
	b.ReportMetric(float64(b.Elapsed().Nanoseconds())/float64(b.N)/100, "ns/element")
}
