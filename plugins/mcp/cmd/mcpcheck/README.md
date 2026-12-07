# mcpcheck

`github.com/dvoyni/cog/plugins/mcp/cmd/mcpcheck` checks [mcp](../..)'s tools
against a real game, by hand. It opens a window through platformnative and
wgpunative with ui, canvas, sfx over otosound, an ecs world, input and
metronome with the tracks `update` and `render`, and lists mcp last, at its default address. The game is its plugin,
in [`plugin`](plugin): a counter that each update counts up by one, a line in the
window for each counter, and a button that plays a looping piano sound and stops
it, as a gamepad's North button does, Y on an Xbox gamepad, and Space, which the
keyboard gamepad makes North.

It checks what the tests cannot: a real client attached to a real window, a
picture of what is on screen, and a sound heard. The end-to-end test beside it,
`endtoend_test.go`, calls every tool once over HTTP on the same composition run
headless, on uitest's harness with sfx's headless backend.

A capture and an inspection show one moment when their `interpolatedTick`s
match, and that is update's tick in `metronome_time`'s answer: the command has
its render track interpolate against update.

## Steps

Run them in a terminal, from the repository's root, with Go installed and an
agent's client that speaks MCP over streamable HTTP at hand. Each step from 4
on asks the agent to call one tool; the client shows what it answered. Where a
step names a path, give an absolute path of your own, such as one in your home
folder: any name is taken, its folders are made, and a file there is
overwritten.

### Starting

1. Run `go run ./plugins/mcp/cmd/mcpcheck`. A window titled `mcpcheck` opens,
   dark grey, reading `mcpcheck: each update counts every counter up by one`,
   then `counter:` with a number counting up sixty times a second, then a blue
   button, `play the sound`. The terminal prints `[kernel 1] mcp:
   http://127.0.0.1:7654/mcp`, and nothing else but the graphics adapter
   chosen.
2. Attach your client to that URL over streamable HTTP, as its own way of adding
   a server says, or by a `.mcp.json` in the folder it runs in:

   ```json
   { "mcpServers": { "cog": { "type": "http", "url": "http://127.0.0.1:7654/mcp" } } }
   ```

   The client connects with no error.
3. List the server's tools. There are fifteen: `mcp_architecture`,
   `metronome_time`, `render_capture`, `render_inspection`,
   `canvas_inspection`, `ui_inspection`, `input_send`, `input_state`,
   `ecs_world`, `ecs_entity`, `ecs_query`, `ecs_spawn`, `ecs_despawn`,
   `ecs_update` and `sfx_voices`. A client that shows annotations marks all
   read-only but `metronome_time`, `input_send`, `ecs_spawn`, `ecs_despawn` and
   `ecs_update`.

### The composition and the time

4. Call `mcp_architecture` with no arguments. Its `text` opens with `plugins, in
   the order given to Spawn:` and lists `metronome`, `platform`, `input`,
   `gamepad`, `gfx`, `platformnative`, `wgpunative`, `render`, `canvas`, `ui`,
   `sfx`, `otosound`, `ecs`, `mcpcheck` and `mcp`, then the resources, sockets, tasks with their
   locks, events with their handlers, and which tasks never run together.
5. Call `metronome_time` with `action` `status`. It answers two tracks:
   `update`, `fixedStep`, its `step` a sixtieth of a second, 0.0167, and
   `render`, `variable`, its `minInterval` 0.0042, neither paused, each with a `tick` in the hundreds or
   more, and `beats` 0.
6. Call `metronome_time` with `action` `pause` and `tracks` `["update"]`. It
   answers `update` paused and `render` not. In the window the counter stops,
   and the window goes on being drawn: it does not grey out or say it is not
   responding.
7. Call `ui_inspection` with no arguments. Its `text` holds `# ui inspection`,
   then `# canvas inspection` and `# render inspection`. ui's part says the
   tree was `laid out in update` the tick `update` stopped at, with each
   element's place in the window, and canvas's part quotes the texts drawn,
   among them `"counter: <n>"` with the number the window shows. Its
   `interpolatedTick` is update's tick too.
8. Call `render_capture` with `path` an absolute path, such as
   `<home>/mcpcheck/paused.png`. It answers one still at that path, its
   `interpolatedTick` update's paused tick, `windowWidth` 640 and
   `windowHeight` 360, and `pixelWidth` and `pixelHeight` those times your
   display's scale. The file is a PNG of the window, the counter at the number
   it stopped on.
9. Call `ui_inspection` again. Its `tick` is later than step 7's, its tree
   laid out in the same update, and its `"counter: <n>"` the same number:
   pausing `update` froze ui's counter while the capture still wrote a
   picture.

### The world

10. Call `ecs_world`. It answers one world, `Game`, with `entities` 1,
    `agentWrites` 0, and one component, `counter`, of `population` 1.
11. Call `ecs_query` with `components` `["counter"]`. It answers `total` 1,
    `truncated` false, and the entity `0v1` with `counter`'s value `{"Value":
    <the number in the window>}`.
12. Call `ecs_entity` with `entity` `0v1`. It answers the same value.
13. Call `ecs_update` with `entity` `0v1` and `set` `{"counter": {"Value":
    1000}}`. It answers `counter` `changed`. The window still shows the number it
    stopped on: ui lays out on update, which is paused.
14. Call `ecs_spawn` with `components` `{"counter": {"Value": 7}}`. It answers
    the entity `1v1`. The window is unchanged.
15. Call `metronome_time` with `action` `stepOnce` and `tracks` `["update"]`. It
    answers `beats` 1, `update` still paused and its tick one more. The window
    now shows two counters, `counter: 8` and `counter: 1001`, standing still.
16. Call `ecs_despawn` with `entity` `1v1`. It answers `wasAlive` true; called
    again, `wasAlive` false. `ecs_world` then answers `entities` 1 and
    `agentWrites` 3.
17. Call `metronome_time` with `action` `resume` and `tracks` `["update"]`. It
    answers neither track paused. The window shows one counter again, counting
    up from 1002.

### The frames

18. Call `render_capture` with `path` `<home>/mcpcheck/burst%02d.png`, `amount`
    3 and `interval` 30. It answers three stills, `burst00.png`, `burst01.png`
    and `burst02.png`, their `tick`s 30 apart or more and their
    `interpolatedTick`s rising. Each file shows the counter higher than the one
    before.
19. Call `canvas_inspection` with `path` `<home>/mcpcheck/canvas.txt`. It
    answers that `path` and no `text`. The file holds `# canvas inspection`,
    with the window's camera, its batches and the text it drew, then `# render
    inspection`.
20. Call `render_inspection` with no arguments. Its `text` opens with `frame`,
    its `tick`, and `interpolated tick`, then the frame's command lists, passes
    and draws.

### Input and sound

21. Call `input_state`. It answers no `keys`, no `modifiers`, a pointer of the
    window `mcpcheck`, and a gamepad for each one plugged in, none otherwise.
22. Ask the agent to click the button `play the sound` with `input_send`,
    finding where it is from `ui_inspection`: a `move` to its middle, in window
    points, then `key_down` and `key_up` of `KeyMouseLeft`. It answers the
    pointer `inside` the window where it moved it. The piano loop plays, over
    and over, and the button reads `stop the sound`.
23. Call `sfx_voices`. It answers one voice, `path` `pianoroll.ogg`, `loop`
    true, its `playhead` between 0 and its `duration`, 1.1, and the device
    `otosound`, `ready`.
24. Call `input_send` with the steps `key_down` and then `key_up` of `KeySpace`.
    The sound stops, and the button reads `play the sound` again.
    `sfx_voices` then answers no voice and, among its `endings`,
    `pianoroll.ogg` `stopped`.
25. Call `input_send` with the steps `gamepad_down` and then `gamepad_up` of
    `KeyGamepadNorth`, a button of the agent's own gamepad. The sound plays
    again, and the button reads `stop the sound`. Do it once more: the sound
    stops.
26. Call `input_send` with the steps `key_down` of `KeyW`, `gamepad_down` of
    `KeyGamepadSouth`, and `gamepad_axis` `GamepadAxisLeftX` to 0.5. It answers
    `KeyW` among the `keys`, `agent` true, and a gamepad named `Agent` holding
    `KeyGamepadSouth` and `KeyGamepadOK`, its `GamepadAxisLeftX` at 0.5: keys,
    buttons and axes cross by their names. `input_state` answers the same.
27. Call `input_send` with `key_up` of `KeyW`, `gamepad_up` of
    `KeyGamepadSouth`, and `gamepad_axis` `GamepadAxisLeftX` to 0. It answers no
    `keys`, and the `Agent` gamepad holding nothing, every axis at 0.

### Ending

28. Close the window. The command ends within a second, and the client's next
    call fails to reach the server.
