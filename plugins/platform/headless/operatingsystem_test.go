package headless_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

func TestTheOperatingSystemIsTheOneTheConfigNames(t *testing.T) {
	h := spawnConfigured(t, headless.Config{
		OperatingSystem:        platform.OperatingSystemAndroid,
		OperatingSystemVersion: "15",
		DeviceModel:            "moto g06",
		DeviceManufacturer:     "motorola",
	})
	want := answeredOperatingSystem{"android", "15", "moto g06", "motorola"}
	if got := h.readOperatingSystem(); got != want {
		t.Errorf("OperatingSystem answered %+v, want android 15 on motorola's moto g06", got)
	}
}

func TestWithNoneConfiguredTheOperatingSystemIsUnknown(t *testing.T) {
	want := answeredOperatingSystem{name: platform.OperatingSystemUnknown}
	if got := spawn(t).readOperatingSystem(); got != want {
		t.Errorf("OperatingSystem answered %+v, want OperatingSystemUnknown and nothing else", got)
	}
}
