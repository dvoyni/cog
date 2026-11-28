package closure_test

import (
	"fmt"
	"testing"
	"unsafe"

	ui "declaring/closure"
	"declaring/common"
)

//go:noinline
func header(f *ui.Frame, gold string) {
	f.Row().Gap(8).ChildrenAlignment(common.AlignCenter).Content(func() {
		f.Image(common.ImageParams{Path: "coin"})
		f.Label(common.LabelParams{Text: gold, Size: 16})
		f.Spacer()
		f.Button(common.ID{Name: "close"}).Content(func() {
			f.Label(common.LabelParams{Text: "Close", Size: 14})
		})
	})
}

//go:noinline
func slot(f *ui.Frame, index int, item *common.Item, hovered bool) {
	f.Button(common.ID{Name: "slot", Index: index}).Gap(6).Content(func() {
		f.Image(common.ImageParams{Path: item.Icon})
		f.Label(common.LabelParams{Text: item.Name, Size: 14})
		f.Visual(common.Durability{}, common.DurabilityParams{Ratio: item.Durability})
		if hovered {
			tooltip(f, item.Description)
		}
	})
}

//go:noinline
func tooltip(f *ui.Frame, text string) {
	f.Overlay().IgnoreLayout().IgnoreClip().Layer(500).Content(func() {
		f.Visual(common.Panel{}, common.PanelParams{Tint: 0x202020ff})
		f.Label(common.LabelParams{Text: text, Size: 12})
	})
}

func screen(f *ui.Frame, items []common.Item, gold string, hovered int) {
	f.Column().Padding(8).Gap(4).Content(func() {
		header(f, gold)
		f.Column().MaxWidth(300).ChildrenAlignment(common.AlignStretch).Content(func() {
			for i := range items {
				slot(f, i, &items[i], i == hovered)
			}
		})
	})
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
		t.Logf("%3d items: %4.0f allocations a frame", rows, testing.AllocsPerRun(100, declare))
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
