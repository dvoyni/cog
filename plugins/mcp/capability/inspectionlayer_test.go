package capability_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

func TestJoinInspectionLayersWritesEachLayerUnderAHeadingNamingItsPluginInOrder(t *testing.T) {
	text := capability.JoinInspectionLayers(
		capability.InspectionLayer{Plugin: "ui", Text: "tree 1\n"},
		capability.InspectionLayer{Plugin: "canvas", Text: "frame 2\n  camera 1"},
		capability.InspectionLayer{Plugin: "render", Text: "frame 2, interpolated tick 1\n"},
	)

	want := "# ui inspection\n\ntree 1\n" +
		"\n# canvas inspection\n\nframe 2\n  camera 1\n" +
		"\n# render inspection\n\nframe 2, interpolated tick 1\n"
	if text != want {
		t.Errorf("JoinInspectionLayers answered\n%q\nwant\n%q", text, want)
	}
}
