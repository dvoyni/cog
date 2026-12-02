package capability

import (
	"context"
	"fmt"
	"reflect"

	"github.com/dvoyni/cog/kernel"
)

// Caller calls the capabilities bound in a kernel that lists no broker, each
// found by the plugin that bound it and its name, so a provider tests its own
// capabilities on the harness it already has, with no client and no protocol.
// A plugin of the test's makes it in Init with NewCaller, and the test calls
// through it once the kernel is spawned:
//
//	resp, err := caller.Call[VoicesResponse](k, sfx.PluginName, "voices", VoicesRequest{})
type Caller struct {
	// socket is mcp's socket, which NewCaller declares in the broker's
	// place.
	socket kernel.Socket[Socket]
}

// NewCaller declares mcp's socket in configurator's kernel, optional, as the
// broker does, so the capabilities its plugins bind with BindSocketIfDeclared
// are bound, and answers a Caller of them. The socket is declared once in a
// kernel, so a kernel that lists mcp makes no Caller.
func NewCaller(configurator *kernel.Configurator) *Caller {
	return &Caller{socket: configurator.DeclareSocket[Socket](true)}
}

// Call calls the capability named name that plugin bound, in k, the kernel the
// Caller was made in, with request, and answers its response and its error, as
// the capability returned them, or ErrUnanswered as Socket.Call does. It calls
// a Func as it calls a Task, with no deadline: a Func's body bounds its own
// wait. It waits for the answer, so it is called from outside the kernel once
// it is spawned, never from a task or handler. A capability that is not bound, or
// whose request or response is not of type Req or Resp, is the test's
// mistake, and panics.
func (c *Caller) Call[Resp, Req any](k *kernel.Kernel, plugin kernel.PluginName, name string, request Req) (Resp, error) {
	capability := c.find(plugin, name)
	if capability.RequestType() != reflect.TypeFor[Req]() || capability.ResponseType() != reflect.TypeFor[Resp]() {
		panic(fmt.Sprintf("capability: %q of plugin %q takes %v and answers %v, called as taking %v and answering %v",
			name, plugin, capability.RequestType(), capability.ResponseType(), reflect.TypeFor[Req](), reflect.TypeFor[Resp]()))
	}
	answer, err := capability.Call(context.Background(), k, request)
	response, _ := answer.(Resp)
	return response, err
}

// find answers the capability named name that plugin bound, and panics when
// there is none.
func (c *Caller) find(plugin kernel.PluginName, name string) Socket {
	for _, entry := range c.socket.Entries() {
		if entry.Plugin == plugin && entry.Value.Name() == name {
			return entry.Value
		}
	}
	panic(fmt.Sprintf("capability: plugin %q bound no capability %q", plugin, name))
}
