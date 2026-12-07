package kernel_test

import (
	"errors"
	"net/http"
	"os"
	"reflect"
	"runtime"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/kernel/internal/typenamefixture"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ecs"
	"github.com/dvoyni/cog/plugins/gamepad"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/mux"
	"github.com/dvoyni/cog/plugins/otosound"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// taggedBox's type argument is an unnamed struct whose tag looks like a
// qualified name. A tag is a string, not a type, and TypeName leaves it alone.
type taggedBox = typenamefixture.Box[struct {
	A int `doc:"see plugins/render/internal/handle.Texture"`
}]

// The fixture package's import path is
// github.com/dvoyni/cog/kernel/internal/typenamefixture, so each of its types
// is named under kernel, the segment before internal.
func TestTypeNameNamesInternalDeclarationsUnderTheirEnclosingPackage(t *testing.T) {
	for _, test := range []struct {
		name string
		typ  reflect.Type
		want string
	}{
		{"plain named type", reflect.TypeFor[kernel.PluginName](), "kernel.PluginName"},
		{"internal named type", reflect.TypeFor[typenamefixture.Font](), "kernel.Font"},
		{"pointer", reflect.TypeFor[*typenamefixture.Font](), "*kernel.Font"},
		{"slice of pointers", reflect.TypeFor[[]*typenamefixture.Frame](), "[]*kernel.Frame"},
		{"array", reflect.TypeFor[[4]typenamefixture.Frame](), "[4]kernel.Frame"},
		{"map", reflect.TypeFor[map[typenamefixture.Font][]typenamefixture.Frame](), "map[kernel.Font][]kernel.Frame"},
		{"channel", reflect.TypeFor[chan typenamefixture.Frame](), "chan kernel.Frame"},
		{"receive channel", reflect.TypeFor[<-chan typenamefixture.Frame](), "<-chan kernel.Frame"},
		{"send channel", reflect.TypeFor[chan<- typenamefixture.Frame](), "chan<- kernel.Frame"},
		{"channel of receive channels", reflect.TypeFor[chan (<-chan typenamefixture.Frame)](), "chan (<-chan kernel.Frame)"},
		{"func", reflect.TypeFor[func(typenamefixture.Font, ...*typenamefixture.Frame) (typenamefixture.Font, error)](),
			"func(kernel.Font, ...*kernel.Frame) (kernel.Font, error)"},
		{"func with one result", reflect.TypeFor[func() typenamefixture.Font](), "func() kernel.Font"},
		{"func with nothing", reflect.TypeFor[func()](), "func()"},
		{"generic with an internal argument", reflect.TypeFor[kernel.Read[*typenamefixture.Font]](), "kernel.Read[*kernel.Font]"},
		{"internal generic", reflect.TypeFor[typenamefixture.Box[typenamefixture.Font]](), "kernel.Box[kernel.Font]"},
		{"nested generic arguments", reflect.TypeFor[kernel.Read[typenamefixture.Box[map[string]*typenamefixture.Frame]]](),
			"kernel.Read[kernel.Box[map[string]*kernel.Frame]]"},
		{"stdlib type", reflect.TypeFor[time.Duration](), "time.Duration"},
		{"stdlib generic with a stdlib argument", reflect.TypeFor[atomic.Pointer[http.Request]](), "atomic.Pointer[http.Request]"},
		{"struct tag in a type argument", reflect.TypeFor[taggedBox](),
			`kernel.Box[struct { A int "doc:\"see plugins/render/internal/handle.Texture\"" }]`},
		{"predeclared type", reflect.TypeFor[int](), "int"},
		{"predeclared interface", reflect.TypeFor[error](), "error"},
		{"unnamed struct", reflect.TypeFor[struct{ Font typenamefixture.Font }](), "struct { Font typenamefixture.Font }"},
		{"nil", nil, "<nil>"},
	} {
		t.Run(test.name, func(t *testing.T) {
			if got := kernel.TypeName(test.typ); got != test.want {
				t.Errorf("TypeName = %q, want %q", got, test.want)
			}
		})
	}
}

// errComposed is what gamePlugin's Init answers once it has read the
// resources, so the spawn stops before any Start.
var errComposed = errors.New("composed")

// Every cog plugin, and a game's plugin registering what ecs and mux install
// per game type, initialized in one kernel: no two resources it holds share a
// name, and none is named under a package no caller imports. The kernel is
// never started, so nothing opens a window, a GPU or an audio device. It is
// skipped on Linux with no display, where platformnative's Init finds no
// window system.
func TestTypeNameNamesEveryResourceOfCogsPluginsDistinctly(t *testing.T) {
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		t.Skip("no display for platformnative")
	}
	game := &gamePlugin{}
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Quit)
	_, err := supervisor.Spawn(nil, runtime.GOMAXPROCS(0),
		platform.NewPlugin(), metronome.NewPlugin(), input.NewPlugin(), gamepad.NewPlugin(), gfx.NewPlugin(), platformnative.NewPlugin(), wgpunative.NewPlugin(),
		render.NewPlugin(), canvas.NewPlugin(), ui.NewPlugin[elementID](), ecs.NewPlugin(), mux.NewPlugin(),
		sfx.NewPlugin(), otosound.NewPlugin(), storefront.NewPlugin(), game)
	if !errors.Is(err, errComposed) {
		t.Fatalf("Spawn answered %v, want gamePlugin's %v", err, errComposed)
	}

	typesByName := map[string][]reflect.Type{}
	for _, resource := range game.resources {
		name := kernel.TypeName(resource.Type)
		typesByName[name] = append(typesByName[name], resource.Type)
	}
	for name, types := range typesByName {
		if len(types) > 1 {
			paths := make([]string, len(types))
			for i, typ := range types {
				stars := ""
				for typ.Kind() == reflect.Pointer && typ.Name() == "" {
					stars += "*"
					typ = typ.Elem()
				}
				paths[i] = stars + typ.PkgPath() + "." + typ.Name()
			}
			t.Errorf("%s names %d resources: %s", name, len(types), strings.Join(paths, ", "))
		}
		if strings.Contains(name, "internal.") {
			t.Errorf("%s names a package no caller imports", name)
		}
	}
}

// elementID is the game's ID type ui's plugin is composed with.
type elementID int

// gameWorld is the world gamePlugin registers.
type gameWorld [1]uint64

// gamePosition is the component gamePlugin registers in gameWorld.
type gamePosition struct{ X, Y float32 }

// gameCommands names the command buffer gamePlugin registers.
type gameCommands struct{}

// gameModel is the model gamePlugin registers with mux.
type gameModel struct{ Scale float32 }

// gameDepth is gameModel's depth.
type gameDepth [2]int64

// gamePlugin, listed last, registers one of each resource ecs and mux install
// for a game's own types, then reads every resource the kernel's description
// holds, and fails its Init so the kernel never starts.
type gamePlugin struct {
	// resources is every resource of the description, in the order
	// initialized.
	resources []kernel.ResourceDescription
}

// Name names gamePlugin.
func (*gamePlugin) Name() kernel.PluginName { return "game" }

// Dependencies names ecs and mux, whose registries gamePlugin registers into.
func (*gamePlugin) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{ecs.PluginName, mux.PluginName}
}

// Init registers a world, a component, refs, keyed refs, a command buffer and
// a model, reads every resource of the description, and answers errComposed.
func (p *gamePlugin) Init(configurator *kernel.Configurator, _ any) error {
	ecs.RegisterWorld[gameWorld](configurator, ecs.WorldOptions{})
	ecs.RegisterComponent[gameWorld, gamePosition](configurator, "position")
	ecs.RegisterRefs[gameWorld, gamePosition](configurator, "positions", ecs.RefsOptions{})
	ecs.RegisterKeyedRefs[gameWorld, ecs.Text, ecs.Text](configurator, "texts", ecs.RefsOptions{})
	ecs.RegisterCommandBuffer[gameWorld, gameCommands](configurator)
	mux.RegisterModel[gameModel, gameDepth](configurator)
	p.resources = configurator.Describe().Resources
	return errComposed
}

// Start does nothing: Init fails, so it never runs.
func (*gamePlugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*gamePlugin) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*gamePlugin) Destroy() error { return nil }
