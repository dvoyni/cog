package capability

import (
	"strings"

	"github.com/dvoyni/cog/kernel"
)

// InspectionLayer is one plugin's layer of an inspection's text: the plugin
// whose inspection it is, and the text that inspection's String writes of
// its own layer alone.
type InspectionLayer struct {
	Plugin kernel.PluginName
	Text   string
}

// JoinInspectionLayers answers the text of an inspection holding the
// inspections of the layers below it, as an inspection capability answering
// more than one layer answers it: the capability's own layer first and those
// it holds after, in order, each under a heading naming its plugin, so an
// agent searching the text finds where each layer begins.
func JoinInspectionLayers(layers ...InspectionLayer) string {
	var text strings.Builder
	for index, layer := range layers {
		if index > 0 {
			text.WriteString("\n")
		}
		text.WriteString("# ")
		text.WriteString(string(layer.Plugin))
		text.WriteString(" inspection\n\n")
		text.WriteString(layer.Text)
		if !strings.HasSuffix(layer.Text, "\n") {
			text.WriteString("\n")
		}
	}
	return text.String()
}
