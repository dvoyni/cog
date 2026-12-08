package mcp_test

import (
	"context"
	"fmt"
	"slices"
	"strings"
	"sync"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// harness is a supervisor of kernels listing mcp, and what they logged.
type harness struct {
	supervisor *kernel.Supervisor
	// mutex guards what the kernels logged: debugLines by kernel, warnings
	// and errorList.
	mutex      sync.Mutex
	debugLines map[kernel.KernelID][]string
	warnings   []string
	errorList  []error
}

// newHarness answers a harness with no kernel. Its supervisor quits when the
// test ends, and the test waits for its kernels to be gone, so no server
// outlives it.
func newHarness(t *testing.T) *harness {
	t.Helper()
	h := &harness{debugLines: map[kernel.KernelID][]string{}}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(func() {
		h.supervisor.Terminate()
		<-h.supervisor.Done()
	})
	return h
}

// spawn spawns a kernel of plugins on two workers, mcp given config, and
// answers it.
func (h *harness) spawn(t *testing.T, config *mcp.Config, plugins ...kernel.Plugin) *kernel.Kernel {
	t.Helper()
	id, err := h.supervisor.Spawn(map[kernel.PluginName]any{mcp.PluginName: config}, 2, plugins...)
	if err != nil {
		t.Fatal(err)
	}
	return h.supervisor.GetKernel(id)
}

// makeLocalConfig answers a Config listening on a port the system picks, so
// tests never meet on an address.
func makeLocalConfig() *mcp.Config {
	return &mcp.Config{Addr: "127.0.0.1:0"}
}

func (h *harness) LogErr(_ kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.errorList = append(h.errorList, err)
}

func (h *harness) LogWarn(_ kernel.KernelID, msg string, args ...any) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.warnings = append(h.warnings, fmt.Sprint(append([]any{msg}, args...)...))
}

func (h *harness) LogDebug(source kernel.KernelID, msg string, args ...any) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.debugLines[source] = append(h.debugLines[source], fmt.Sprint(append([]any{msg}, args...)...))
}

// loggedDebugLines answers what kernel k logged through LogDebug so far.
func (h *harness) loggedDebugLines(k *kernel.Kernel) []string {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.debugLines[k.ID()])
}

// loggedWarnings answers what the kernels logged through LogWarn so far.
func (h *harness) loggedWarnings() []string {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.warnings)
}

// loggedErrors answers what the kernels logged as errors so far.
func (h *harness) loggedErrors() []error {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.errorList)
}

// url answers the URL kernel k's mcp logged, failing the test unless it
// logged exactly one line.
func (h *harness) url(t *testing.T, k *kernel.Kernel) string {
	t.Helper()
	lines := h.loggedDebugLines(k)
	if len(lines) != 1 {
		t.Fatalf("kernel %v logged %q through LogDebug, want its URL alone", k.ID(), lines)
	}
	url, found := strings.CutPrefix(lines[0], "mcp: ")
	if !found {
		t.Fatalf("kernel %v logged %q, want \"mcp: <url>\"", k.ID(), lines[0])
	}
	return url
}

// connect answers a client session connected to broker's server over the
// SDK's in-memory transport, closed when the test ends.
func connect(t *testing.T, broker *mcp.Plugin) *sdk.ClientSession {
	t.Helper()
	serverTransport, clientTransport := sdk.NewInMemoryTransports()
	serverSession, err := broker.Server().Connect(context.Background(), serverTransport, nil)
	if err != nil {
		t.Fatal(err)
	}
	return connectClient(t, clientTransport, serverSession.Wait)
}

// connectOverHTTP answers a client session connected to the server at url,
// closed when the test ends.
func connectOverHTTP(t *testing.T, url string) *sdk.ClientSession {
	t.Helper()
	return connectClient(t, &sdk.StreamableClientTransport{Endpoint: url, MaxRetries: -1, DisableStandaloneSSE: true}, nil)
}

// connectClient answers a client session connected over transport, which the
// test's end closes before calling wait, if given.
func connectClient(t *testing.T, transport sdk.Transport, wait func() error) *sdk.ClientSession {
	t.Helper()
	client := sdk.NewClient(&sdk.Implementation{Name: "test"}, nil)
	session, err := client.Connect(context.Background(), transport, nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		session.Close()
		if wait != nil {
			wait()
		}
	})
	return session
}

// callTool calls the tool named name with arguments over session, failing the
// test on a protocol error.
func callTool(t *testing.T, session *sdk.ClientSession, name string, arguments any) *sdk.CallToolResult {
	t.Helper()
	result, err := session.CallTool(context.Background(), &sdk.CallToolParams{Name: name, Arguments: arguments})
	if err != nil {
		t.Fatalf("calling %s: %v", name, err)
	}
	return result
}

// resultText answers the text of result's one content.
func resultText(t *testing.T, result *sdk.CallToolResult) string {
	t.Helper()
	if len(result.Content) != 1 {
		t.Fatalf("the result holds %d contents, want 1", len(result.Content))
	}
	text, ok := result.Content[0].(*sdk.TextContent)
	if !ok {
		t.Fatalf("the result holds a %T, want text", result.Content[0])
	}
	return text.Text
}

// expectPanicSaying runs f and fails the test unless it panics with a message
// holding each of want.
func expectPanicSaying(t *testing.T, f func(), want ...string) {
	t.Helper()
	defer func() {
		t.Helper()
		recovered := recover()
		if recovered == nil {
			t.Fatalf("no panic, want one saying %q", want)
		}
		message := fmt.Sprint(recovered)
		for _, part := range want {
			if !strings.Contains(message, part) {
				t.Errorf("panicked with %q, want it to say %q", message, part)
			}
		}
	}()
	f()
}
