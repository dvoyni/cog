//go:build amd64 || arm64

package wgpunative_test

import (
	"path/filepath"
	"runtime"
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative"
	"github.com/ebitengine/purego"
)

// lossLayerName is the Vulkan layer in testdata/losslayer, built for Linux
// x64 by its build.sh.
const lossLayerName = "VK_LAYER_COG_device_loss"

// prepareDeviceLoss has the Vulkan loader enable the loss layer in every
// instance created until t ends, through VK_ADD_LAYER_PATH and
// VK_INSTANCE_LAYERS, and answers wgpunative's config for Vulkan and the
// function losing every device then alive, through the layer's
// losslayer_lose. That function skips the test where the loader did not
// enable the layer, as a loader too old to read VK_ADD_LAYER_PATH; the test
// skips on arm64, which has no layer built.
func prepareDeviceLoss(t *testing.T) (*wgpunative.Config, func()) {
	if runtime.GOARCH != "amd64" {
		t.Skipf("the loss layer is built for linux/amd64 alone, not linux/%s", runtime.GOARCH)
	}
	folder, err := filepath.Abs(filepath.Join("testdata", "losslayer"))
	if err != nil {
		t.Fatal(err)
	}
	t.Setenv("VK_ADD_LAYER_PATH", folder)
	t.Setenv("VK_INSTANCE_LAYERS", lossLayerName)
	return &wgpunative.Config{Backend: gfx.BackendVulkan}, func() {
		t.Helper()
		library, err := purego.Dlopen(filepath.Join(folder, "losslayer.so"), purego.RTLD_NOW|purego.RTLD_LOCAL)
		if err != nil {
			t.Skipf("the loss layer does not load: %v", err)
		}
		var deviceCount func() int32
		var lose func()
		purego.RegisterLibFunc(&deviceCount, library, "losslayer_device_count")
		purego.RegisterLibFunc(&lose, library, "losslayer_lose")
		if deviceCount() == 0 {
			t.Skipf("the Vulkan loader did not enable %s from VK_ADD_LAYER_PATH, which an old loader ignores", lossLayerName)
		}
		lose()
	}
}
