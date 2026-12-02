package capability

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

// PrepareTextFile checks path, a file an agent named for a capability to
// write its text to rather than answer it inline, and creates its
// directories, before the capability does any work for the call. A path that
// is relative, which would resolve against the game's working directory
// rather than the agent's, or does not end in .txt, in any case, and a
// directory that cannot be created, answer Unavailable naming why.
func PrepareTextFile(path string) error {
	if !filepath.IsAbs(path) {
		return Unavailable{Reason: fmt.Sprintf(
			"the path %s is relative: pass an absolute one, since a relative path resolves against the game's working directory rather than yours", path)}
	}
	if !strings.EqualFold(filepath.Ext(path), ".txt") {
		return Unavailable{Reason: fmt.Sprintf("the path %s does not end in .txt, and what is written there is text", path)}
	}
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return Unavailable{Reason: fmt.Sprintf("cannot create the directory of %s: %v", path, err)}
	}
	return nil
}

// WriteTextFile writes text to path, overwriting a file there: the path an
// agent named, once PrepareTextFile has checked it and created its
// directories. A file that cannot be written answers Unavailable naming why.
func WriteTextFile(path, text string) error {
	if err := os.WriteFile(path, []byte(text), 0o644); err != nil {
		return Unavailable{Reason: fmt.Sprintf("cannot write %s: %v", path, err)}
	}
	return nil
}
