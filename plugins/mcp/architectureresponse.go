package mcp

import (
	"context"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// architectureName is the name mcp binds its own capability under, which the
// broker prefixes with mcp's: the agent calls mcp_architecture.
const architectureName = "architecture"

// architectureDescription is the prose an agent reads to decide whether to
// call mcp_architecture. It names what the answer holds that reading the
// source does not, the locks a task ends up holding, and what a reader would
// get wrong: contention read as a bug, and a handler read as scheduling
// nothing.
const architectureDescription = "What this game's kernel is composed of, as the kernel describes itself: " +
	"the plugins in the order they were listed; every resource, with the plugin that initialized it; every " +
	"socket, with the plugin that declared it and those that bind it; every task, with the plugin that " +
	"registered it and the resources it reads and writes; every event, with its handlers in the order they " +
	"run; and the contention between the tasks. A task's locks include those of the tasks it uses and of its " +
	"parameters, which reading the source does not tell you. Use it to find which plugin owns a resource, " +
	"task or event, what a task really locks, or why one task waits for another. Types and functions are " +
	"named as the source names them, by their package's short name, so you can search for them.\n\n" +
	"Contention lists the tasks that never run at the same time because one writes a resource the other " +
	"reads or writes. That is how shared state works, not a defect: read it to find what serialises, not to " +
	"report a bug. Its resources come first, the one the most task pairs contend on first, then the ten task " +
	"pairs sharing the most resources, the rest counted. Which tasks a handler schedules is not told, since " +
	"that is code, not a declaration: a handler may schedule any task.\n\n" +
	"The description is fixed once the game has started, and calling this changes nothing. Pass `path`, an " +
	"absolute path, to have the text written to that file instead of answered inline: any name will do, its " +
	"directories are created, an existing file is overwritten, and the answer holds only the path."

// architectureRequest is what an agent sends mcp_architecture: where to write
// the description, if anywhere.
type architectureRequest struct {
	// Path, when given, receives the text in place of the answer. It is
	// absolute because a relative one would resolve against the game's working
	// directory, which need not be the agent's.
	Path string `json:"path,omitempty" jsonschema:"absolute path of a file, any name, to write the description to instead of answering it inline; its directories are created and an existing file is overwritten"`
}

// architectureResponse is mcp_architecture's answer: the description's text,
// or, when the request named a file, that file's path alone.
type architectureResponse struct {
	Path string `json:"path,omitempty" jsonschema:"the file the description was written to, when you passed a path"`
	Text string `json:"text,omitempty" jsonschema:"the description, when you passed no path"`
}

// answerArchitecture is the body of mcp_architecture: it answers the text of
// k's description, which is fixed from Start on, so it takes no lock and
// waits for nothing, or writes it to request.Path, creating its directories
// and overwriting the file, and answers the path alone. A path that
// capability.PrepareTextFile refuses, and a file that cannot be written,
// answer capability.Unavailable naming why.
func answerArchitecture(_ context.Context, k *kernel.Kernel, request architectureRequest) (architectureResponse, error) {
	if request.Path == "" {
		return architectureResponse{Text: k.Describe().String()}, nil
	}
	if err := capability.PrepareTextFile(request.Path); err != nil {
		return architectureResponse{}, err
	}
	if err := capability.WriteTextFile(request.Path, k.Describe().String()); err != nil {
		return architectureResponse{}, err
	}
	return architectureResponse{Path: request.Path}, nil
}
