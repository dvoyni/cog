package pointer_test

import (
	"fmt"
	"testing"
	"unsafe"

	"declaring/common"
	ui "declaring/pointer"
)

//go:noinline
func header(f *ui.Frame, gold string) *ui.Element {
	return f.Row(
		f.Image(common.ImageParams{Path: "coin"}),
		f.Label(common.LabelParams{Text: gold, Size: 16}),
		f.Spacer(),
		f.Button(common.ID{Name: "close"},
			f.Label(common.LabelParams{Text: "Close", Size: 14})),
	).Gap(8).ChildrenAlignment(common.AlignCenter)
}

//go:noinline
func slot(f *ui.Frame, index int, item *common.Item, hovered bool) *ui.Element {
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
func tooltip(f *ui.Frame, text string) *ui.Element {
	return f.Overlay(
		f.Visual(common.Panel{}, common.PanelParams{Tint: 0x202020ff}),
		f.Label(common.LabelParams{Text: text, Size: 12}),
	).IgnoreLayout().IgnoreClip().Layer(500)
}

func screen(f *ui.Frame, items []common.Item, gold string, hovered int) {
	list := f.Column().MaxWidth(300).ChildrenAlignment(common.AlignStretch)
	for i := range items {
		list.Children(slot(f, i, &items[i], i == hovered))
	}
	f.Add(f.Column(header(f, gold), list).Padding(8).Gap(4))
}

func TestScreen(t *testing.T) {
	f := ui.NewFrame(8192)
	screen(f, common.Items(2), "1240", 1)
	if got := f.Dump(); got != common.WantTree {
		t.Fatalf("declared tree:\n%s", got)
	}
	t.Logf("an element is %d bytes", unsafe.Sizeof(ui.Element{}))
	for _, rows := range []int{10, 100} {
		items := common.Items(rows)
		declare := func() { f.Reset(); screen(f, items, "1240", 1) }
		declare()
		t.Logf("%3d items: %4.0f allocations a frame", rows, testing.AllocsPerRun(100, declare))
	}
}

// Where siblings lie: a child's own children are made before its next sibling.
func TestSlots(t *testing.T) {
	f := ui.NewFrame(64)
	screen(f, common.Items(3), "1240", -1)
	t.Logf("\n%s", f.Slots())
}

// A pointer kept from last frame points at whatever this frame put there, and
// nothing about it can tell.
func TestKeptPointer(t *testing.T) {
	f := ui.NewFrame(8)
	kept := f.Spacer()
	f.Add(kept)
	f.Reset()
	f.Add(f.Column())
	kept.Gap(99)
	const want = "column gap=99\n"
	if got := f.Dump(); got != want {
		t.Fatalf("declared tree:\n%s", got)
	}
}

func BenchmarkScreen(b *testing.B) {
	for _, rows := range []int{10, 100} {
		b.Run(fmt.Sprint(rows), func(b *testing.B) {
			items := common.Items(rows)
			f := ui.NewFrame(8192)
			b.ReportAllocs()
			for b.Loop() {
				f.Reset()
				screen(f, items, "1240", 1)
			}
		})
	}
}

func BenchmarkSixModifiers(b *testing.B) {
	f := ui.NewFrame(8192)
	b.ReportAllocs()
	for b.Loop() {
		f.Reset()
		for range 100 {
			f.Add(f.Spacer().Padding(1).Gap(2).MaxWidth(3).Layer(4).IgnoreLayout().IgnoreClip())
		}
	}
	b.ReportMetric(float64(b.Elapsed().Nanoseconds())/float64(b.N)/100, "ns/element")
}

// One walk of the tree as declared, against one of it with siblings side by side,
// and what putting them there costs.
func BenchmarkSiblings(b *testing.B) {
	for _, rows := range []int{100, 1000} {
		items := common.Items(rows)
		f := ui.NewFrame(8192)
		screen(f, items, "1240", 1)
		b.Run(fmt.Sprintf("walk as declared/%d", rows), func(b *testing.B) {
			root := f.Root()
			for b.Loop() {
				ui.Measure(root)
			}
		})
		b.Run(fmt.Sprintf("walk side by side/%d", rows), func(b *testing.B) {
			root := f.Compact()
			for b.Loop() {
				ui.Measure(root)
			}
		})
		b.Run(fmt.Sprintf("putting them side by side/%d", rows), func(b *testing.B) {
			for b.Loop() {
				f.Compact()
			}
		})
	}
}
