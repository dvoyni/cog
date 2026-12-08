// Command trimmed prints what plugin.Library and plugin.ResourceFS answer for
// treeplugin, a line each, for libs/plugin's test to build with -trimpath.
package main

import (
	"fmt"

	"github.com/dvoyni/cog/libs/plugin"
	"github.com/dvoyni/cog/libs/plugin/testdata/treeplugin"
)

func main() {
	found, err := plugin.Library(treeplugin.NewPlugin(), "system.txt")
	fmt.Println(found, err)
	resources, err := plugin.ResourceFS(treeplugin.NewPlugin())
	fmt.Println(resources, err)
}
