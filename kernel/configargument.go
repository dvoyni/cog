package kernel

import (
	"errors"
	"fmt"
	"strings"
)

// configArgument is one --config of the command line: a key naming a plugin
// and a field of its config, its plugin's name then the field's path, all
// joined by "/", and the value the field is set from.
type configArgument struct {
	key   string
	value string
}

// configArgumentFromSetting answers the config argument of setting,
// <plugin>/<field path>=<value>, failing on a setting without "=".
func configArgumentFromSetting(setting string) (configArgument, error) {
	key, value, hasValue := strings.Cut(setting, "=")
	if !hasValue {
		return configArgument{}, fmt.Errorf("%s is not <plugin>/<field path>=<value>", setting)
	}
	return configArgument{key: key, value: value}, nil
}

// readConfigArguments answers the config arguments among arguments, the
// command line after the program's name, in order. Each is -config or
// --config, followed by "=" or by another argument, and then by
// <plugin>/<field path>=<value>; the arguments after "--" are not read, as
// package flag reads none. A config argument with no setting, or a setting
// without "=", is the failure answered.
func readConfigArguments(arguments []string) ([]configArgument, error) {
	var configArguments []configArgument
	for i := 0; i < len(arguments); i++ {
		if arguments[i] == "--" {
			break
		}
		if !strings.HasPrefix(arguments[i], "-") {
			continue
		}
		name, setting, hasSetting := strings.Cut(strings.TrimPrefix(arguments[i][1:], "-"), "=")
		if name != configFlagName {
			continue
		}
		if !hasSetting {
			if i+1 == len(arguments) {
				return nil, errors.New("kernel: --config is given no <plugin>/<field path>=<value>")
			}
			i++
			setting = arguments[i]
		}
		argument, err := configArgumentFromSetting(setting)
		if err != nil {
			return nil, fmt.Errorf("kernel: --config %w", err)
		}
		configArguments = append(configArguments, argument)
	}
	return configArguments, nil
}

// pluginOfConfigArgument answers the plugin among plugins that key names: the
// one of the longest name that is key or opens it followed by "/", so
// gfx/recording/Field names gfx/recording before gfx. It answers false when
// none does.
func pluginOfConfigArgument(key string, plugins []Plugin) (PluginName, bool) {
	var namedPlugin PluginName
	found := false
	for _, plugin := range plugins {
		name := plugin.Name()
		if (key == string(name) || strings.HasPrefix(key, string(name)+"/")) && (!found || len(name) > len(namedPlugin)) {
			namedPlugin = name
			found = true
		}
	}
	return namedPlugin, found
}
