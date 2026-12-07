package mcp

import (
	"cmp"
	"context"
	"fmt"
	"net"
	"net/http"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// PluginName is mcp's plugin name, and the prefix of the tools it attaches
// itself.
const PluginName kernel.PluginName = "mcp"

// defaultAddress is Config.Addr when it is empty: 127.0.0.1, never localhost,
// whose IPv4 and IPv6 forms a client may resolve apart, at a port below every
// system's ephemeral range, so a client's committed config keeps working.
const defaultAddress = "127.0.0.1:7654"

// defaultPath is Config.Path when it is empty.
const defaultPath = "/mcp"

// defaultTimeout is Config.Timeout when it is zero.
const defaultTimeout = 30 * time.Second

// serverName is how the server introduces itself to a client: it names the
// engine, which is what the person attaching looks at.
const serverName = "cog"

// Config is mcp's part of the kernel's config, under PluginName. Each zero
// field means its default.
type Config struct {
	// Addr is the host and port the server listens on; zero means
	// "127.0.0.1:7654".
	Addr string
	// Path is the HTTP path the server answers at; zero means "/mcp".
	Path string
	// Timeout bounds how long a call waits for its capability's answer, not
	// how long the capability works; zero means 30 s.
	Timeout time.Duration
}

// Plugin is mcp, the broker: it declares the socket capabilities are attached
// to, and serves every capability attached in its kernel to an agent as a tool,
// over streamable HTTP. It attaches one capability of its own, mcp_architecture,
// which answers the kernel's description. It installs no resource, registers
// no task, publishes nothing and subscribes to nothing.
type Plugin struct {
	// address, path and timeout are Config's, each zero replaced by its
	// default.
	address string
	path    string
	timeout time.Duration
	// socket is where providers bind their capabilities.
	socket kernel.Socket[capability.Socket]
	// server holds the tools Start rendered, and httpServer serves it, from
	// Start until Stop.
	server     *sdk.Server
	httpServer *http.Server
	// stopping ends when Stop begins, its cause the Unavailable that the game
	// is shutting down, and so ends every call in flight; cancelCalls ends it.
	stopping    context.Context
	cancelCalls context.CancelCauseFunc
}

// NewPlugin returns mcp.
func NewPlugin() *Plugin { return &Plugin{} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: a provider attaches to mcp's socket whether it is
// listed before mcp or after, and mcp needs no plugin's resource.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init reads Config, declares the socket of capability.Socket, optional, and
// attaches to it mcp_architecture, a read-only capability.Func answering the text
// of the kernel's description, so a kernel where no provider attaches a
// capability still serves that tool. A config of another type than *Config is
// a composition error, and panics.
func (p *Plugin) Init(configurator *kernel.Configurator, config any) error {
	pluginConfig := kernel.PluginConfigOrDefault[Config](config)
	p.address = cmp.Or(pluginConfig.Addr, defaultAddress)
	p.path = cmp.Or(pluginConfig.Path, defaultPath)
	p.timeout = cmp.Or(pluginConfig.Timeout, defaultTimeout)
	p.socket = configurator.DeclareSocket[capability.Socket](true)
	configurator.AttachSocket(capability.Func(architectureName, architectureDescription, answerArchitecture, capability.ReadOnly()))
	return nil
}

// Start renders every capability attached to mcp's socket as a tool named
// <plugin>_<name>, after the plugin that attached it, listens on Config.Addr and
// logs the URL an agent attaches to through LogDebug, "mcp:
// http://127.0.0.1:7654/mcp", and nothing else. The tools are fixed from here
// to the kernel's end. An address it cannot listen on fails Start, and so the
// spawn, naming the address: a second kernel on a taken address fails to
// spawn. Two capabilities that render one tool name, as two of one name bound
// by one plugin do, are a composition error, and panic naming both.
//
// Over HTTP it refuses with 403 Forbidden a request from a browser page of
// another origin than the server's, as the protocol requires, and a request
// that reached 127.0.0.1 naming another host, which guards against DNS
// rebinding.
//
// A call may arrive as soon as Start returns, before the plugins listed after
// mcp have started: list mcp last for its calls to find every plugin started.
func (p *Plugin) Start(k *kernel.Kernel) error {
	p.server = sdk.NewServer(&sdk.Implementation{Name: serverName}, &sdk.ServerOptions{
		// The tools are advertised even when none is bound, and their list
		// never changes, so no client waits for a change.
		Capabilities: &sdk.ServerCapabilities{Tools: &sdk.ToolCapabilities{}},
	})
	p.stopping, p.cancelCalls = context.WithCancelCause(context.Background())
	entryByToolName := map[string]kernel.SocketEntry[capability.Socket]{}
	for _, entry := range p.socket.Entries() {
		name := string(entry.Plugin) + "_" + entry.Value.Name()
		if firstEntry, taken := entryByToolName[name]; taken {
			panic(fmt.Sprintf("mcp: two capabilities render as tool %s: plugin %q's %q, described %q, and plugin %q's %q, described %q",
				name, firstEntry.Plugin, firstEntry.Value.Name(), firstEntry.Value.Description(), entry.Plugin, entry.Value.Name(), entry.Value.Description()))
		}
		entryByToolName[name] = entry
		addTool(p.server, k, name, entry.Value, p.makeCallContext)
	}
	listener, err := net.Listen("tcp", p.address)
	if err != nil {
		return fmt.Errorf("mcp: listening on %s: %w", p.address, err)
	}
	streamableHandler := sdk.NewStreamableHTTPHandler(func(*http.Request) *sdk.Server { return p.server },
		&sdk.StreamableHTTPOptions{
			// Stateless, so the newest protocol revision is served and the
			// agent's hang-up reaches its call; no session outlives a call.
			Stateless:                    true,
			JSONResponse:                 true,
			PropagateRequestCancellation: true,
		})
	handler := http.NewServeMux()
	// The protocol requires the Origin check, which the SDK no longer makes;
	// the SDK's localhost protection stays on.
	handler.Handle(p.path, http.NewCrossOriginProtection().Handler(streamableHandler))
	p.httpServer = &http.Server{Handler: handler}
	go p.httpServer.Serve(listener)
	k.Logger().LogDebug("mcp: http://" + listener.Addr().String() + p.path)
	return nil
}

// Stop ends every call in flight, so each answers Unavailable, "the game is
// shutting down", stops accepting calls, and waits for the calls' handlers to
// return. A Task's job in flight runs on, since jobs still run while Stop
// runs, and its answer is dropped.
func (p *Plugin) Stop(*kernel.Kernel) error {
	p.cancelCalls(capability.Unavailable{Reason: "the game is shutting down"})
	return p.httpServer.Shutdown(context.Background())
}

// Destroy has nothing left to do.
func (*Plugin) Destroy() error { return nil }

// makeCallContext answers the context of one call, made from requestContext,
// which ends when the agent hangs up, and the function that releases it. It
// ends then, once Config.Timeout has passed and when Stop begins, its cause an
// Unavailable naming which.
func (p *Plugin) makeCallContext(requestContext context.Context) (context.Context, context.CancelFunc) {
	ctx, cancel := context.WithCancelCause(context.WithoutCancel(requestContext))
	stopWatchingHangUp := context.AfterFunc(requestContext, func() { cancel(capability.Unavailable{Reason: "the agent hung up"}) })
	stopWatchingStop := context.AfterFunc(p.stopping, func() { cancel(context.Cause(p.stopping)) })
	ctx, cancelTimeout := context.WithTimeoutCause(ctx, p.timeout, capability.Unavailable{Reason: fmt.Sprintf(
		"the game did not answer within %s: it may be paused, or another call may hold what this one needs", p.timeout)})
	return ctx, func() {
		cancelTimeout()
		stopWatchingHangUp()
		stopWatchingStop()
		cancel(nil)
	}
}
