package kernel

import (
	"fmt"
	"os"
	"slices"
)

// lifecycle runs a kernel's plugins through Init, Start, Stop and Destroy: up
// in plugin order, down in reverse. A step that fails rolls back what that
// step already brought up, and every failure it answers or logs names the
// plugin.
type lifecycle struct {
	// kernel owns the lifecycle: each Init registers into it, Start and Stop
	// are handed it, and failures are logged through its Logger.
	kernel *Kernel
	// plugins is the order Init and Start run in; Stop and Destroy run it in
	// reverse.
	plugins []Plugin
	// config holds each plugin's part by its name, which its Init is handed.
	config map[PluginName]any
}

// init runs every plugin's Init in order, each with its part of config. Two
// plugins of one name, or a dependency not given before the plugin naming
// it, are composition errors, and panic before any Init runs. If an Init
// fails, init destroys the plugins already initialized, in reverse, and
// answers that failure.
func (l *lifecycle) init() error {
	for i, plugin := range l.plugins {
		for _, earlier := range l.plugins[:i] {
			if earlier.Name() == plugin.Name() {
				panic(fmt.Sprintf("kernel: spawning a kernel with two plugins argumentsNamingPlugin %q", plugin.Name()))
			}
		}
	}
	for i, plugin := range l.plugins {
		dependencies := plugin.Dependencies()
		for j, dependency := range dependencies {
			position := slices.IndexFunc(l.plugins, func(other Plugin) bool { return other.Name() == dependency })
			switch {
			case position == i:
				panic(fmt.Sprintf("kernel: plugin %q depends on itself", plugin.Name()))
			case slices.Contains(dependencies[:j], dependency):
				panic(fmt.Sprintf("kernel: plugin %q names its dependency %q twice", plugin.Name(), dependency))
			case position > i:
				panic(fmt.Sprintf("kernel: plugin %q depends on %q, which is given to Spawn after it", plugin.Name(), dependency))
			case position < 0:
				panic(fmt.Sprintf("kernel: plugin %q depends on %q, which is not given to Spawn", plugin.Name(), dependency))
			}
		}
	}
	configArguments, err := l.configArgumentsByPlugin()
	if err != nil {
		return err
	}
	for i, plugin := range l.plugins {
		config := l.config[plugin.Name()]
		var arguments *pluginConfigArguments
		if argumentsNamingPlugin := configArguments[plugin.Name()]; len(argumentsNamingPlugin) > 0 {
			arguments = newPluginConfigArguments(plugin.Name(), config, argumentsNamingPlugin)
			config = arguments
		}
		if err := plugin.Init(&Configurator{kernel: l.kernel, plugin: plugin.Name()}, config); err != nil {
			l.destroyFrom(i - 1)
			return fmt.Errorf("kernel: plugin %q failed to init: %w", plugin.Name(), err)
		}
		if arguments != nil && arguments.err != nil {
			l.destroyFrom(i)
			return arguments.err
		}
	}
	return nil
}

// start runs every plugin's Start in order. If a Start fails, start stops the
// plugins already started, in reverse, not the one that failed, and answers
// that failure.
func (l *lifecycle) start() error {
	for i, plugin := range l.plugins {
		if err := plugin.Start(l.kernel); err != nil {
			l.stopFrom(i - 1)
			return fmt.Errorf("kernel: plugin %q failed to start: %w", plugin.Name(), err)
		}
	}
	return nil
}

// stop runs every plugin's Stop in reverse, logging each failure.
func (l *lifecycle) stop() {
	l.stopFrom(len(l.plugins) - 1)
}

// destroy runs every plugin's Destroy in reverse, logging each failure.
func (l *lifecycle) destroy() {
	l.destroyFrom(len(l.plugins) - 1)
}

// stopFrom runs Stop on plugins[last] down to the first, logging each
// failure.
func (l *lifecycle) stopFrom(last int) {
	for i := last; i >= 0; i-- {
		if err := l.plugins[i].Stop(l.kernel); err != nil {
			l.kernel.logger.LogErr(fmt.Errorf("kernel: plugin %q failed to stop: %w", l.plugins[i].Name(), err))
		}
	}
}

// destroyFrom runs Destroy on plugins[last] down to the first, logging each
// failure.
func (l *lifecycle) destroyFrom(last int) {
	for i := last; i >= 0; i-- {
		if err := l.plugins[i].Destroy(); err != nil {
			l.kernel.logger.LogErr(fmt.Errorf("kernel: plugin %q failed to destroy: %w", l.plugins[i].Name(), err))
		}
	}
}

// configArgumentsByPlugin answers the config arguments of the command line,
// os.Args, by the plugin of this kernel each names. One naming no plugin of
// it is logged and left out, since another kernel of the process may have
// that plugin; a malformed one is the failure answered.
func (l *lifecycle) configArgumentsByPlugin() (map[PluginName][]configArgument, error) {
	if len(os.Args) < 2 {
		return nil, nil
	}
	arguments, err := readConfigArguments(os.Args[1:])
	if err != nil {
		return nil, err
	}
	byPlugin := map[PluginName][]configArgument{}
	for _, argument := range arguments {
		plugin, found := pluginOfConfigArgument(argument.key, l.plugins)
		if !found {
			l.kernel.logger.LogWarn("kernel: --config names no plugin of this kernel", "key", argument.key, "value", argument.value)
			continue
		}
		byPlugin[plugin] = append(byPlugin[plugin], argument)
	}
	return byPlugin, nil
}
