# gamepad: hand check

What no test without hardware shows. It needs one gamepad, and a second for some
parts. Run it on each operating system a change reaches, with a gamepad
connected by cable and once over Bluetooth.

The numbers of the gamepads count connections, so they go on rising through the
check.

## One gamepad, with no window

1. Leave every gamepad unplugged, and run
   `go run github.com/dvoyni/cog/plugins/gamepad/cmd/printgamepads` in the
   repository. It prints `reading gamepads, with no window; Ctrl+C ends it` and
   nothing more, and no window opens. It waits for as long as you like.
2. Plug the gamepad in. Within a second it prints `gamepad 1 connected:` with the
   gamepad's name and its type: `Xbox`, `PlayStation`, `Switch` or `Steam Deck`,
   and `unknown` only for one of none of these. On Windows this is the hidden
   window hearing the device.
3. Press and release the lower button of the four on the right. It prints
   `KeyGamepadSouth pressed` and `KeyGamepadOK pressed`, then the same two
   `released`. On a Switch gamepad it is `KeyGamepadCancel` instead of
   `KeyGamepadOK`.
4. Press and release each of the other buttons once: the other three on the
   right, both shoulders, back, start, both sticks pressed in, the four of the
   d-pad, and guide. Each prints its own key `pressed` and `released`, and no
   other but `KeyGamepadOK` or `KeyGamepadCancel`. Windows gives no guide button
   of an Xbox gamepad.
5. Push the left stick fully left, right, up and down, letting it spring back
   each time. It prints `LeftX` down to about `-1.00`, up to about `1.00`, then
   `LeftY` down to about `-1.00` and up to about `1.00`, each back near `0.00`.
6. Do the same with the right stick: the same, of `RightX` and `RightY`.
7. Pull the left trigger slowly all the way and let go, and then the right one.
   It prints `LeftTrigger` rising to `1.00` and back to `0.00`, and
   `KeyGamepadLeftTrigger pressed` and `released` on the way; then the same of
   the right.
8. Hold `KeyGamepadSouth` and unplug the gamepad. It prints `KeyGamepadSouth
   released`, its `KeyGamepadOK` or `KeyGamepadCancel`, and `gamepad 1
   disconnected`, each once.
9. Plug it back in. It prints `gamepad 2 connected:` with the same name and type.
10. Press a button. It prints it for `gamepad 2`.
11. Press Ctrl+C. The command ends by itself within a second.

## Already plugged in

12. Leave the gamepad plugged in and run the command again. It prints `gamepad 1
    connected:` at once.

## Two gamepads

13. Plug in the second, of another type if there is one. It prints `gamepad 2
    connected:` with its own name and type.
14. Press a button on each. Each prints its own number.
15. Unplug the first and leave the second. It prints `gamepad 1 disconnected`
    alone.
16. Press a button on the second. It still prints, for `gamepad 2`.
17. Press Ctrl+C.

## One replaced by another, on Linux and macOS

18. Plug in the first gamepad alone and run the command in a terminal. It prints
    `gamepad 1 connected:`.
19. Press Ctrl+Z, which suspends it. Unplug the first gamepad, plug in the second,
    and run `fg`. It prints `gamepad 1 disconnected` and `gamepad 2 connected:`
    with the second's name and type, and no button.
20. Press Ctrl+C.

## A Steam Deck

21. Build the command with `go build
    github.com/dvoyni/cog/plugins/gamepad/cmd/printgamepads`, add the built
    program to Steam on the Deck as a game that runs in a terminal, and run it
    from there. It prints the Deck's own gamepad with the type `Steam Deck`.

## What a frame allocates

For a DualShock 4 or a DualSense on Windows, once by cable and once over
Bluetooth. Any other gamepad is measured in the same way.

22. Close Steam and every other program that reads gamepads. Plug in the Sony
    gamepad alone, and keep it in your hands.
23. In `plugins/gamepad`, run `go test -run "^$" -bench MachineFrame -benchtime
    3600x .` and, as it runs, move both sticks and press buttons without a pause.
    It polls for 60 seconds and prints nothing until then.
24. It prints `plugged in:` with the gamepad's name and `rumbles: true`. With
    `rumbles: false` its HID device was not read, and the number is not Sony's.
25. The line `BenchmarkMachineFrame` ends in `changes`, `B/op` and `allocs/op`.
    `changes` should be in the thousands, `allocs/op` should be `0`, and `B/op`
    no more than `1`.
26. Write `allocs/op` and `B/op` in the [design](design.md), at *Measured by
    hand*, with the date, the gamepad, and whether by cable or Bluetooth.
