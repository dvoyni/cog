// Command generate writes internal/wgpu's binding of webgpu.h from
// headers/webgpu.yml, the file webgpu-headers generates webgpu.h from, as
// wgpu-native v29.0.1.1's release ships it: its constants, enums, bitflags,
// structs, object handles and callbacks, and a Caller method for every
// function wgpu-native implements, with the per-target trampolines of the
// callbacks. wgpu.h is written by hand, in internal/wgpu/wgpu.go. Run it with
// go generate in internal/wgpu.
package main

import (
	"fmt"
	"os"
	"path/filepath"
)

// ymlPath is webgpu.yml's path from internal/wgpu, where go generate runs the
// generator.
const ymlPath = "headers/webgpu.yml"

func main() {
	files, err := generate(ymlPath)
	if err != nil {
		fmt.Fprintln(os.Stderr, "generate:", err)
		os.Exit(1)
	}
	for name, contents := range files {
		if err := os.WriteFile(filepath.Clean(name), contents, 0o644); err != nil {
			fmt.Fprintln(os.Stderr, "generate:", err)
			os.Exit(1)
		}
	}
}
