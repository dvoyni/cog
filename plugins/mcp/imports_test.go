package mcp_test

import (
	"os/exec"
	"strings"
	"testing"
)

// brokerPackage is the one package that may import brokerLibraries.
const brokerPackage = "github.com/dvoyni/cog/plugins/mcp"

// brokerLibraries are the protocol's library and its schema library, which
// the broker alone imports, so binding a capability costs a provider neither.
var brokerLibraries = []string{
	"github.com/modelcontextprotocol/go-sdk",
	"github.com/google/jsonschema-go",
}

// No package of the module but the broker's imports the protocol's library or
// its schema library; a test's own imports are not counted, so a test may
// drive the broker with the protocol's client.
func TestNoOtherPackageImportsTheBrokerLibraries(t *testing.T) {
	output, err := exec.Command("go", "list", "-f", "{{.ImportPath}}{{range .Imports}} {{.}}{{end}}", "github.com/dvoyni/cog/...").Output()
	if err != nil {
		t.Fatalf("listing the module's packages: %v", err)
	}
	brokerListed := false
	for line := range strings.Lines(string(output)) {
		importPath, importList, _ := strings.Cut(strings.TrimSpace(line), " ")
		if importPath == brokerPackage {
			brokerListed = true
			continue
		}
		for _, imported := range strings.Fields(importList) {
			for _, library := range brokerLibraries {
				if imported == library || strings.HasPrefix(imported, library+"/") {
					t.Errorf("%s imports %s", importPath, imported)
				}
			}
		}
	}
	if !brokerListed {
		t.Errorf("listing the module's packages did not list %s", brokerPackage)
	}
}
