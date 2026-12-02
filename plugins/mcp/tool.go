package mcp

import (
	"context"
	"encoding/json"
	"fmt"
	"reflect"
	"runtime/debug"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/google/jsonschema-go/jsonschema"
	sdk "github.com/modelcontextprotocol/go-sdk/mcp"
)

// addTool renders offered as a tool of server named name, <plugin>_<name>
// after the plugin that bound it, so no provider chooses its prefix, and
// answers its calls by calling offered in k, under the context makeCallContext
// makes of the call's own. Its input and output schemas are its request's and
// response's types, so the SDK refuses arguments they do not describe before
// the capability is called. It is marked read-only as the capability is,
// never destructive, and closed to the world outside the game.
//
// An answer is the response as structured content. Unavailable is a tool
// error the agent reads as its Reason, and any other error, ErrUnanswered for
// a task that panicked among them, a tool error of its text. A call that gave
// up answers Unavailable naming why, and a Func that panicked a tool error
// pointing at the game's log.
func addTool(
	server *sdk.Server,
	k *kernel.Kernel,
	name string,
	offered capability.Socket,
	makeCallContext func(ctx context.Context) (context.Context, context.CancelFunc),
) {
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
	sdk.AddTool(server, tool, func(ctx context.Context, _ *sdk.CallToolRequest, arguments json.RawMessage) (*sdk.CallToolResult, any, error) {
		request := reflect.New(offered.RequestType())
		if err := json.Unmarshal(arguments, request.Interface()); err != nil {
			return nil, nil, err
		}
		ctx, release := makeCallContext(ctx)
		defer release()
		response, err := callCapability(ctx, k, name, offered, request.Elem().Interface())
		return nil, response, err
	})
}

// callCapability calls offered, the capability of the tool named name, in k
// with request under ctx, and answers what it answered, but for two cases. A
// call that gave up, its ctx ended, answering an error answers ctx's cause, the
// Unavailable naming why. A Func that panicked is recovered, its panic logged
// through k's Logger, and answers a tool error pointing at the game's log.
func callCapability(ctx context.Context, k *kernel.Kernel, name string, offered capability.Socket, request any) (response any, err error) {
	defer func() {
		if recovered := recover(); recovered != nil {
			k.Logger().LogErr(fmt.Errorf("mcp: tool %s panicked: %v\n%s", name, recovered, debug.Stack()))
			err = fmt.Errorf("mcp: tool %s failed; see the game's log", name)
		}
	}()
	response, err = offered.Call(ctx, k, request)
	if err != nil && ctx.Err() != nil {
		err = context.Cause(ctx)
	}
	return response, err
}

// makeSchema answers the schema of payload, a request or response of the tool
// named name, each capability.TextValued type it holds a string of the values
// it accepts. A type no schema describes, or one described by no object, is a
// composition error, and panics.
func makeSchema(name string, payload reflect.Type) *jsonschema.Schema {
	textSchemas := map[reflect.Type]*jsonschema.Schema{}
	collectTextSchemas(payload, map[reflect.Type]bool{}, textSchemas)
	schema, err := jsonschema.ForType(payload, &jsonschema.ForOptions{TypeSchemas: textSchemas})
	if err != nil {
		panic(fmt.Sprintf("mcp: tool %q: %v", name, err))
	}
	if schema.Type != "object" {
		panic(fmt.Sprintf("mcp: tool %q: %s crosses as %s, not an object", name, kernel.TypeName(payload), schema.Type))
	}
	return schema
}

// textValuedType is the type of capability.TextValued, which collectTextSchemas
// looks for.
var textValuedType = reflect.TypeFor[capability.TextValued]()

// collectTextSchemas puts in textSchemas the schema of each
// capability.TextValued type payload is or holds, through its fields,
// pointers, slices, arrays and maps' values, the types in visitedTypes
// excepted, and adds every type it walks to visitedTypes. A TextValued type is a leaf: what it
// holds in Go is not what crosses.
func collectTextSchemas(payload reflect.Type, visitedTypes map[reflect.Type]bool, textSchemas map[reflect.Type]*jsonschema.Schema) {
	if visitedTypes[payload] {
		return
	}
	visitedTypes[payload] = true
	if reflect.PointerTo(payload).Implements(textValuedType) {
		textSchemas[payload] = newTextSchema(reflect.New(payload).Interface().(capability.TextValued))
		return
	}
	switch payload.Kind() {
	case reflect.Pointer, reflect.Slice, reflect.Array, reflect.Map:
		collectTextSchemas(payload.Elem(), visitedTypes, textSchemas)
	case reflect.Struct:
		for field := range payload.Fields() {
			collectTextSchemas(field.Type, visitedTypes, textSchemas)
		}
	}
}

// newTextSchema answers the schema of a string value accepts: one of its
// values, or else one its pattern admits, when it has one.
func newTextSchema(value capability.TextValued) *jsonschema.Schema {
	values, otherPattern := value.TextValues()
	listedSchema := &jsonschema.Schema{Type: "string"}
	for _, accepted := range values {
		listedSchema.Enum = append(listedSchema.Enum, accepted)
	}
	if otherPattern == "" {
		return listedSchema
	}
	patternSchema := &jsonschema.Schema{Type: "string", Pattern: otherPattern}
	if len(values) == 0 {
		return patternSchema
	}
	return &jsonschema.Schema{AnyOf: []*jsonschema.Schema{listedSchema, patternSchema}}
}
