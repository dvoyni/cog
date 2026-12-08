//go:build !cogship

package plugin

import (
	"errors"
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
	"github.com/dvoyni/cog/libs/plugin/testdata/treeplugin"
)

// findCall is one of the calls the tests make for a kind: Library, Resource,
// or, for bin, find itself, since Program would copy into the user's cache.
type findCall struct {
	kind redisttree.KindFolder
	find func(kernel.Plugin, string) (string, error)
}

var findCalls = []findCall{
	{redisttree.KindFolderLibrary, Library},
	{redisttree.KindFolderResource, Resource},
	{redisttree.KindFolderProgram, func(p kernel.Plugin, path string) (string, error) { return find(p, redisttree.KindFolderProgram, path) }},
}

func TestEachCallAnswersTheFileOfThisMachinesPlatformFolder(t *testing.T) {
	skipUnlessTheTreeHoldsThisMachine(t)
	architecture := runtime.GOOS + "_" + runtime.GOARCH
	for _, call := range findCalls {
		for path, folder := range map[string]string{
			"architecture.txt": architecture,
			"system.txt":       runtime.GOOS,
			"shared/all.txt":   "all",
		} {
			file, err := call.find(treeplugin.NewPlugin(), path)
			if err != nil {
				t.Fatalf("%s %q: %v", call.kind, path, err)
			}
			if !filepath.IsAbs(file) {
				t.Errorf("%s %q: answered %s, not an absolute path", call.kind, path, file)
			}
			content, err := os.ReadFile(file)
			if err != nil {
				t.Fatalf("%s %q: %v", call.kind, path, err)
			}
			if want := folder + "/" + string(call.kind); strings.TrimSpace(string(content)) != want {
				t.Errorf("%s %q: answered %s, holding %q, want the file holding %q", call.kind, path, file, content, want)
			}
		}
	}
}

func TestAPathHeldByTwoPlatformFoldersIsAnError(t *testing.T) {
	skipUnlessTheTreeHoldsThisMachine(t)
	for _, call := range findCalls {
		_, err := call.find(treeplugin.NewPlugin(), "twice.txt")
		if err == nil {
			t.Fatalf("%s: a path held twice answered no error", call.kind)
		}
		for _, folder := range []string{"all", runtime.GOOS} {
			if !strings.Contains(err.Error(), filepath.Join("redist", folder, string(call.kind), "twice.txt")) {
				t.Errorf("%s: %q does not name the file in %s", call.kind, err, folder)
			}
		}
	}
}

func TestAMissingPathNamesThePluginTheKindAndEveryFolderLookedIn(t *testing.T) {
	for _, call := range findCalls {
		_, err := call.find(treeplugin.NewPlugin(), "missing.txt")
		if err == nil {
			t.Fatalf("%s: a missing path answered no error", call.kind)
		}
		message := err.Error()
		for _, part := range []string{
			string(treeplugin.PluginName),
			string(call.kind),
			"missing.txt",
			filepath.Join("redist", runtime.GOOS+"_"+runtime.GOARCH, string(call.kind)),
			filepath.Join("redist", runtime.GOOS, string(call.kind)),
			filepath.Join("redist", "all", string(call.kind)),
		} {
			if !strings.Contains(message, part) {
				t.Errorf("%s: %q does not name %s", call.kind, message, part)
			}
		}
	}
}

func TestAPathOutsideTheKindsFolderIsAnError(t *testing.T) {
	for _, path := range []string{"", ".", "../lib/system.txt", "/system.txt", "shared/../system.txt"} {
		for _, call := range findCalls {
			if file, err := call.find(treeplugin.NewPlugin(), path); err == nil {
				t.Errorf("%s %q: answered %s, want an error", call.kind, path, file)
			}
		}
	}
}

func TestNoPluginIsAnError(t *testing.T) {
	for _, call := range findCalls {
		if file, err := call.find(nil, "system.txt"); err == nil {
			t.Errorf("%s: answered %s for no plugin, want an error", call.kind, file)
		}
	}
}

func TestResourceFSListsAndReadsTheResFilesOfThisMachinesPlatformFolders(t *testing.T) {
	skipUnlessTheTreeHoldsThisMachine(t)
	resources, err := ResourceFS(treeplugin.NewPlugin())
	if err != nil {
		t.Fatal(err)
	}
	entries, err := fs.ReadDir(resources, ".")
	if err != nil {
		t.Fatal(err)
	}
	var names []string
	for _, entry := range entries {
		names = append(names, entry.Name())
	}
	if want := []string{"architecture.txt", "shared", "system.txt", "twice.txt"}; !slices.Equal(names, want) {
		t.Errorf("listed %v, want %v", names, want)
	}
	for path, want := range map[string]string{
		"architecture.txt": runtime.GOOS + "_" + runtime.GOARCH + "/res",
		"system.txt":       runtime.GOOS + "/res",
		"shared/all.txt":   "all/res",
	} {
		content, err := fs.ReadFile(resources, path)
		if err != nil {
			t.Fatalf("%q: %v", path, err)
		}
		if strings.TrimSpace(string(content)) != want {
			t.Errorf("%q holds %q, want %q", path, content, want)
		}
	}
}

func TestResourceFSOpeningAPathHeldTwiceIsAnErrorNamingBoth(t *testing.T) {
	skipUnlessTheTreeHoldsThisMachine(t)
	resources, err := ResourceFS(treeplugin.NewPlugin())
	if err != nil {
		t.Fatal(err)
	}
	_, err = resources.Open("twice.txt")
	if err == nil {
		t.Fatal("a path held twice opened")
	}
	for _, folder := range []string{"all", runtime.GOOS} {
		if !strings.Contains(err.Error(), filepath.Join("redist", folder, "res", "twice.txt")) {
			t.Errorf("%q does not name the file in %s", err, folder)
		}
	}
}

func TestResourceFSOpeningAMissingPathIsNotExistNamingEveryFolderLookedIn(t *testing.T) {
	resources, err := ResourceFS(treeplugin.NewPlugin())
	if err != nil {
		t.Fatal(err)
	}
	_, err = resources.Open("missing.txt")
	if !errors.Is(err, fs.ErrNotExist) {
		t.Fatalf("a missing path answered %v, want fs.ErrNotExist", err)
	}
	for _, platformFolder := range []string{runtime.GOOS + "_" + runtime.GOARCH, runtime.GOOS, "all"} {
		if !strings.Contains(err.Error(), filepath.Join("redist", platformFolder, "res")) {
			t.Errorf("%q does not name %s's res folder", err, platformFolder)
		}
	}
	for _, path := range []string{"", "../lib/system.txt", "/system.txt", "shared/../system.txt"} {
		if _, err := resources.Open(path); !errors.Is(err, fs.ErrInvalid) {
			t.Errorf("%q answered %v, want fs.ErrInvalid", path, err)
		}
	}
}

func TestResourceFSOfNoPluginIsAnError(t *testing.T) {
	if _, err := ResourceFS(nil); err == nil {
		t.Error("answered no error for no plugin")
	}
}

func TestABuildMadeWithTrimpathAnswersAnErrorSayingSo(t *testing.T) {
	goCommand, err := exec.LookPath("go")
	if err != nil {
		t.Skip("no go command to build with -trimpath")
	}
	output, err := exec.Command(goCommand, "run", "-trimpath", "./testdata/trimmed").CombinedOutput()
	if err != nil {
		t.Fatalf("go run -trimpath: %v\n%s", err, output)
	}
	lines := strings.Split(strings.TrimSpace(string(output)), "\n")
	if len(lines) != 2 {
		t.Fatalf("a build made with -trimpath printed %q, want a line for Library and one for ResourceFS", output)
	}
	for i, call := range []string{"Library", "ResourceFS"} {
		if !strings.Contains(lines[i], "-trimpath") {
			t.Errorf("%s in a build made with -trimpath answered %q, want an error naming -trimpath", call, lines[i])
		}
	}
}

// skipUnlessTheTreeHoldsThisMachine skips a test on a system or architecture
// treeplugin's tree has no folder for.
func skipUnlessTheTreeHoldsThisMachine(t *testing.T) {
	t.Helper()
	folder := filepath.Join("testdata", "treeplugin", "redist", runtime.GOOS+"_"+runtime.GOARCH)
	if _, err := os.Stat(folder); err != nil {
		t.Skipf("treeplugin's tree has no %s", folder)
	}
}
