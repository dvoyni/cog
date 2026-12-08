// Command game is cogship's test game. It imports cogship's two test plugins
// and prints, a line each, where plugin.Library, Resource and Program find
// the files they carry for its system, then whether it was built with the tag
// extra, and the value -ldflags gave linkedValue.
package main

import (
	"fmt"
	"os"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin"
	"github.com/dvoyni/cog/libs/plugin/cmd/cogship/testdata/firstplugin"
	"github.com/dvoyni/cog/libs/plugin/cmd/cogship/testdata/secondplugin"
)

// linkedValue is set by -ldflags=-X main.linkedValue=..., to show the flags
// reached the build.
var linkedValue = "unset"

// builtWithExtra is set by extra.go, built with the tag extra alone.
var builtWithExtra bool

// libraryFiles names firstplugin's library on each system.
var libraryFiles = map[string]string{"windows": "first.dll", "linux": "libfirst.so", "darwin": "libfirst.dylib", "android": "libfirst.so"}

// lookupEntry is a file the game asks plugin to find.
type lookupEntry struct {
	find   func(kernel.Plugin, string) (string, error)
	plugin kernel.Plugin
	path   string
}

func main() {
	first := firstplugin.NewPlugin()
	second := secondplugin.NewPlugin()
	for _, lookup := range []lookupEntry{
		{plugin.Resource, first, "licenses/first.txt"},
		{plugin.Library, first, libraryFiles[runtime.GOOS]},
		{plugin.Program, second, "secondtool"},
		{plugin.Resource, second, "second/platform.txt"},
	} {
		file, err := lookup.find(lookup.plugin, lookup.path)
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		fmt.Println(file)
	}
	fmt.Println(builtWithExtra)
	fmt.Println(linkedValue)
}
