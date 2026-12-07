//go:build !race

package xkb

import (
	"os"
	"path/filepath"
	"testing"
)

// readEnglishComposeTable reads testdata's en_US.UTF-8 Compose file.
func readEnglishComposeTable(tb testing.TB) *ComposeTable {
	tb.Helper()
	source, err := os.ReadFile(filepath.Join("testdata", "compose", "en_US.UTF-8", "Compose"))
	if err != nil {
		tb.Fatal(err)
	}
	table, err := ParseComposeTable(source, "en_US.UTF-8")
	if err != nil {
		tb.Fatal(err)
	}
	return table
}

// A feed allocates nothing, nor does reading what it composed: dead_acute
// then e, a Shift between them, composing é. It is left out under the race
// detector, whose runtime allocates on its own.
func TestAComposeFeedAllocatesNothing(t *testing.T) {
	state := NewComposeState(readEnglishComposeTable(t))
	var text string
	allocations := testing.AllocsPerRun(1000, func() {
		state.Feed(testKeysymDeadAcute)
		state.Feed(0xffe1) // Shift_L
		state.Feed(testKeysymE)
		if state.Status() == ComposeComposed {
			text = state.Text()
		}
	})
	if allocations != 0 {
		t.Errorf("a feed allocated %v times, want none", allocations)
	}
	if text != "é" {
		t.Errorf("dead_acute, Shift, e composed %q, want é", text)
	}
}

// BenchmarkComposeFeed feeds dead_acute then e over en_US.UTF-8's table.
func BenchmarkComposeFeed(b *testing.B) {
	state := NewComposeState(readEnglishComposeTable(b))
	b.ReportAllocs()
	for b.Loop() {
		state.Feed(testKeysymDeadAcute)
		state.Feed(testKeysymE)
	}
}

// BenchmarkParseComposeTable reads en_US.UTF-8's Compose file.
func BenchmarkParseComposeTable(b *testing.B) {
	source, err := os.ReadFile(filepath.Join("testdata", "compose", "en_US.UTF-8", "Compose"))
	if err != nil {
		b.Fatal(err)
	}
	for b.Loop() {
		if _, err := ParseComposeTable(source, "en_US.UTF-8"); err != nil {
			b.Fatal(err)
		}
	}
}
