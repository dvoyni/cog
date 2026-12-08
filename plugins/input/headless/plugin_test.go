package headless_test

import (
	"reflect"
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/input/headless"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestThePluginBindsBothSocketsWithNothingTakingThem(t *testing.T) {
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Terminate)
	id, err := supervisor.Spawn(nil, 1, platform.NewPlugin(), input.NewPlugin(), headless.NewPlugin())
	if err != nil {
		t.Fatal(err)
	}

	sockets := supervisor.GetKernel(id).Describe().Sockets
	for _, socket := range []reflect.Type{reflect.TypeFor[input.KeyboardMouseSocket](), reflect.TypeFor[input.GamepadSocket]()} {
		index := slices.IndexFunc(sockets, func(described kernel.SocketDescription) bool { return described.Type == socket })
		if index < 0 {
			t.Errorf("no plugin declares %v", socket)
			continue
		}
		if binders := sockets[index].Binders; !slices.Equal(binders, []kernel.PluginName{headless.PluginName}) {
			t.Errorf("%v is bound by %v, want %s alone", socket, binders, headless.PluginName)
		}
	}
}
