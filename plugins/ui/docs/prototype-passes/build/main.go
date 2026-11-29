// Command build writes demo.html, one file that opens by double-click: the
// page with the engine compiled into it. Run from the prototype's folder:
// go run ./build. PROTOTYPE (cog#981): throwaway.
package main

import (
	"encoding/base64"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

func main() {
	if err := build(); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

func build() error {
	temporary, err := os.MkdirTemp("", "passes")
	if err != nil {
		return err
	}
	defer os.RemoveAll(temporary)

	binary := filepath.Join(temporary, "demo.wasm")
	compile := exec.Command("go", "build", "-ldflags=-s -w", "-o", binary, "./demo")
	compile.Env = append(os.Environ(), "GOOS=js", "GOARCH=wasm", "GOWORK=off")
	compile.Stdout, compile.Stderr = os.Stdout, os.Stderr
	if err := compile.Run(); err != nil {
		return err
	}

	root, err := exec.Command("go", "env", "GOROOT").Output()
	if err != nil {
		return err
	}
	support, err := os.ReadFile(filepath.Join(strings.TrimSpace(string(root)), "lib", "wasm", "wasm_exec.js"))
	if err != nil {
		return err
	}
	wasm, err := os.ReadFile(binary)
	if err != nil {
		return err
	}
	page, err := os.ReadFile(filepath.Join("demo", "page.html"))
	if err != nil {
		return err
	}
	out := strings.Replace(string(page), "/*WASM_EXEC*/", string(support), 1)
	out = strings.Replace(out, "/*WASM*/", base64.StdEncoding.EncodeToString(wasm), 1)
	return os.WriteFile("demo.html", []byte(out), 0o644)
}
