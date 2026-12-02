package mcp_test

import (
	"errors"
	"io/fs"
	"maps"
	"os"
	"path/filepath"
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// architectureMessage is mcp_architecture's request and answer as an agent
// writes and reads them.
type architectureMessage struct {
	Path string `json:"path,omitempty"`
	Text string `json:"text,omitempty"`
}

// spawnArchitecture answers a client connected to the broker of a kernel
// listing a fake provider and mcp, and the kernel.
func spawnArchitecture(t *testing.T) (*sdk.ClientSession, *kernel.Kernel) {
	t.Helper()
	broker := mcp.NewPlugin()
	k := newHarness(t).spawn(t, makeLocalConfig(), newProvider("provider"), broker)
	return connect(t, broker), k
}

// A kernel listing mcp and no provider runs and lists mcp_architecture alone,
// marked read-only.
func TestAKernelWithNoProviderListsMcpArchitectureAlone(t *testing.T) {
	broker := mcp.NewPlugin()
	newHarness(t).spawn(t, makeLocalConfig(), broker)
	tools := listTools(t, connect(t, broker))
	if names := slices.Sorted(maps.Keys(tools)); !slices.Equal(names, []string{"mcp_architecture"}) {
		t.Fatalf("mcp listed %q, want mcp_architecture alone", names)
	}
	if !tools["mcp_architecture"].Annotations.ReadOnlyHint {
		t.Error("mcp_architecture is not hinted as read-only")
	}
}

// mcp_architecture answers the text of the kernel's description inline.
func TestMcpArchitectureAnswersTheTextOfTheKernelsDescription(t *testing.T) {
	session, k := spawnArchitecture(t)
	result := callTool(t, session, "mcp_architecture", architectureMessage{})
	checkStructuredContent(t, "mcp_architecture", result, architectureMessage{Text: k.Describe().String()})
}

// Given a path, mcp_architecture writes the description's text there,
// creating its directories and overwriting a file already there, and answers
// the path alone.
func TestMcpArchitectureWritesItsTextToAPathAndAnswersThePathAlone(t *testing.T) {
	session, k := spawnArchitecture(t)
	directory := t.TempDir()
	existingPath := filepath.Join(directory, "existing.txt")
	if err := os.WriteFile(existingPath, []byte("stale"), 0o644); err != nil {
		t.Fatal(err)
	}
	for _, path := range []string{filepath.Join(directory, "new", "directories", "architecture.txt"), existingPath} {
		result := callTool(t, session, "mcp_architecture", architectureMessage{Path: path})
		checkStructuredContent(t, "mcp_architecture", result, architectureMessage{Path: path})
		written, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		if want := k.Describe().String(); string(written) != want {
			t.Errorf("mcp_architecture wrote %q to %s, want %q", written, path, want)
		}
	}
}

// A path that is not absolute, or does not end in .txt, answers Unavailable
// naming why, and nothing is written.
func TestMcpArchitectureRefusesAPathNotAbsoluteOrNotEndingInTxt(t *testing.T) {
	session, _ := spawnArchitecture(t)
	jsonPath := filepath.Join(t.TempDir(), "architecture.json")
	for _, test := range []struct {
		path string
		want string
	}{
		{"architecture.txt", "the path architecture.txt is relative: pass an absolute one, since a relative path resolves against the game's working directory rather than yours"},
		{jsonPath, "the path " + jsonPath + " does not end in .txt, and what is written there is text"},
	} {
		checkToolError(t, "mcp_architecture", callTool(t, session, "mcp_architecture", architectureMessage{Path: test.path}), test.want)
		if _, err := os.Stat(test.path); !errors.Is(err, fs.ErrNotExist) {
			t.Errorf("mcp_architecture left %s behind, want nothing written: %v", test.path, err)
		}
	}
}
