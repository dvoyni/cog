package main

import (
	"bytes"
	"os"
	"path/filepath"
	"testing"
)

// wgpuDirectory is internal/wgpu, where go generate runs the generator.
const wgpuDirectory = "../wgpu"

func TestTheGeneratorReproducesTheCommittedCode(t *testing.T) {
	files, err := generate(filepath.Join(wgpuDirectory, ymlPath))
	if err != nil {
		t.Fatal(err)
	}
	for name, generated := range files {
		committed, err := os.ReadFile(filepath.Join(wgpuDirectory, name))
		if err != nil {
			t.Errorf("%s: %v", name, err)
			continue
		}
		if !bytes.Equal(committed, generated) {
			t.Errorf("%s is not what the generator writes: run go generate in internal/wgpu", name)
		}
	}
	matches, err := filepath.Glob(filepath.Join(wgpuDirectory, "*_gen*.go"))
	if err != nil {
		t.Fatal(err)
	}
	for _, match := range matches {
		if _, found := files[filepath.Base(match)]; !found {
			t.Errorf("%s is no file the generator writes", match)
		}
	}
}
