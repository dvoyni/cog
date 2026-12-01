package input_test

import (
	"encoding/json"
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"regexp"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
)

// TestEveryKeyPrintsAsItsNameAndParsesBack reads the Key constants from
// key.go, in order, so a key added without a name fails here.
func TestEveryKeyPrintsAsItsNameAndParsesBack(t *testing.T) {
	file, err := parser.ParseFile(token.NewFileSet(), "key.go", nil, 0)
	if err != nil {
		t.Fatal(err)
	}
	var names []string
	for _, declaration := range file.Decls {
		group, ok := declaration.(*ast.GenDecl)
		if !ok || group.Tok != token.CONST {
			continue
		}
		for _, spec := range group.Specs {
			for _, name := range spec.(*ast.ValueSpec).Names {
				if name.IsExported() {
					names = append(names, name.Name)
				}
			}
		}
	}
	if len(names) < 100 || names[0] != "KeyUnknown" {
		t.Fatalf("key.go declares %d keys starting %q, want KeyUnknown and the rest", len(names), names[0])
	}
	for index, name := range names {
		key := input.Key(index)
		if got := key.String(); got != name {
			t.Errorf("Key(%d) prints as %q, want %q", index, got, name)
		}
		parsed, err := input.ParseKey(name)
		if err != nil || parsed != key {
			t.Errorf("ParseKey(%q) is %v, %v, want %v", name, parsed, err, key)
		}
	}
	beyond := input.Key(len(names))
	if got, want := beyond.String(), fmt.Sprintf("Key(%d)", len(names)); got != want {
		t.Errorf("the key past the last prints as %q, want %q", got, want)
	}
	if _, err := input.ParseKey(beyond.String()); err == nil {
		t.Errorf("ParseKey(%q) parsed a key past the last", beyond.String())
	}
}

func TestTheKeysThatPrintACharacter(t *testing.T) {
	printing := regexp.MustCompile(`^Key([A-Z]|[0-9]|Numpad[0-9]|Numpad(Decimal|Divide|Multiply|Subtract|Add|Equal)` +
		`|Unknown|Space|Minus|Equal|LeftBracket|RightBracket|Backslash|Semicolon|Apostrophe|Grave|Comma|Period|Slash|IntlBackslash|IntlYen)$`)
	for key := input.KeyUnknown; key <= input.KeyGamepadCancel+1; key++ {
		got := key.PrintsCharacter()
		if want := printing.MatchString(key.String()); got != want {
			t.Errorf("%v prints a character: %v, want %v", key, got, want)
		}
	}
}

func TestKeysAreJSONNames(t *testing.T) {
	type binding struct{ Jump, Fire input.Key }
	encoded, err := json.Marshal(binding{Jump: input.KeySpace, Fire: input.KeyMouseLeft})
	if err != nil {
		t.Fatal(err)
	}
	if got, want := string(encoded), `{"Jump":"KeySpace","Fire":"KeyMouseLeft"}`; got != want {
		t.Fatalf("encoded as %s, want %s", got, want)
	}
	var decoded binding
	if err := json.Unmarshal(encoded, &decoded); err != nil || decoded != (binding{Jump: input.KeySpace, Fire: input.KeyMouseLeft}) {
		t.Fatalf("decoded as %v, %v", decoded, err)
	}
	if err := json.Unmarshal([]byte(`{"Jump":"Ctrl"}`), &decoded); err == nil {
		t.Fatal("a name no key has decoded")
	}
}
