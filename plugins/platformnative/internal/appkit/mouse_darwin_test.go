//go:build amd64 || arm64

package appkit

import "testing"

func TestAWindowsContentViewTracksThePointersCrossingsOfItsVisibleRect(t *testing.T) {
	var areas, options, owner uintptr
	var view uintptr
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		view = send(window.window, selContentView)
		tracking := send(view, testSelector("trackingAreas"))
		areas = send(tracking, testSelector("count"))
		if areas == 1 {
			area := send1(tracking, testSelector("objectAtIndex:"), 0)
			options, owner = send(area, testSelector("options")), send(area, testSelector("owner"))
		}
	})

	if areas != 1 || options != trackingOptions || owner != view {
		t.Errorf("the content view has %d tracking areas, the first of options %#x owned by %#x, want one of %#x owned by the view, %#x", areas, options, owner, trackingOptions, view)
	}
}
