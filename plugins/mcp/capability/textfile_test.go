package capability_test

import (
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// Any absolute path is taken, whatever its extension or none.
func TestPrepareTextFileCreatesTheDirectoriesOfAnyAbsolutePathAndWriteTextFileOverwritesIt(t *testing.T) {
	directory := t.TempDir()
	for _, path := range []string{
		filepath.Join(directory, "text", "directories", "frame.txt"),
		filepath.Join(directory, "json", "directories", "frame.json"),
		filepath.Join(directory, "bare", "directories", "frame"),
	} {
		if err := capability.PrepareTextFile(path); err != nil {
			t.Fatalf("PrepareTextFile(%q) answered %v", path, err)
		}
		if info, err := os.Stat(filepath.Dir(path)); err != nil || !info.IsDir() {
			t.Fatalf("PrepareTextFile left no directory for %s: %v", path, err)
		}
		for _, text := range []string{"a longer first text", "second"} {
			if err := capability.WriteTextFile(path, text); err != nil {
				t.Fatalf("WriteTextFile(%q) answered %v", path, err)
			}
			if written, err := os.ReadFile(path); err != nil || string(written) != text {
				t.Errorf("%s holds %q, %v, want %q alone", path, written, err, text)
			}
		}
	}
}

func TestPrepareTextFileRefusesARelativePathAndCreatesNothing(t *testing.T) {
	path := filepath.Join("made", "frame.txt")

	var unavailable capability.Unavailable
	if err := capability.PrepareTextFile(path); !errors.As(err, &unavailable) || !strings.Contains(unavailable.Reason, "is relative: pass an absolute one") {
		t.Errorf("PrepareTextFile(%q) answered %v, want Unavailable saying it is relative", path, err)
	}
	if _, err := os.Stat(filepath.Dir(path)); !errors.Is(err, fs.ErrNotExist) {
		t.Errorf("PrepareTextFile(%q) left %s behind, want nothing created: %v", path, filepath.Dir(path), err)
	}
}

func TestWriteTextFileThatCannotWriteAnswersUnavailableNamingThePath(t *testing.T) {
	directory := t.TempDir()

	var unavailable capability.Unavailable
	if err := capability.WriteTextFile(directory, "text"); !errors.As(err, &unavailable) || !strings.Contains(unavailable.Reason, "cannot write "+directory) {
		t.Errorf("WriteTextFile onto a directory answered %v, want Unavailable naming it", err)
	}
}
