package mcp

import (
	"context"
	"encoding/json"
	"fmt"
	"reflect"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/google/jsonschema-go/jsonschema"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// addTool renders the capability of entry as a tool of server and answers its
// calls by calling the capability in k. The tool is named <plugin>_<name>,
// after the plugin that bound it, so no provider chooses its prefix. Its input
// and output schemas are its request's and response's types, so the SDK
// refuses arguments they do not describe before the capability is called. It
// is marked read-only as the capability is, never destructive, and closed to
// the world outside the game.
//
// An answer is the response as structured content. Unavailable is a tool
// error the agent reads as its Reason, and any other error, ErrUnanswered for
// a task that panicked among them, a tool error of its text.
func addTool(server *sdk.Server, k *kernel.Kernel, entry kernel.SocketEntry[capability.Socket]) {
	offered := entry.Value
	name := string(entry.Plugin) + "_" + offered.Name()
	tool := &sdk.Tool{
		Name:         name,
		Description:  offered.Description(),
		InputSchema:  makeSchema(name, offered.RequestType()),
		OutputSchema: makeSchema(name, offered.ResponseType()),
		Annotations: &sdk.ToolAnnotations{
			ReadOnlyHint:    offered.ReadOnly(),
			DestructiveHint: new(false),
			OpenWorldHint:   new(false),
		},
	}
	sdk.AddTool(server, tool, func(_ context.Context, _ *sdk.CallToolRequest, arguments json.RawMessage) (*sdk.CallToolResult, any, error) {
		request := reflect.New(offered.RequestType())
		if err := json.Unmarshal(arguments, request.Interface()); err != nil {
			return nil, nil, err
		}
		response, err := offered.Call(k, request.Elem().Interface())
		return nil, response, err
	})
}

// makeSchema answers the schema of payload, a request or response of the tool
// named name. A type no schema describes is a composition error, and panics.
func makeSchema(name string, payload reflect.Type) *jsonschema.Schema {
	schema, err := jsonschema.ForType(payload, nil)
	if err != nil {
		panic(fmt.Sprintf("mcp: tool %q: %v", name, err))
	}
	return schema
}
