package mcp_test

import (
	"context"
	"encoding/json"
	"maps"
	"net"
	"net/url"
	"reflect"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/google/jsonschema-go/jsonschema"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// spawnBroker answers a client connected over the in-memory transport to the
// broker of a kernel listing a fake provider named "provider", the other
// provider, and mcp, and the harness and the first provider.
func spawnBroker(t *testing.T) (*sdk.ClientSession, *harness, *provider) {
	t.Helper()
	h := newHarness(t)
	fake := newProvider("provider")
	broker := mcp.NewPlugin()
	h.spawn(t, makeLocalConfig(), fake, otherProvider{}, broker)
	return connect(t, broker), h, fake
}

// listTools answers the tools session lists, by name.
func listTools(t *testing.T, session *sdk.ClientSession) map[string]*sdk.Tool {
	t.Helper()
	tools := map[string]*sdk.Tool{}
	for tool, err := range session.Tools(context.Background(), nil) {
		if err != nil {
			t.Fatal(err)
		}
		tools[tool.Name] = tool
	}
	return tools
}

// Every capability bound is listed as a tool named <plugin>_<name>, after the
// plugin that bound it, so two plugins' capabilities of one name stay apart.
func TestToolsAreNamedAfterThePluginThatBoundThem(t *testing.T) {
	session, _, _ := spawnBroker(t)
	names := slices.Sorted(maps.Keys(listTools(t, session)))
	want := []string{
		"other_items", "provider_fail", "provider_hold", "provider_items", "provider_panic", "provider_rename",
	}
	if !slices.Equal(names, want) {
		t.Errorf("the tools listed are %q, want %q", names, want)
	}
}

// A tool carries its capability's description, schemas rendered from its
// request and response types, and the read-only hint as the capability
// states it, never destructive and closed to the world.
func TestAToolDescribesItsCapability(t *testing.T) {
	session, _, _ := spawnBroker(t)
	tools := listTools(t, session)
	items := tools["provider_items"]
	if items.Description != "Lists the names of the items at the indices asked for." {
		t.Errorf("provider_items is described %q", items.Description)
	}
	for _, schema := range []struct {
		name    string
		got     any
		payload reflect.Type
	}{
		{"input", items.InputSchema, reflect.TypeFor[itemsRequest]()},
		{"output", items.OutputSchema, reflect.TypeFor[itemsResponse]()},
	} {
		want, err := jsonschema.ForType(schema.payload, nil)
		if err != nil {
			t.Fatal(err)
		}
		got := decodeJSON(t, schema.got)
		if want := decodeJSON(t, want); !reflect.DeepEqual(got, want) {
			t.Errorf("provider_items' %s schema is %v, want %v", schema.name, got, want)
		}
	}
	for name, readOnly := range map[string]bool{"provider_items": true, "provider_hold": true, "provider_rename": false} {
		annotations := tools[name].Annotations
		if annotations.ReadOnlyHint != readOnly {
			t.Errorf("%s's read-only hint is %v, want %v", name, annotations.ReadOnlyHint, readOnly)
		}
		if annotations.DestructiveHint == nil || *annotations.DestructiveHint {
			t.Errorf("%s is not hinted as not destructive", name)
		}
		if annotations.OpenWorldHint == nil || *annotations.OpenWorldHint {
			t.Errorf("%s is not hinted as closed to the world", name)
		}
	}
}

// A Task's tool answers its response as structured content, from the job the
// call ran, and a write one call makes is read by the next.
func TestATaskAnswersThroughItsTool(t *testing.T) {
	session, _, fake := spawnBroker(t)
	before := callTool(t, session, "provider_items", itemsRequest{Indices: []int{2, 0}})

	checkStructuredContent(t, "provider_items", before, itemsResponse{Names: []string{"lamp", "sword"}})
	if got := fake.itemsRunCount.Load(); got != 1 {
		t.Errorf("provider_items ran %d jobs, want 1", got)
	}
	renamed := callTool(t, session, "provider_rename", renameRequest{Index: 0, Name: "sabre"})
	checkStructuredContent(t, "provider_rename", renamed, renameResponse{Previous: "sword"})
	after := callTool(t, session, "provider_items", itemsRequest{Indices: []int{0}})
	checkStructuredContent(t, "provider_items after the rename", after, itemsResponse{Names: []string{"sabre"}})
}

// Arguments the input schema does not describe are refused as a tool error,
// and the capability is never called.
func TestArgumentsTheSchemaRefusesNeverReachTheCapability(t *testing.T) {
	session, _, fake := spawnBroker(t)
	for _, arguments := range []any{
		map[string]any{"Indexes": []int{0}},
		map[string]any{"Indices": "all"},
	} {
		if result := callTool(t, session, "provider_items", arguments); !result.IsError {
			t.Errorf("provider_items accepted %v, want a tool error", arguments)
		}
	}
	if got := fake.itemsRunCount.Load(); got != 0 {
		t.Errorf("provider_items ran %d jobs, want none", got)
	}
}

// Unavailable is a tool error the agent reads as its Reason.
func TestUnavailableIsAResultTheAgentReads(t *testing.T) {
	session, _, _ := spawnBroker(t)
	result := callTool(t, session, "provider_fail", failRequest{Unavailable: true})
	if !result.IsError {
		t.Error("provider_fail answered Unavailable as no error, want a tool error")
	}
	if text := resultText(t, result); text != unavailableReason {
		t.Errorf("provider_fail answered %q, want %q", text, unavailableReason)
	}
}

// Any other error, and a task that panicked, are tool errors of their text;
// the kernel logs the panic, the broker logs nothing, and the next call is
// answered as before.
func TestOtherErrorsAndAPanicAreToolErrors(t *testing.T) {
	session, h, _ := spawnBroker(t)
	for _, test := range []struct {
		name      string
		arguments any
		want      string
	}{
		{"provider_fail", failRequest{}, errFake.Error()},
		{"provider_panic", emptyMessage{}, capability.ErrUnanswered.Error()},
	} {
		result := callTool(t, session, test.name, test.arguments)
		if !result.IsError {
			t.Errorf("%s answered no error, want a tool error", test.name)
		}
		if text := resultText(t, result); text != test.want {
			t.Errorf("%s answered %q, want %q", test.name, text, test.want)
		}
	}
	if result := callTool(t, session, "provider_items", itemsRequest{}); result.IsError {
		t.Errorf("provider_items answered the error %q after the panic", resultText(t, result))
	}
	if logged := h.loggedErrors(); len(logged) != 1 || !strings.Contains(logged[0].Error(), "the fake panics") {
		t.Errorf("the kernel logged the errors %v, want the fake's panic alone", logged)
	}
	if warnings := h.loggedWarnings(); len(warnings) != 0 {
		t.Errorf("the kernel logged the warnings %q, want none", warnings)
	}
}

// With no Config, mcp listens at http://127.0.0.1:7654/mcp, which it logs
// through LogDebug and logs nothing else; a Config's address and path replace
// the defaults.
func TestEachZeroFieldOfConfigTakesItsDefault(t *testing.T) {
	h := newHarness(t)
	k := h.spawn(t, nil, mcp.NewPlugin())
	if lines := h.loggedDebugLines(k); !slices.Equal(lines, []string{"mcp: http://127.0.0.1:7654/mcp"}) {
		t.Errorf("mcp logged %q through LogDebug, want its URL alone", lines)
	}
	if warnings := h.loggedWarnings(); len(warnings) != 0 {
		t.Errorf("the kernel logged the warnings %q, want none", warnings)
	}
	connectOverHTTP(t, "http://127.0.0.1:7654/mcp")

	configured := h.spawn(t, &mcp.Config{Addr: "127.0.0.1:0", Path: "/agent"}, mcp.NewPlugin())
	address := h.url(t, configured)
	if !strings.HasPrefix(address, "http://127.0.0.1:") || !strings.HasSuffix(address, "/agent") {
		t.Errorf("mcp configured logged %q, want a URL at 127.0.0.1 and /agent", address)
	}
	connectOverHTTP(t, address)
}

// A kernel listing mcp and no provider runs, and lists no tool.
func TestAKernelWithNoProviderListsNoTool(t *testing.T) {
	h := newHarness(t)
	broker := mcp.NewPlugin()
	h.spawn(t, makeLocalConfig(), broker)
	if tools := listTools(t, connect(t, broker)); len(tools) != 0 {
		t.Errorf("mcp listed %d tools, want none", len(tools))
	}
}

// Each kernel listing mcp serves its own tools at an address of its own.
func TestEachKernelListingMcpServesItsOwnTools(t *testing.T) {
	h := newHarness(t)
	first := h.spawn(t, makeLocalConfig(), newProvider("first"), mcp.NewPlugin())
	second := h.spawn(t, makeLocalConfig(), newProvider("second"), mcp.NewPlugin())
	firstURL := h.url(t, first)
	secondURL := h.url(t, second)
	if firstURL == secondURL {
		t.Fatalf("both kernels serve at %s, want an address each", firstURL)
	}
	for k, served := range map[*kernel.Kernel]struct{ url, prefix string }{
		first:  {firstURL, "first_"},
		second: {secondURL, "second_"},
	} {
		tools := listTools(t, connectOverHTTP(t, served.url))
		if len(tools) == 0 {
			t.Errorf("kernel %v serves no tool", k.ID())
		}
		for name := range tools {
			if !strings.HasPrefix(name, served.prefix) {
				t.Errorf("kernel %v serves %s, want only tools named %s...", k.ID(), name, served.prefix)
			}
		}
	}
}

// Stopping mcp stops it accepting calls, and a call in flight is still
// answered.
func TestStoppingAnswersTheCallsInFlightAndAcceptsNoMore(t *testing.T) {
	h := newHarness(t)
	fake := newProvider("provider")
	k := h.spawn(t, makeLocalConfig(), fake, mcp.NewPlugin())
	address := h.url(t, k)
	session := connectOverHTTP(t, address)
	type answer struct {
		result *sdk.CallToolResult
		err    error
	}
	answered := make(chan answer, 1)
	go func() {
		result, err := session.CallTool(context.Background(), &sdk.CallToolParams{Name: "provider_hold", Arguments: emptyMessage{}})
		answered <- answer{result, err}
	}()
	<-fake.holdStarted

	h.supervisor.Destroy(k.ID())
	parsed, err := url.Parse(address)
	if err != nil {
		t.Fatal(err)
	}
	for deadline := time.Now().Add(5 * time.Second); ; time.Sleep(time.Millisecond) {
		connection, err := net.Dial("tcp", parsed.Host)
		if err != nil {
			break
		}
		connection.Close()
		if time.Now().After(deadline) {
			close(fake.holdRelease)
			t.Fatalf("mcp still accepts connections at %s once stopping", parsed.Host)
		}
	}
	close(fake.holdRelease)

	got := <-answered
	if got.err != nil {
		t.Fatalf("the call in flight answered %v, want its answer", got.err)
	}
	if got.result.IsError {
		t.Errorf("the call in flight answered the error %q", resultText(t, got.result))
	}
}

// otherProvider is a fake providing plugin named "other", listed beside a
// provider: it binds a capability named "items" too, which answers no names.
type otherProvider struct{}

func (otherProvider) Name() kernel.PluginName { return "other" }

func (otherProvider) Dependencies() []kernel.PluginName { return nil }

func (otherProvider) Init(c *kernel.Configurator, _ any) error {
	c.BindSocketIfDeclared(capability.Task(c, "items", "Lists no items.",
		func(*kernel.Access) func(k *kernel.Kernel, request itemsRequest) (itemsResponse, error) {
			return func(k *kernel.Kernel, request itemsRequest) (itemsResponse, error) {
				return itemsResponse{}, nil
			}
		}, capability.ReadOnly()))
	return nil
}

func (otherProvider) Start(*kernel.Kernel) error { return nil }

func (otherProvider) Stop(*kernel.Kernel) error { return nil }

func (otherProvider) Destroy() error { return nil }

// checkStructuredContent fails the test unless result, the answer of the
// call named name, holds want as its structured content.
func checkStructuredContent(t *testing.T, name string, result *sdk.CallToolResult, want any) {
	t.Helper()
	if result.IsError {
		t.Fatalf("%s answered the error %q", name, resultText(t, result))
	}
	got := decodeJSON(t, result.StructuredContent)
	if want := decodeJSON(t, want); !reflect.DeepEqual(got, want) {
		t.Errorf("%s answered %v, want %v", name, got, want)
	}
}

// decodeJSON answers value as JSON decodes it into an any, so values of
// different Go types that encode alike compare equal.
func decodeJSON(t *testing.T, value any) any {
	t.Helper()
	encoded, err := json.Marshal(value)
	if err != nil {
		t.Fatal(err)
	}
	var decoded any
	if err := json.Unmarshal(encoded, &decoded); err != nil {
		t.Fatal(err)
	}
	return decoded
}
