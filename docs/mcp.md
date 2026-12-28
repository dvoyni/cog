# An agent playing your game

An AI assistant, such as Claude Code, can attach to your game while it runs: it looks at the picture, finds buttons, presses keys, pauses and steps, and calls tools you add. It does so over MCP, the Model Context Protocol. This page goes from nothing to an agent playing, with `examples/wickwalk` as the example. How it all behaves is in [architecture.md](architecture.md#mcp), and each call in [api.md](api.md). The code here is C; [a game in Zig](../bindings/zig/README.md#an-agent-playing-your-game) has its own.

## 1. Register it, under a flag of your own

In `main()`, after the composition and before `cog_run`:

```c
cog_plugin_register_builtins();
cog_decoder_register_builtins();
#ifdef GAME_MCP
cog_mcp_builtin_register(0, "wickwalk",
                         "Wickwalk: walk a yard at night and light its five lanterns. Click Play first. W, A, S and D "
                         "walk while they are held. A left click throws a spark at the cursor.");
cog_plugin_register_builtin_mcp_tools();
#endif
```

- **The flag** is yours, `-DGAME_MCP` to your compiler here. Leave it out of what players get: a static game built without it carries none of this.
- **0** takes the usual port, 7654. Two games running at once need two ports.
- **The name** tells the agent which game answered.
- **The text** is all an agent knows of your game before it plays. Say what the goal is, which keys and clicks do what, and what takes time: in wickwalk, that the level ends 90 updates after the last lantern is lit.

As the game starts it logs `mcp: wickwalk listens for agents on http://127.0.0.1:7654`. Only programs on the same machine reach it, and any of them may: there is no password.

## 2. Start the game, then connect the agent

Start the game first. Codex and Gemini CLI look for it only as they start, and Claude Code for a few seconds more. To try wickwalk itself: `zig build run-wickwalk -Dmcp`.

Then, once, in your game's folder:

| Agent | How |
|---|---|
| Claude Code | `claude mcp add --transport http wickwalk http://127.0.0.1:7654/mcp` |
| Codex | `codex mcp add wickwalk --url http://127.0.0.1:7654/mcp` |
| Gemini CLI | `gemini mcp add --scope user --transport http wickwalk http://127.0.0.1:7654/mcp` |
| VS Code, not tried | in `.vscode/mcp.json`: `{"servers": {"wickwalk": {"type": "http", "url": "http://127.0.0.1:7654/mcp"}}}` |
| Cursor, not tried | in `.cursor/mcp.json`: `{"mcpServers": {"wickwalk": {"url": "http://127.0.0.1:7654/mcp"}}}` |

Start the agent and ask: "Play this game and finish the first level."

- **You may restart the game** while the agent runs: its next call finds it again.
- **Changed a tool?** Start a new session of the agent too, since it reads the list of tools once.
- **Clicking on another window** takes the focus from the game, which then lets go of the keys the agent holds.

## 3. Name what it should click

An agent finds a button by its text. A name of yours stays the same in every language, and works for a button with a picture alone. It is a component beside the element:

```c
ecs_api->command_buffer_add(buffer, &entity, 1, ui_api->name_component(), &(cog_ui_name){name});
```

`name` is your own text, such as `"play"`. It is not copied, so it must outlive the component.

## 4. Ask what a frame costs

With profiling on, `core_metrics` tells an agent where the time of the next frames goes, their draws and the memory held, your own metrics among them. Turn it on under a flag of its own, right after the builtins and before MCP's lines:

```c
cog_plugin_register_builtins();
#ifdef GAME_PROFILING
cog_core_metrics_register();
#endif
```

It is off otherwise, and the tool then fails, naming that call. To try it: `zig build run-wickwalk -Dmcp -Dprofiling`, then ask: "What makes this game's longest frames long?" To judge a change, have the agent call it before and after. What each metric means, and what to do about it, is in [What your game's frame costs](profiling.md).

## 5. Add a tool of your own

An agent may misread a picture. A tool that says how the game stands, in the game's words, is what helps it most. This one is wickwalk's, shortened:

```c
static bool describe_yard(void *, void *, cog_mcp_call call) {
    if (game.level_index < 0) return mcp_api->call_fail(call, "no level has loaded yet: step the game and ask again");
    mcp_api->call_write_string(call, "level", game.level.name);
    mcp_api->call_write_number(call, "lives", game.lives);
    return true;
}

void yard_tool_register(void) {
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "wickwalk_yard",
        .description = "Where the lamplighter stands and what is around it: the level's name and the lives left.",
        .call = describe_yard,
        .is_read_only = true,
    });
}
```

Register it under the same flag, after the two calls of step 1. `mcp_api` is a variable of your own, `const cog_mcp_api *mcp_api;`:

```c
mcp_api = cog_mcp_api_get();
yard_tool_register();
```

- It runs on the main thread between two updates, so it may read and change the game.
- It returns true once it has answered. If it returns false it is called again the next frame, for up to 30 seconds.
- Give places in window pixels, so that the agent can click there.
- Its description is what the agent chooses it by. Say what it tells and when to ask it.
- A tool may take arguments: numbers, strings, a choice of names, lists and more. See [Offering a tool](architecture.md#offering-a-tool).
- For names you cannot list ahead, take a JSON object of any keys, `COG_MCP_OBJECT`. `call_get_object` gives its text, which you read with `cog_json_open`. For a list of strings, take `COG_MCP_STRINGS`: `call_get_count` counts them and `call_get_item_string` gives each.

## 6. Describe your components

cog's tools show an agent your game's worlds, `ecs_worlds`, `ecs_entities` and `ecs_entity`, and change them, `ecs_change`, `ecs_create` and `ecs_destroy`. They know cog's own components. Of yours they know the name alone, until you describe the fields, as you do for prefabs' files and saves. This is wickwalk's lantern:

```c
typedef struct lantern {
    bool lit;
} lantern;

static const cog_field lantern_fields[] = {COG_FIELD_BOOL(lantern, lit)};

lantern_component = ecs_api->component_register("wickwalk.lantern", sizeof(lantern));
ecs_api->component_describe(lantern_component, &(cog_component_desc){.fields = lantern_fields, .field_count = 1});
```

An agent then finds the lanterns by `"with": ["wickwalk.lantern"]`, reads `{"lit": false}`, and sets it to true. Try it in wickwalk: "Find the wisps in the ECS's world, and stop them all."

- **There is a macro for each kind of field:** numbers, vectors, colours, enums with their names, other entities, resources by their ids. They are all in [Described components](architecture.md#described-components).
- **A tag,** a component with no data, is described by `&(cog_component_desc){0}`.
- **What an agent should see but not set,** such as a value you work out each update, goes in `.inspected`, a second table.
- **A field you leave out** is not shown. Leave out what means nothing outside the game, such as a pointer.
- **The game's code hears of no change.** It sees the new value the next time it reads it, so a count you keep beside a component stays as it was.
- **While the game is paused** the picture stays as it is after a change, until the agent steps the game.

## 7. On a phone

- **Android:** give the game the right to open a socket, `cogtool bundle android --permission android.permission.INTERNET` beside your other flags. With the game running, `adb forward tcp:7654 tcp:7654` on the computer, then connect as in step 2. This was tried on the emulator, not on a phone.
- **The iOS Simulator** shares the Mac's network: connect as in step 2. MCP's own tests pass there, and no agent was tried.
- **A real iPhone** needs a program that forwards the port, and was never tried.

## What is missing

- VS Code and Cursor were not tried, nor was any agent on Windows, where only the tests run.
- A game in a browser has no MCP, since a page cannot listen. Registering it there logs one line and does nothing more.
- No tool saves or loads the game: a tool of your own can.
- A pause stops the updates. What your game moves by the machine's clock goes on.
