package kernel

import "flag"

// configFlagName names the flag that carries config arguments: --config.
const configFlagName = "config"

// init registers the config flag on flag.CommandLine, so a game's
// flag.Parse, and a test binary's, accept the config arguments Spawn reads.
// A game that defines a config flag of its own panics here, as flag does on
// any name defined twice.
func init() {
	flag.Var(configFlag{}, configFlagName, "sets a plugin's config value, `<plugin>/<field path>=<value>`, for every kernel that has the plugin; give it once per value")
}

// configFlag is the config flag as package flag sees it. It only checks each
// value's form: Spawn reads config arguments from os.Args itself, whether or
// not the game parses its flags.
type configFlag struct{}

func (configFlag) String() string { return "" }

func (configFlag) Set(setting string) error {
	_, err := configArgumentFromSetting(setting)
	return err
}
