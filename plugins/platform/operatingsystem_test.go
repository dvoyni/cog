package platform_test

import (
	"reflect"
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// fixedOperatingSystem is an OperatingSystemSocket answering its fields.
type fixedOperatingSystem struct {
	name, version, deviceModel, deviceManufacturer string
}

func (s fixedOperatingSystem) Name() string { return s.name }

func (s fixedOperatingSystem) Version() string { return s.version }

func (s fixedOperatingSystem) DeviceModel() string { return s.deviceModel }

func (s fixedOperatingSystem) DeviceManufacturer() string { return s.deviceManufacturer }

// steamDeck is an OperatingSystemSocket that tells a Steam Deck from the
// Linux desktop the binding it replaces answers, and hands the rest to it.
type steamDeck struct{ platform.OperatingSystemSocket }

func (steamDeck) Name() string { return "steamos" }

// deckPlugin is a second installer named deck.
type deckPlugin struct{ *secondInstaller }

func (deckPlugin) Name() kernel.PluginName { return "deck" }

func TestTheOperatingSystemAnswersWhatTheBoundSocketDoes(t *testing.T) {
	for _, bound := range []fixedOperatingSystem{
		{platform.OperatingSystemAndroid, "15", "moto g06", "motorola"},
		{"steamos", "3.6", "Steam Deck", "Valve"},
	} {
		game := &secondInstaller{func(c *kernel.Configurator) {
			c.BindSocket(kernel.Fill[platform.OperatingSystemSocket](bound))
		}}
		if got := spawnWith(t, newFake(), nil, game).readOperatingSystem(); got != bound {
			t.Errorf("OperatingSystem answered %+v, want the socket's %+v", got, bound)
		}
	}
}

func TestWithNoSocketBoundTheOperatingSystemIsUnknown(t *testing.T) {
	want := fixedOperatingSystem{name: platform.OperatingSystemUnknown}
	if got := spawn(t, newFake()).readOperatingSystem(); got != want {
		t.Errorf("OperatingSystem answered %+v, want OperatingSystemUnknown and nothing else", got)
	}
}

func TestAPluginListedAfterOverridesTheOperatingSystemHandedTheBindingItReplaces(t *testing.T) {
	linux := fixedOperatingSystem{platform.OperatingSystemLinux, "6.5.0-valve22-1-neptune-65", "", ""}
	game := &secondInstaller{func(c *kernel.Configurator) {
		c.BindSocket(kernel.Fill[platform.OperatingSystemSocket](linux))
	}}
	deck := deckPlugin{&secondInstaller{func(c *kernel.Configurator) {
		c.BindSocket(func(replaced platform.OperatingSystemSocket, bound, declared bool) platform.OperatingSystemSocket {
			return steamDeck{replaced}
		})
	}}}
	h := spawnWith(t, newFake(), nil, game, deck)

	sockets := h.kernel.Describe().Sockets
	index := slices.IndexFunc(sockets, func(socket kernel.SocketDescription) bool {
		return socket.Type == reflect.TypeFor[platform.OperatingSystemSocket]()
	})
	if index < 0 {
		t.Fatal("the description has no platform.OperatingSystemSocket")
	}
	if binders := sockets[index].Binders; !slices.Equal(binders, []kernel.PluginName{"second", "deck"}) {
		t.Errorf("platform.OperatingSystemSocket is bound by %v, want second then deck", binders)
	}
	want := fixedOperatingSystem{"steamos", linux.version, "", ""}
	if got := h.readOperatingSystem(); got != want {
		t.Errorf("OperatingSystem answered %+v, want the override's name and the rest of the binding it replaces, %+v", got, want)
	}
}
