//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import "fmt"

// conversion keeps the first error met converting a gfx descriptor into
// wgpu-native's: a value webgpu.h does not name, which wgpu-native aborts the
// process on, answered in Go instead.
type conversion struct {
	err error
}

// failf keeps the error format and arguments make as the conversion's error,
// unless it has one.
func (c *conversion) failf(format string, arguments ...any) {
	if c.err == nil {
		c.err = fmt.Errorf("wgpunative: "+format, arguments...)
	}
}

// tabled answers table's value at value, for one of gfx's enums webgpu.h
// numbers otherwise; for a value table lacks, it fails c, naming what, and
// answers zero.
func tabled[G ~uint32, W any](c *conversion, table map[G]W, value G, what string) W {
	native, found := table[value]
	if !found {
		c.failf("the %s %d names none", what, value)
	}
	return native
}

// numbered answers value as webgpu.h's W, for one of gfx's enums webgpu.h
// numbers alike, up to last; for a value past last, it fails c, naming what.
func numbered[W ~uint32, G ~uint32](c *conversion, value, last G, what string) W {
	if value > last {
		c.failf("the %s %d names none", what, value)
	}
	return W(value)
}

// boolean answers b as a WGPUBool.
func boolean[B ~uint32](b bool) B {
	if b {
		return 1
	}
	return 0
}

// addressOf answers the address of values' first element, nil for none, for
// a descriptor's pointer to an array in a Caller's block.
func addressOf[T any](values []T) *T {
	if len(values) == 0 {
		return nil
	}
	return &values[0]
}
