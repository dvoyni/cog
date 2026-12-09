package kernel

import (
	"flag"
	"fmt"
	"os"
	"reflect"
	"slices"
	"strings"
	"testing"
	"time"
)

// gravityMode is an enum of a config, named on the command line through its
// UnmarshalText.
type gravityMode uint8

const (
	gravityModeEarth gravityMode = iota
	gravityModeLunar
	gravityModeNone
)

func (m *gravityMode) UnmarshalText(text []byte) error {
	switch string(text) {
	case "earth":
		*m = gravityModeEarth
	case "lunar":
		*m = gravityModeLunar
	case "none":
		*m = gravityModeNone
	default:
		return fmt.Errorf("no gravity mode %q", text)
	}
	return nil
}

// worldSize is a struct nested in worldConfig.
type worldSize struct {
	Width  int
	Height int
}

// worldBounds is a struct nested in worldConfig, holding another.
type worldBounds struct {
	Size   worldSize
	Margin int
}

// worldConfig is a plugin's config in the tests of config arguments, with a
// field of each kind they set.
type worldConfig struct {
	Gravity  float32
	Name     string
	Step     time.Duration
	Layers   []int32
	Mode     gravityMode
	Bounds   worldBounds
	Seed     int `json:"seed"`
	Spawn    *worldSize
	Wait     *time.Duration
	Callback func()
}

// withArguments sets os.Args to a program's name followed by arguments for
// the rest of the test.
func withArguments(t *testing.T, arguments ...string) {
	saved := os.Args
	t.Cleanup(func() { os.Args = saved })
	os.Args = append([]string{"game"}, arguments...)
}

// spawnWorlds spawns a kernel of a plugin under each of names, each reading
// a worldConfig with config as the kernel's config, and answers what each
// read and the spawn's failure.
func spawnWorlds(t *testing.T, s *Supervisor, config map[PluginName]any, names ...PluginName) (map[PluginName]*worldConfig, error) {
	t.Helper()
	received := map[PluginName]*worldConfig{}
	plugins := make([]Plugin, len(names))
	for i, name := range names {
		plugins[i] = hookPlugin{name: name, receive: func(config any) { received[name] = PluginConfigOrDefault[worldConfig](config) }}
	}
	_, err := s.Spawn(config, 2, plugins...)
	return received, err
}

func TestConfigArgumentsReachInitOnACopyOfThePartOrOfAZeroConfig(t *testing.T) {
	withArguments(t, "-screen", "panels", "--config", "world/Gravity=-1.6", "-config=world/Name=moon", "--config=sky/Name=night", "-config", "sky/Seed=7")
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	given := &worldConfig{Gravity: -9.8, Seed: 3}
	received, err := spawnWorlds(t, s, map[PluginName]any{"world": given}, "world", "sky")
	if err != nil {
		t.Fatal(err)
	}
	if world := received["world"]; world == given || world.Gravity != -1.6 || world.Name != "moon" || world.Seed != 3 {
		t.Errorf("world read %+v, want a copy of its part with Gravity -1.6 and Name moon", world)
	}
	if given.Gravity != -9.8 || given.Name != "" {
		t.Errorf("the part given became %+v, want it untouched", given)
	}
	if sky := received["sky"]; sky.Name != "night" || sky.Seed != 7 {
		t.Errorf("sky, given no part, read %+v, want Name night and Seed 7", sky)
	}
}

func TestConfigArgumentsApplyOverTheDefault(t *testing.T) {
	withArguments(t, "--config", "world/Name=moon")
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	fallback := &worldConfig{Gravity: -1.6}
	var received *worldConfig
	if _, err := s.Spawn(nil, 2, hookPlugin{name: "world", receive: func(config any) { received = PluginConfigOrDefault(config, fallback) }}); err != nil {
		t.Fatal(err)
	}
	if received == fallback || received.Gravity != -1.6 || received.Name != "moon" {
		t.Errorf("world read %+v, want a copy of the default with Name moon", received)
	}
	if fallback.Name != "" {
		t.Errorf("the default became %+v, want it untouched", fallback)
	}
}

func TestConfigArgumentValuesReachTheirFields(t *testing.T) {
	layers := []int32{1, 2, 3}
	given := &worldConfig{Layers: layers, Bounds: worldBounds{Size: worldSize{Width: 640, Height: 480}, Margin: 4}, Spawn: &worldSize{Width: 1, Height: 2}}
	arguments := []string{
		"world/Name=moon",
		`world/Gravity=-1.6`,
		"world/Step=300ms",
		"world/Wait=\"2s\"",
		"world/Layers=[9]",
		"world/Mode=lunar",
		"world/Bounds/Size/Width=1280",
		`world/Bounds={"Size":{"Height":720}}`,
		"world/seed=42",
		"world/Spawn/Width=5",
	}
	var commandLine []string
	for _, argument := range arguments {
		commandLine = append(commandLine, "--config", argument)
	}
	withArguments(t, commandLine...)
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	received, err := spawnWorlds(t, s, map[PluginName]any{"world": given}, "world")
	if err != nil {
		t.Fatal(err)
	}
	world := received["world"]
	wait := 2 * time.Second
	want := worldConfig{
		Gravity: -1.6,
		Name:    "moon",
		Step:    300 * time.Millisecond,
		Layers:  []int32{9},
		Mode:    gravityModeLunar,
		Bounds:  worldBounds{Size: worldSize{Width: 1280, Height: 720}, Margin: 4},
		Seed:    42,
		Spawn:   &worldSize{Width: 5, Height: 2},
		Wait:    &wait,
	}
	if !reflect.DeepEqual(*world, want) {
		t.Errorf("world read %+v, want %+v", world, want)
	}
	if world.Spawn == given.Spawn {
		t.Error("world read the Spawn given, want a copy of it")
	}
	if !slices.Equal(layers, []int32{1, 2, 3}) || *given.Spawn != (worldSize{Width: 1, Height: 2}) {
		t.Errorf("the part given became %+v with Layers %v, want it untouched", given, layers)
	}
}

func TestConfigArgumentValuesTakeNumbersAndJSONStrings(t *testing.T) {
	withArguments(t, "--config", "world/Mode=2", "--config", "world/Step=5", "--config", `world/Name="123"`)
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	received, err := spawnWorlds(t, s, nil, "world")
	if err != nil {
		t.Fatal(err)
	}
	if world := received["world"]; world.Mode != gravityModeNone || world.Step != 5 || world.Name != "123" {
		t.Errorf("world read %+v, want Mode none from 2, Step 5ns and Name 123", world)
	}
}

func TestConfigArgumentsResolveTheLongestPluginName(t *testing.T) {
	withArguments(t, "--config", "gfx/recording/Name=capture", "--config", "gfx/Name=device")
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	received, err := spawnWorlds(t, s, nil, "gfx", "gfx/recording")
	if err != nil {
		t.Fatal(err)
	}
	if received["gfx"].Name != "device" || received["gfx/recording"].Name != "capture" {
		t.Errorf("gfx read %q and gfx/recording %q, want device and capture", received["gfx"].Name, received["gfx/recording"].Name)
	}
}

func TestConfigArgumentsAfterTheTerminatorAreNotRead(t *testing.T) {
	withArguments(t, "--", "--config", "world/Name=moon")
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	received, err := spawnWorlds(t, s, nil, "world")
	if err != nil {
		t.Fatal(err)
	}
	if received["world"].Name != "" {
		t.Errorf("world read Name %q, want nothing set after --", received["world"].Name)
	}
}

func TestConfigArgumentsThatCannotApplyFailTheSpawn(t *testing.T) {
	for _, test := range []struct {
		name      string
		arguments []string
		want      string
		// initialized is whether the plugins initialize before the spawn
		// fails, or none does.
		initialized bool
	}{
		{"an unknown field", []string{"--config", "world/Wind=3"}, `plugin "world" cannot take --config world/Wind=3`, true},
		{"an unknown nested field", []string{"--config", `world/Bounds={"Depth":3}`}, `--config world/Bounds={"Depth":3}`, true},
		{"a field of a scalar", []string{"--config", "world/Seed/Low=3"}, "--config world/Seed/Low=3", true},
		{"an unfitting value", []string{"--config", "world/Seed=many"}, "--config world/Seed=many", true},
		{"an unknown enum name", []string{"--config", "world/Mode=heavy"}, "--config world/Mode=heavy", true},
		{"an unparsable duration", []string{"--config", "world/Step=soon"}, "--config world/Step=soon", true},
		{"an overflowing number", []string{"--config", "world/Mode=300"}, "--config world/Mode=300", true},
		{"a func", []string{"--config", "world/Callback=1"}, "--config world/Callback=1", true},
		{"no field", []string{"--config", "world=3"}, "--config world=3", true},
		{"a plugin reading no config", []string{"--config", "silent/Name=x"}, `plugin "silent" reads no config, given --config silent/Name=x`, true},
		{"no value", []string{"--config", "world/Name"}, "--config world/Name is not <plugin>/<field path>=<value>", false},
		{"nothing after the flag", []string{"--config"}, "--config is given no", false},
	} {
		t.Run(test.name, func(t *testing.T) {
			withArguments(t, test.arguments...)
			s := NewSupervisor(nil)
			t.Cleanup(s.Terminate)
			var destroyed []PluginName
			destroying := func(name PluginName) func() { return func() { destroyed = append(destroyed, name) } }
			_, err := s.Spawn(nil, 2,
				hookPlugin{name: "earlier", destroy: destroying("earlier")},
				hookPlugin{name: "world", receive: func(config any) { PluginConfigOrDefault[worldConfig](config) }, destroy: destroying("world")},
				hookPlugin{name: "silent", destroy: destroying("silent")},
			)
			if err == nil || !strings.Contains(err.Error(), test.want) {
				t.Fatalf("Spawn failed with %v, want it to say %q", err, test.want)
			}
			if !test.initialized {
				if len(destroyed) != 0 {
					t.Errorf("destroyed %v, want nothing initialized", destroyed)
				}
				return
			}
			if len(destroyed) == 0 || destroyed[len(destroyed)-1] != "earlier" || !slices.Contains(destroyed, "world") {
				t.Errorf("destroyed %v, want the plugins initialized, in reverse", destroyed)
			}
		})
	}
}

func TestConfigArgumentNamingNoPluginIsLoggedAndTheSpawnSucceeds(t *testing.T) {
	withArguments(t, "--config", "weather/Name=rain", "--config", "world/Name=moon")
	handler := &lineLogHandler{}
	s := NewSupervisor(handler)
	t.Cleanup(s.Terminate)
	received, err := spawnWorlds(t, s, nil, "world")
	if err != nil {
		t.Fatal(err)
	}
	if received["world"].Name != "moon" {
		t.Errorf("world read Name %q, want moon", received["world"].Name)
	}
	if len(handler.lines) != 1 || !strings.Contains(handler.lines[0], "names no plugin") {
		t.Errorf("logged %v, want one line saying the argument names no plugin", handler.lines)
	}
}

func TestConfigFlagIsAcceptedByTheGamesFlagParsing(t *testing.T) {
	configFlag := flag.CommandLine.Lookup("config")
	if configFlag == nil {
		t.Fatal("no config flag is registered on flag.CommandLine")
	}
	flags := flag.NewFlagSet("game", flag.ContinueOnError)
	flags.Var(configFlag.Value, "config", configFlag.Usage)
	screen := flags.String("screen", "", "")
	if err := flags.Parse([]string{"--config", "world/Name=moon", "-config=world/Seed=1", "-screen", "panels"}); err != nil {
		t.Fatal(err)
	}
	if *screen != "panels" {
		t.Errorf("the game's own flag read %q, want panels", *screen)
	}
	if err := configFlag.Value.Set("world/Name"); err == nil || !strings.Contains(err.Error(), "<plugin>/<field path>=<value>") {
		t.Errorf("setting a value without = answered %v, want it refused", err)
	}
}
