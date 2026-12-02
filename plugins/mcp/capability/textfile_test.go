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

func TestPrepareTextFileCreatesTheDirectoriesOfAnAbsoluteTxtPathAndWriteTextFileOverwritesIt(t *testing.T) {
	path := filepath.Join(t.TempDir(), "new", "directories", "frame.TXT")

	if err := capability.PrepareTextFile(path); err != nil {
		t.Fatalf("PrepareTextFile(%q) answered %v", path, err)
	}
	if info, err := os.Stat(filepath.Dir(path)); err != nil || !info.IsDir() {
		t.Fatalf("PrepareTextFile left no directory for %s: %v", path, err)
	}
	for _, text := range []string{"a longer first text", "second"} {
		if err := capability.WriteTextFile(path, text); err != nil {
			t.Fatalf("WriteTextFile answered %v", err)
		}
		if written, err := os.ReadFile(path); err != nil || string(written) != text {
			t.Errorf("the file holds %q, %v, want %q alone", written, err, text)
		}
	}
}

func TestPrepareTextFileRefusesARelativePathOrOneNotEndingInTxtAndCreatesNothing(t *testing.T) {
	jsonPath := filepath.Join(t.TempDir(), "made", "frame.json")
	for _, test := range []struct {
		path string
		want string
	}{
		{filepath.Join("made", "frame.txt"), "is relative: pass an absolute one"},
		{jsonPath, "does not end in .txt"},
	} {
		var unavailable capability.Unavailable
		if err := capability.PrepareTextFile(test.path); !errors.As(err, &unavailable) || !strings.Contains(unavailable.Reason, test.want) {
			t.Errorf("PrepareTextFile(%q) answered %v, want Unavailable saying it %s", test.path, err, test.want)
		}
		if _, err := os.Stat(filepath.Dir(test.path)); !errors.Is(err, fs.ErrNotExist) {
			t.Errorf("PrepareTextFile(%q) left %s behind, want nothing created: %v", test.path, filepath.Dir(test.path), err)
		}
	}
}

func TestWriteTextFileThatCannotWriteAnswersUnavailableNamingThePath(t *testing.T) {
	directory := t.TempDir()

	var unavailable capability.Unavailable
	if err := capability.WriteTextFile(directory, "text"); !errors.As(err, &unavailable) || !strings.Contains(unavailable.Reason, "cannot write "+directory) {
		t.Errorf("WriteTextFile onto a directory answered %v, want Unavailable naming it", err)
	}
}
