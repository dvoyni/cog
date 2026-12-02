package mcp_test

import (
	"io"
	"net/http"
	"net/url"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp"
)

// spawnServer answers the URL mcp logged in a kernel listing the fake
// provider and mcp.
func spawnServer(t *testing.T) string {
	t.Helper()
	h := newHarness(t)
	k := h.spawn(t, makeLocalConfig(), newProvider("provider"), mcp.NewPlugin())
	return h.url(t, k)
}

// postToolsList posts to address a request listing the tools, from a client
// that never initialized, prepared by prepare, and answers the response and
// its body.
func postToolsList(t *testing.T, address string, prepare func(request *http.Request)) (*http.Response, string) {
	t.Helper()
	request, err := http.NewRequest(http.MethodPost, address, strings.NewReader(`{"jsonrpc":"2.0","id":1,"method":"tools/list"}`))
	if err != nil {
		t.Fatal(err)
	}
	request.Header.Set("Content-Type", "application/json")
	request.Header.Set("Accept", "application/json, text/event-stream")
	prepare(request)
	return send(t, request)
}

// send sends request and answers its response and body.
func send(t *testing.T, request *http.Request) (*http.Response, string) {
	t.Helper()
	response, err := http.DefaultClient.Do(request)
	if err != nil {
		t.Fatal(err)
	}
	defer response.Body.Close()
	body, err := io.ReadAll(response.Body)
	if err != nil {
		t.Fatal(err)
	}
	return response, string(body)
}

// A request from a browser page of another origin is refused with 403
// Forbidden, as the protocol requires, and one of the server's own origin, or
// from a client that is no browser and names none, is served.
func TestARequestFromAnotherOriginIsForbidden(t *testing.T) {
	address := spawnServer(t)
	parsed, err := url.Parse(address)
	if err != nil {
		t.Fatal(err)
	}
	for _, test := range []struct {
		name   string
		header string
		value  string
		want   int
	}{
		{"no origin", "", "", http.StatusOK},
		{"the server's origin", "Origin", "http://" + parsed.Host, http.StatusOK},
		{"another origin", "Origin", "http://evil.example", http.StatusForbidden},
		{"another port", "Origin", "http://127.0.0.1:1", http.StatusForbidden},
		{"a cross-site fetch", "Sec-Fetch-Site", "cross-site", http.StatusForbidden},
	} {
		response, _ := postToolsList(t, address, func(request *http.Request) {
			if test.header != "" {
				request.Header.Set(test.header, test.value)
			}
		})
		if response.StatusCode != test.want {
			t.Errorf("a request from %s answered %s, want %d", test.name, response.Status, test.want)
		}
	}
}

// A request that reached 127.0.0.1 naming another host, as a page that
// rebound its domain's DNS to 127.0.0.1 sends, is refused with 403 Forbidden,
// even when its origin is that host's.
func TestARequestNamingAnotherHostIsForbidden(t *testing.T) {
	address := spawnServer(t)
	for _, origin := range []string{"", "http://evil.example"} {
		response, _ := postToolsList(t, address, func(request *http.Request) {
			request.Host = "evil.example"
			if origin != "" {
				request.Header.Set("Origin", origin)
			}
		})
		if response.StatusCode != http.StatusForbidden {
			t.Errorf("a request naming evil.example from origin %q answered %s, want 403", origin, response.Status)
		}
	}
}

// The server keeps no session: a client that never initialized is served
// each request, none answered with a session, and a GET, which would open a
// session's stream, is refused.
func TestTheServerKeepsNoSession(t *testing.T) {
	address := spawnServer(t)
	for range 2 {
		response, body := postToolsList(t, address, func(*http.Request) {})
		if response.StatusCode != http.StatusOK {
			t.Fatalf("listing the tools answered %s %q, want 200", response.Status, body)
		}
		if session := response.Header.Get("Mcp-Session-Id"); session != "" {
			t.Errorf("listing the tools answered the session %q, want none", session)
		}
		if !strings.Contains(body, "provider_items") {
			t.Errorf("listing the tools answered %q, want provider_items among them", body)
		}
	}
	request, err := http.NewRequest(http.MethodGet, address, nil)
	if err != nil {
		t.Fatal(err)
	}
	request.Header.Set("Accept", "text/event-stream")
	if response, body := send(t, request); response.StatusCode != http.StatusMethodNotAllowed {
		t.Errorf("a GET answered %s %q, want 405", response.Status, body)
	}
}

// A second kernel listing mcp at an address a live kernel's mcp listens on
// fails to spawn, naming the address, and the first serves on.
func TestASecondKernelOnATakenAddressFailsToSpawn(t *testing.T) {
	h := newHarness(t)
	first := h.spawn(t, makeLocalConfig(), newProvider("provider"), mcp.NewPlugin())
	address := h.url(t, first)
	parsed, err := url.Parse(address)
	if err != nil {
		t.Fatal(err)
	}
	_, err = h.supervisor.Spawn(map[kernel.PluginName]any{mcp.PluginName: &mcp.Config{Addr: parsed.Host}}, 2, mcp.NewPlugin())
	if err == nil {
		t.Fatalf("a second kernel spawned at %s, want the spawn to fail", parsed.Host)
	}
	if !strings.Contains(err.Error(), parsed.Host) {
		t.Errorf("the spawn failed with %q, want the address %s named", err, parsed.Host)
	}
	if tools := listTools(t, connectOverHTTP(t, address)); tools["provider_items"] == nil {
		t.Errorf("the first kernel serves %d tools after the second failed, want provider_items among them", len(tools))
	}
}
