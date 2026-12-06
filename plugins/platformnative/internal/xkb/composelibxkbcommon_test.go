package xkb

import (
	"bufio"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

// composeAnswers are libxkbcommon's answers for the Compose files of
// testdata/compose, recorded by testdata/compose/record from libxkbcommon
// 1.13.2.
type composeAnswers struct {
	tables []composeRecordedTable
	names  []composeKeysymName
}

type composeRecordedTable struct {
	name    string
	failed  bool
	entries []composeEntry
	feeds   []composeRecordedFeed
}

// composeEntry is a sequence of a table and what it composes, as libxkbcommon's
// table iterator gives it.
type composeEntry struct {
	sequence string
	keysym   uint32
	text     string
}

type composeRecordedFeed struct {
	line    int
	keysyms []uint32
	steps   []string
}

func readComposeAnswers(t *testing.T) composeAnswers {
	t.Helper()
	file, err := os.Open(filepath.Join("testdata", "compose", "answers.txt"))
	if err != nil {
		t.Fatal(err)
	}
	defer file.Close()
	var answers composeAnswers
	var table *composeRecordedTable
	scanner := bufio.NewScanner(file)
	for line := 1; scanner.Scan(); line++ {
		kind, rest, _ := strings.Cut(scanner.Text(), " ")
		fail := func(err error) { t.Fatalf("answers.txt:%d: %v", line, err) }
		switch kind {
		case "#":
		case "table":
			name, failed := strings.CutSuffix(rest, " failed")
			answers.tables = append(answers.tables, composeRecordedTable{name: name, failed: failed})
			table = &answers.tables[len(answers.tables)-1]
		case "entry":
			sequence, result, _ := strings.Cut(rest, " : ")
			keysym, text, _ := strings.Cut(result, " ")
			e := composeEntry{sequence: sequence, keysym: parseComposeKeysym(keysym, fail)}
			if e.text, err = strconv.Unquote(text); err != nil {
				fail(err)
			}
			table.entries = append(table.entries, e)
		case "feed":
			keysyms, steps, _ := strings.Cut(rest, " : ")
			feed := composeRecordedFeed{line: line, steps: strings.Fields(steps)}
			for _, keysym := range strings.Fields(keysyms) {
				feed.keysyms = append(feed.keysyms, parseComposeKeysym(keysym, fail))
			}
			table.feeds = append(table.feeds, feed)
		case "name":
			quoted, keysym, _ := strings.Cut(rest, " ")
			name, err := strconv.Unquote(quoted)
			if err != nil {
				fail(err)
			}
			answers.names = append(answers.names, composeKeysymName{name, parseComposeKeysym(keysym, fail)})
		default:
			fail(fmt.Errorf("unknown line %q", kind))
		}
	}
	if err := scanner.Err(); err != nil {
		t.Fatal(err)
	}
	return answers
}

func parseComposeKeysym(text string, fail func(error)) uint32 {
	keysym, err := strconv.ParseUint(text, 0, 32)
	if err != nil {
		fail(err)
	}
	return uint32(keysym)
}

// composeEntries walks a table's tree in order, as libxkbcommon's table
// iterator does, giving every sequence and what it composes.
func composeEntries(table *ComposeTable) []composeEntry {
	var entries []composeEntry
	var walk func(node uint32, prefix string)
	walk = func(index uint32, prefix string) {
		if index == 0 {
			return
		}
		node := &table.nodes[index]
		walk(node.lokid, prefix)
		sequence := fmt.Sprintf("%s%#x", prefix, node.keysym)
		if node.leaf {
			entries = append(entries, composeEntry{sequence, node.result, table.text[node.textStart:node.textEnd]})
		} else {
			walk(node.eqkid, sequence+" ")
		}
		walk(node.hikid, prefix)
	}
	if len(table.nodes) > 1 {
		walk(1, "")
	}
	return entries
}

// Every Compose file libxkbcommon was recorded reading, en_US.UTF-8's among
// them, reads into the same sequences composing the same texts and keysyms, or
// fails where libxkbcommon refused it; and every recorded feed, each sequence
// as is or with a modifier put in, a keysym changed, keysyms added or another
// sequence after it cut short, answers what libxkbcommon answered at every
// keysym. The edge files hold the reader's quirks: overrides, escapes,
// modifiers, errors, includes and a file's encoding.
func TestComposeTablesMatchLibxkbcommonOnEveryRecordedFile(t *testing.T) {
	answers := readComposeAnswers(t)
	if len(answers.tables) == 0 || answers.tables[0].name != "en_US.UTF-8/Compose" || len(answers.tables[0].entries) < 5000 {
		t.Fatal("answers.txt does not begin with en_US.UTF-8's thousands of sequences")
	}
	t.Chdir(filepath.Join("testdata", "compose"))
	for _, recorded := range answers.tables {
		t.Run(recorded.name, func(t *testing.T) {
			source, err := os.ReadFile(recorded.name)
			if err != nil {
				t.Fatal(err)
			}
			table, err := ParseComposeTable(source, "en_US.UTF-8")
			if recorded.failed {
				if err == nil {
					t.Fatal("read the file libxkbcommon refuses")
				}
				return
			}
			if err != nil {
				t.Fatal(err)
			}
			got := composeEntries(table)
			for i := range max(len(got), len(recorded.entries)) {
				if i >= len(got) || i >= len(recorded.entries) || got[i] != recorded.entries[i] {
					t.Fatalf("sequence %d: got %v, libxkbcommon %v (of %d and %d)",
						i, at(got, i), at(recorded.entries, i), len(got), len(recorded.entries))
				}
			}
			state := NewComposeState(table)
			for _, feed := range recorded.feeds {
				state.Reset()
				for i, keysym := range feed.keysyms {
					got, keysymIsText := composeStep(&state, keysym)
					if got != feed.steps[i] && !(keysymIsText && strings.HasPrefix(feed.steps[i], got)) {
						t.Fatalf("answers.txt:%d: keysym %d, %#x: got %s, libxkbcommon %s", feed.line, i, keysym, got, feed.steps[i])
					}
				}
			}
		})
	}
}

// composeStep feeds a keysym and answers as the recorder writes libxkbcommon's
// answer. For a sequence whose line gave a keysym and no string,
// libxkbcommon's text is the keysym's character, which the caller looks up:
// the reader answers the step without its text then, and keysymIsText.
func composeStep(state *ComposeState, keysym uint32) (step string, keysymIsText bool) {
	if !state.Feed(keysym) {
		return "I", false
	}
	switch state.Status() {
	case ComposeNothing:
		return "N", false
	case ComposeComposing:
		return "C", false
	case ComposeCancelled:
		return "X", false
	}
	if !state.HasText() && state.Keysym() != 0 {
		return fmt.Sprintf("D:%#x:", state.Keysym()), true
	}
	return fmt.Sprintf("D:%#x:%s", state.Keysym(), strings.ReplaceAll(strconv.Quote(state.Text()), " ", `\x20`)), false
}

func at[T any](values []T, i int) any {
	if i < len(values) {
		return values[i]
	}
	return "none"
}

// Every name the recorder asked libxkbcommon for, in each of its notations,
// names the keysym libxkbcommon named.
func TestComposeKeysymNamesMatchLibxkbcommon(t *testing.T) {
	for _, recorded := range readComposeAnswers(t).names {
		if got := composeKeysymFromName(recorded.name); got != recorded.keysym {
			t.Errorf("%q: got %#x, libxkbcommon %#x", recorded.name, got, recorded.keysym)
		}
	}
}
