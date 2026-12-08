package plugin

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

func TestASourceFolderNotOnThisMachineIsAnErrorSayingSo(t *testing.T) {
	file := filepath.Join(t.TempDir(), "gone", "plugin.go")
	_, err := findInSource("treeplugin", file, redisttree.KindFolderLibrary, "system.txt")
	if err == nil || !strings.Contains(err.Error(), "not on this machine") {
		t.Errorf("a source folder not on this machine answered %v, want an error saying so", err)
	}
}

func TestProgramCopyIsExecutableAndWrittenOnce(t *testing.T) {
	source := filepath.Join(t.TempDir(), "tool")
	content := []byte("a program")
	if err := os.WriteFile(source, content, 0o444); err != nil {
		t.Fatal(err)
	}
	cache := t.TempDir()
	userCacheDir := func() (string, error) { return cache, nil }
	sum := sha256.Sum256(content)
	want := filepath.Join(cache, "cog", "bin-"+hex.EncodeToString(sum[:])[:12], "tools", "tool")

	copied, err := copyProgram("treeplugin", source, "tools/tool", userCacheDir)
	if err != nil {
		t.Fatal(err)
	}
	if copied != want {
		t.Fatalf("copied to %s, want %s", copied, want)
	}
	read, err := os.ReadFile(copied)
	if err != nil || string(read) != string(content) {
		t.Fatalf("the copy holds %q (%v), want %q", read, err, content)
	}
	info, err := os.Stat(copied)
	if err != nil {
		t.Fatal(err)
	}
	if runtime.GOOS != "windows" && info.Mode().Perm()&0o111 == 0 {
		t.Errorf("the copy's mode is %v, not executable", info.Mode())
	}

	if err := os.WriteFile(copied, []byte("kept"), 0o755); err != nil {
		t.Fatal(err)
	}
	again, err := copyProgram("treeplugin", source, "tools/tool", userCacheDir)
	if err != nil {
		t.Fatal(err)
	}
	if read, _ := os.ReadFile(again); again != want || string(read) != "kept" {
		t.Errorf("a second copy answered %s holding %q, want the first copy kept", again, read)
	}
}
