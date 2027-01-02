# Release checklist

What tests cannot judge, ticked by hand on real hardware before each release ([Testing in architecture.md](architecture.md#testing)). Each section is one place the release runs: a system, or a browser on a system, as Targets names them. For each release its sections are copied whole into the release's issue, each a task list, and ticked there; [macOS, notarized](#macos-notarized) is copied only once the owner has a paid Apple Developer Program membership, which it needs, and [The iPhone](#the-iphone) runs outside v0.1.0's release gate, under [#1672](https://github.com/dvoyni/cog/issues/1672), and is copied only once it runs, when the owner tests on an iPhone. An item that fails gets an issue of its own, and is ticked once fixed and run again.

Each section opens with how to run it, then its items, each saying what to do and what should be seen. The examples' items come from the comment each example's `main.c` opens with, the `ui` example's from its `example.c`, Pop's from its `main.zig`, and the release game's, wickwalk's, from its controls. The commands run in a fresh clone of the release candidate's commit, `<commit>`, with Zig 0.17.1 first on `PATH`; its CI run, `<run id>`, has passed every job, which `gh run list --repo dvoyni/cog --workflow ci.yml --commit <commit>` shows, and its zips are that run's artifacts: `zips-linux` for Windows, Linux, Android and the web, `zips-macos` for macOS and iOS. The examples' folders, which `zig build examples` writes into `zig-out/examples/`, give each bundle its files, and the host's `cogtool`, which `zig build` puts in `zig-out/bin`, makes the bundles.

- [macOS](#macos)
- [macOS, notarized](#macos-notarized)
- [Windows](#windows)
- [Linux, on X11](#linux-on-x11)
- [Linux, on Wayland](#linux-on-wayland)
- [The web: Chrome on Windows](#the-web-chrome-on-windows)
- [The web: Edge on Windows](#the-web-edge-on-windows)
- [The web: Firefox on Windows](#the-web-firefox-on-windows)
- [The web: Chrome on macOS](#the-web-chrome-on-macos)
- [The web: Firefox on macOS](#the-web-firefox-on-macos)
- [The web: Safari on macOS](#the-web-safari-on-macos)
- [The web on Linux, without WebGPU](#the-web-on-linux-without-webgpu)
- [The web: Chrome on Android](#the-web-chrome-on-android)
- [The web: Safari on iOS](#the-web-safari-on-ios)
- [The iPhone](#the-iphone), outside v0.1.0's release gate, under [#1672](https://github.com/dvoyni/cog/issues/1672), until the owner tests on an iPhone
- [The Android phone](#the-android-phone)
- [Steam](#steam)
- [Network](#network)
- [Localization](#localization)
- [Prefabs](#prefabs)
- [Models](#models)
- [Characters](#characters)
- [Faces](#faces)
- [Terrain](#terrain)

## macOS

On the owner's Mac. The log is Terminal's, where each bundle's executable is run.

1. The suite, natively, in both thread modes, with no test skipped for want of a GPU or focus:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build test
   zig build test -Dsingle-thread
   ```

2. Every example and the release game as an ad hoc signed `.app`, with `cogtool bundle macos`. The examples take the triple, so they are built for macOS 13 and every Apple-silicon Mac, as [Targets in architecture.md](architecture.md#targets) names them, not for this Mac's own version and chip, as the host's target would build them; `cogtool` runs only here, so it is the host's:

   ```sh
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=aarch64-macos -Doptimize=ReleaseFast
   gh run download <run id> --repo dvoyni/cog --name zips-macos --dir zips
   unzip -q zips/cog-0.2.0-macos-aarch64-release.zip -d zips/macos
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle macos --out bundles/macos --cog zips/macos --name $name \
       --id com.dvoyni.cog.$name --version 0.2.0 --files stage/$name zig-out/examples/$name/$name
   done
   ```

3. Start each one from Finder for its icon, and from Terminal for its log: `bundles/macos/<name>.app/Contents/MacOS/<name>`. Have at hand: the French (AZERTY) input source, the Japanese (Romaji) one and the Korean 2-Set one, added in System Settings > Keyboard > Input Sources; a five-button mouse and a trackpad; each pad the owner has among Xbox, PlayStation and Switch Pro; and wired headphones.

**Each example and the release game running**

- [ ] Open each `.app` in `bundles/macos` from Finder: each starts, and the Dock shows it by its name with cog's icon.
- [ ] Run `bundles/macos/minimal.app/Contents/MacOS/minimal`: it logs `cog 0.2.0`, opens no window and ends at once, and `echo $?` then prints `0`.
- [ ] Run `bundles/macos/files.app/Contents/MacOS/files`, and read its log: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Run it again: the run number is one more.
- [ ] Run `bundles/macos/slice.app/Contents/MacOS/slice`: a window titled "cog: the thin slice" shows a sprite and a line of text, and a short tone is heard once as it starts. Close the window: it ends, and its log holds no error.
- [ ] Run `bundles/macos/sprites.app/Contents/MacOS/sprites`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. Its log reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Run `bundles/macos/text.app/Contents/MacOS/text`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Run `bundles/macos/meshes.app/Contents/MacOS/meshes`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Run `bundles/macos/debug.app/Contents/MacOS/debug`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, run `bundles/macos/sound.app/Contents/MacOS/sound` and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. Its log holds no error.
- [ ] Run `bundles/macos/lifecycle.app/Contents/MacOS/lifecycle` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. Its log has `device lost and made again: loss <n>` for each, and no error.
- [ ] Run `bundles/macos/ui.app/Contents/MacOS/ui`: a window titled "cog: ui" shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. Its log holds no error.
- [ ] Run `bundles/macos/wickwalk.app/Contents/MacOS/wickwalk`: a window titled "Wickwalk" shows its title menu over the dimmed yard, `Wickwalk` above Play, Settings and Quit. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] Run `zig build run-<name> -Dsingle-thread` for each example, wickwalk included: each shows and behaves as its item above says, but plays no sound, since native single-thread mode opens no audio output, and its log holds no error.

**Input**

- [ ] Open the input example on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with the input menu in the menu bar: the prompt reads Z Q S D, those keys, at the same places, move the marker, and the keys held are listed by their AZERTY labels.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off and the marker moves again.
- [ ] In the input example, with text input on, type `nihon` through the Japanese (Romaji) input source, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and once committed its characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone. Cancel a second composition: nothing joins the line.
- [ ] In the input example, move the mouse over the window: its position follows. Press each of its five buttons: each one's count rises once a press. Turn the wheel a notch at a time: the total moves by whole notches. On a trackpad, two-finger scrolling gives fractions of a notch.
- [ ] In the input example, click: the cursor hides and holds still, the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`, and moving the mouse turns the pointer. Press Escape: the cursor shows again, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W, a mouse button and a pad's button, then switch to another application: the line reads `focus lost: every key, button and finger held was released`, nothing is listed as held, and a cursor lock is let go. Switch back: `focus gained`.
- [ ] Connect an Xbox pad with the input example open, which macOS reads once the window is open: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad. Open the close prompt: it reads `A: save  X: don't  B: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, which macOS reads once the window is open: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad. Open the close prompt: it reads `Cross: save  Square: don't  Circle: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, which macOS reads once the window is open: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad. Open the close prompt: it reads `B: save  Y: don't  A: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each. On a trackpad, two-finger scrolling moves them at once, along both axes. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Cmd+A selects all, Option with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through the Japanese (Romaji) input source: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with the Korean 2-Set input source, click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, and Quit there quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the Mac's speakers and goes on from where it was, with no click, and its log holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back. Do the same with AirPods, if there are some, taking them out of your ears: the sound moves to the Mac's speakers.
- [ ] In wickwalk, listen: the music, an Ogg Vorbis loop streamed from data.pack, starts once it has loaded, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Run `bundles/macos/files.app/Contents/MacOS/files`: its log reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**Closing, minimising and fullscreen**

- [ ] In wickwalk, click the window's close button: `Save before quitting?` and `Y: save  N: don't  Esc: play on` show and the game holds. Press Esc: it plays on. Click the window's close button and press Y: it saves and quits. Start it again: it begins at the level and the score its saved yard began with.
- [ ] In wickwalk, click the window's close button and press N: it quits without saving. In a new run, click the window's close button twice: the second quits.
- [ ] In the lifecycle example, click the window's close button: `close requested: close again to save and quit` shows and it keeps running. Click the window's close button again: `closed again: saved, quitting` shows and it ends.
- [ ] In the lifecycle example, minimise it with its yellow button, wait five seconds and restore it: `minimized` is logged while it is minimised, from an update, and `restored` once it is back.
- [ ] In the lifecycle example, switch to another application and back, then resize the window: `focus lost`, `focus gained` and `resized to <w> by <h>` show and are logged.
- [ ] In wickwalk, press Option-Return: the game fills the screen, its art refitted; press it again: the window comes back at its size. Do the same with F11, with Fn where the top row is media keys.
- [ ] In wickwalk, switch to another application: the game pauses.
- [ ] In wickwalk, click the window's green button: it goes fullscreen in a Space of its own once the animation ends; move the pointer to the top of the screen and click the green button again: the window comes back.
- [ ] With the lifecycle example running, run `sudo memory_pressure -S -l warn` in another Terminal: `low memory: a game frees its caches here` shows and is logged once, at the next update.
- [ ] With a second display at another scale, if there is one, drag wickwalk's window onto it: the art refits and the text stays crisp.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. Its log holds no error.

## macOS, notarized

On the owner's Mac: the release game once more, signed with the owner's Developer ID and notarized by Apple. It needs a paid Apple Developer Program membership, for a Developer ID Application certificate and Apple's notary service, so it runs once the owner has one ([#1673](https://github.com/dvoyni/cog/issues/1673)); until then a release goes out without it.

1. The macOS section's steps 1 and 2, which make the clone, the host's `cogtool`, the macOS zip unpacked in `zips/macos` and the release game's files in `stage/wickwalk`. Where they ran on this commit, go on at step 2, in that clone.

2. The release game signed with the owner's Developer ID and notarized; the credentials are stored once, under a profile name:

   ```sh
   xcrun notarytool store-credentials cog-notary --apple-id <Apple ID> --team-id <team id>
   zig-out/bin/cogtool bundle macos --out bundles/macos-notarized --cog zips/macos --name wickwalk \
     --id com.dvoyni.cog.wickwalk --version 0.2.0 --sign "Developer ID Application: <name> (<team id>)" \
     --notarize cog-notary --files stage/wickwalk zig-out/examples/wickwalk/wickwalk
   ditto -c -k --keepParent bundles/macos-notarized/wickwalk.app wickwalk-notarized.zip
   ```

**Opening after a download**

- [ ] Download `wickwalk-notarized.zip` through a browser, as another user would get it, and open the `.app` it unpacks to: it starts with no Gatekeeper warning, and `spctl --assess --type execute --verbose` on it prints `accepted` and `source=Notarized Developer ID`.

## Windows

On the owner's Windows box, in Git Bash. The log is Git Bash's, where each exe is run; an exe opened from Explorer shows it in a console window of its own.

1. The suite, natively, in both thread modes, with no test skipped for want of a GPU or focus:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build test
   zig build test -Dsingle-thread
   ```

2. Every example and the release game as a folder, with `cogtool bundle windows`. Each exe's icon and version are resources, so `--resources` writes them first, `zig cc` links them into the exe from the zip, and the exe is bundled:

   ```sh
   zig build -Doptimize=ReleaseFast
   zig build examples -Doptimize=ReleaseFast
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   powershell -NoProfile -Command "Expand-Archive -Force zips/cog-0.2.0-windows-x86_64-release.zip zips/windows"
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.exe
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle windows --out bundles/windows/$name --cog zips/windows --name $name \
       --version 0.2.0 --resources build/$name
     zig cc -target x86_64-windows-gnu -O2 -std=c23 -Izips/windows/include examples/$name/*.c \
       build/$name/resources.rc zips/windows/lib/libcog.a -lws2_32 -luserenv -lunwind -ladvapi32 \
       -lole32 -lshell32 -luser32 -limm32 -lwinhttp -o build/$name/$name.exe
     zig-out/bin/cogtool bundle windows --out bundles/windows/$name --cog zips/windows --name $name \
       --version 0.2.0 --files stage/$name build/$name/$name.exe
   done
   ```

3. Have at hand: the French (AZERTY) keyboard and Microsoft IME for Japanese and for Korean, added in Settings > Time & language > Language & region; a five-button mouse; an Xbox pad and a PlayStation or Switch Pro pad; and wired headphones.

**Each example and the release game running**

- [ ] Open each folder in `bundles\windows` in Explorer: each exe shows cog's icon, and its Properties > Details show its name and version 0.2.0. Double-click it: it starts, with cog's icon on the taskbar.
- [ ] Run `bundles/windows/minimal/minimal.exe`: it logs `cog 0.2.0`, opens no window and ends at once, and `echo $?` then prints `0`.
- [ ] Run `bundles/windows/files/files.exe`, and read its log: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Run it again: the run number is one more.
- [ ] Run `bundles/windows/slice/slice.exe`: a window titled "cog: the thin slice" shows a sprite and a line of text, and a short tone is heard once as it starts. Close the window: it ends, and its log holds no error.
- [ ] Run `bundles/windows/sprites/sprites.exe`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. Its log reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Run `bundles/windows/text/text.exe`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Run `bundles/windows/meshes/meshes.exe`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Run `bundles/windows/debug/debug.exe`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, run `bundles/windows/sound/sound.exe` and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. Its log holds no error.
- [ ] Run `bundles/windows/lifecycle/lifecycle.exe` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. Its log has `device lost and made again: loss <n>` for each, and no error.
- [ ] Run `bundles/windows/ui/ui.exe`: a window titled "cog: ui" shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. Its log holds no error.
- [ ] Run `bundles/windows/wickwalk/wickwalk.exe`: a window titled "Wickwalk" shows its title menu over the dimmed yard, `Wickwalk` above Play, Settings and Quit. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] Run `zig build run-<name> -Dsingle-thread` for each example, wickwalk included: each shows and behaves as its item above says, but plays no sound, since native single-thread mode opens no audio output, and its log holds no error.

**Input**

- [ ] Open the input example on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with Win+Space: the prompt reads Z Q S D, those keys, at the same places, move the marker, and the keys held are listed by their AZERTY labels.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off and the marker moves again.
- [ ] In the input example, with text input on, type `nihon` through Microsoft IME in Hiragana mode, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and once committed its characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone. Cancel a second composition: nothing joins the line.
- [ ] In the input example, move the mouse over the window: its position follows. Press each of its five buttons: each one's count rises once a press. Turn the wheel a notch at a time: the total moves by whole notches.
- [ ] In the input example, click: the cursor hides and holds still, the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`, and moving the mouse turns the pointer. Press Escape: the cursor shows again, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W, a mouse button and a pad's button, then switch to another application: the line reads `focus lost: every key, button and finger held was released`, nothing is listed as held, and a cursor lock is let go. Switch back: `focus gained`.
- [ ] If the box has a touch screen: in the input example, put fingers down: each is listed with its id and position, and the first drives the mouse.
- [ ] Connect an Xbox pad with the input example open: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad. Open the close prompt: it reads `A: save  X: don't  B: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad. Open the close prompt: it reads `Cross: save  Square: don't  Circle: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad. Open the close prompt: it reads `B: save  Y: don't  A: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Ctrl+A selects all, Ctrl with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through Microsoft IME in Hiragana mode: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with Microsoft IME for Korean, click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, and Quit there quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the box's speakers and goes on from where it was, with no click, and its log holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Vorbis loop streamed from data.pack, starts once it has loaded, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Run `bundles/windows/files/files.exe`: its log reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**Closing, minimising and fullscreen**

- [ ] In wickwalk, click the window's close button: `Save before quitting?` and `Y: save  N: don't  Esc: play on` show and the game holds. Press Esc: it plays on. Click the window's close button and press Y: it saves and quits. Start it again: it begins at the level and the score its saved yard began with.
- [ ] In wickwalk, click the window's close button and press N: it quits without saving. In a new run, click the window's close button twice: the second quits.
- [ ] In the lifecycle example, click the window's close button: `close requested: close again to save and quit` shows and it keeps running. Click the window's close button again: `closed again: saved, quitting` shows and it ends.
- [ ] In the lifecycle example, minimise it with its title bar's button, wait five seconds and restore it: `minimized` is logged while it is minimised, from an update, and `restored` once it is back.
- [ ] In the lifecycle example, switch to another application and back, then resize the window: `focus lost`, `focus gained` and `resized to <w> by <h>` show and are logged.
- [ ] In wickwalk, press F11: the game fills the screen, its art refitted; press it again: the window comes back at its size. Do the same with Alt+Enter.
- [ ] In wickwalk, switch to another application: the game pauses.
- [ ] With a second display at another scale, if there is one, drag wickwalk's window onto it: the window keeps its size on screen, the art refits and the text stays crisp; the lifecycle example logs `resized to <w> by <h>` as it crosses.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. Its log holds no error. On Windows the loading screen shows for a single update.

## Linux, on X11

On the owner's Linux box, natively, in its X11 desktop session, in a clone such as `~/cog-release`. The log is the shell's, where each program is run.

1. The suite, natively, in both thread modes, with no test skipped for want of a GPU or focus. The tests that post keys, move the pointer or make devices through uinput would act on the machine's own input, so they run on GitHub Actions' disposable runners alone and skip here, as their lines say:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build test
   zig build test -Dsingle-thread
   ```

2. Every example and the release game as a folder, with `cogtool bundle linux`, and the release game's `.desktop` entry and icons installed for the user:

   ```sh
   zig build -Doptimize=ReleaseFast
   zig build examples -Doptimize=ReleaseFast
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-linux-x86_64-release.zip -d zips/linux
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle linux --out bundles/linux/$name --cog zips/linux --name $name \
       --files stage/$name zig-out/examples/$name/$name
   done
   mkdir -p ~/.local/share/applications ~/.local/share/icons
   cp bundles/linux/wickwalk/wickwalk.desktop ~/.local/share/applications/
   cp -R bundles/linux/wickwalk/icons/hicolor ~/.local/share/icons/
   ```

3. Make every run X11's, and check it: with `WAYLAND_DISPLAY` unset, `WAYLAND_DEBUG` prints nothing:

   ```sh
   unset WAYLAND_DISPLAY
   WAYLAND_DEBUG=client bundles/linux/slice/slice 2>wayland.log    # close its window
   grep -c wl_ wayland.log                       # 0
   ```

4. Have at hand: the pads, plugged in by USB or paired over Bluetooth, each readable by the user as `/dev/input/event<n>`, as the desktop's udev rules open a pad's node to the user at the seat; IBus running in the session with a Japanese engine, Mozc from `ibus-mozc`, and a Korean one, Hangul from `ibus-hangul`, which IBus lists once restarted; and wired headphones on the box:

   ```sh
   for node in /dev/input/event*; do [ -r "$node" ] && echo "$node: $(cat /sys/class/input/${node##*/}/device/name)"; done
                                                   # the nodes open to the user, each pad's among them
   ibus restart && ibus engine mozc-jp
   ```

**Each example and the release game running**

- [ ] Check the release game's entry: `desktop-file-validate ~/.local/share/applications/wickwalk.desktop` prints nothing, and the desktop's application menu lists `wickwalk` with cog's icon, as the desktop makes it from the entry.
- [ ] Run `bundles/linux/minimal/minimal`: it logs `cog 0.2.0`, opens no window and ends at once, and `echo $?` then prints `0`.
- [ ] Run `bundles/linux/files/files`, and read its log: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Run it again: the run number is one more.
- [ ] Run `bundles/linux/slice/slice`: a window titled "cog: the thin slice" shows a sprite and a line of text, with cog's icon on the taskbar and in the window switcher, and a short tone is heard once as it starts. Close the window: it ends, and its log holds no error.
- [ ] Run `bundles/linux/sprites/sprites`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. Its log reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Run `bundles/linux/text/text`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Run `bundles/linux/meshes/meshes`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Run `bundles/linux/debug/debug`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, run `bundles/linux/sound/sound` and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. Its log holds no error.
- [ ] Run `bundles/linux/lifecycle/lifecycle` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. Its log has `device lost and made again: loss <n>` for each, and no error.
- [ ] Run `bundles/linux/ui/ui`: a window titled "cog: ui" shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. Its log holds no error.
- [ ] Run `bundles/linux/wickwalk/wickwalk`: a window titled "Wickwalk" shows its title menu over the dimmed yard, `Wickwalk` above Play, Settings and Quit. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] Run `zig build run-<name> -Dsingle-thread` for each example, wickwalk included: each shows and behaves as its item above says, but plays no sound, since native single-thread mode opens no audio output, and its log holds no error.

**Input**

- [ ] Open the input example on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with `setxkbmap fr` (and back with `setxkbmap us`): the prompt reads Z Q S D, those keys, at the same places, move the marker, and the keys held are listed by their AZERTY labels.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off and the marker moves again.
- [ ] In the input example, with text input on, type `nihon` through IBus's Mozc engine in Hiragana mode, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and once committed its characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone. Cancel a second composition: nothing joins the line.
- [ ] In the input example, move the mouse over the window: its position follows. Press each of its five buttons: each one's count rises once a press. Turn the wheel a notch at a time: the total moves by whole notches.
- [ ] In the input example, click: the cursor hides and holds still, the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`, and moving the mouse turns the pointer. Press Escape: the cursor shows again, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W, a mouse button and a pad's button, then switch to another application: the line reads `focus lost: every key, button and finger held was released`, nothing is listed as held, and a cursor lock is let go. Switch back: `focus gained`.
- [ ] Connect an Xbox pad with the input example open: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad, where its driver has force feedback. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad, where its driver has force feedback. Open the close prompt: it reads `A: save  X: don't  B: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad, where its driver has force feedback. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad, where its driver has force feedback. Open the close prompt: it reads `Cross: save  Square: don't  Circle: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad, where its driver has force feedback. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad, where its driver has force feedback. Open the close prompt: it reads `B: save  Y: don't  A: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Ctrl+A selects all, Ctrl with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through IBus's Mozc engine in Hiragana mode: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with IBus's Hangul engine, after `ibus engine hangul`, click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, and Quit there quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones from the box: the sound moves to the box's speakers and goes on from where it was, with no click, and its log holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Vorbis loop streamed from data.pack, starts once it has loaded, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Run `bundles/linux/files/files`: its log reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**Closing, minimising and fullscreen**

- [ ] In wickwalk, click the window's close button: `Save before quitting?` and `Y: save  N: don't  Esc: play on` show and the game holds. Press Esc: it plays on. Click the window's close button and press Y: it saves and quits. Start it again: it begins at the level and the score its saved yard began with.
- [ ] In wickwalk, click the window's close button and press N: it quits without saving. In a new run, click the window's close button twice: the second quits.
- [ ] In the lifecycle example, click the window's close button: `close requested: close again to save and quit` shows and it keeps running. Click the window's close button again: `closed again: saved, quitting` shows and it ends.
- [ ] In the lifecycle example, minimise it from its title bar, wait five seconds and restore it: `minimized` is logged while it is minimised, from an update, and `restored` once it is back.
- [ ] In the lifecycle example, switch to another application and back, then resize the window: `focus lost`, `focus gained` and `resized to <w> by <h>` show and are logged.
- [ ] In wickwalk, press F11: the game fills the screen, its art refitted; press it again: the window comes back at its size. Do the same with Alt+Enter.
- [ ] In wickwalk, switch to another application: the game pauses.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. Its log holds no error.

## Linux, on Wayland

On the owner's Linux box, natively, in a mutter nested in its X11 desktop session, in a clone such as `~/cog-release`. Each program runs as that mutter's client, in its window, and what an item switches to is another window in it, such as a second example's started beside the first. The log is the shell's, where each program is run.

1. The suite, natively, in both thread modes, with no test skipped for want of a GPU or focus. The tests that post keys, move the pointer or make devices through uinput would act on the machine's own input, so they run on GitHub Actions' disposable runners alone and skip here, as their lines say. The X11 section's steps 1 and 2 are the same, so where they ran on this commit, go on at step 3:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build test
   zig build test -Dsingle-thread
   ```

2. Every example and the release game as a folder, with `cogtool bundle linux`, and the release game's `.desktop` entry and icons installed for the user:

   ```sh
   zig build -Doptimize=ReleaseFast
   zig build examples -Doptimize=ReleaseFast
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-linux-x86_64-release.zip -d zips/linux
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle linux --out bundles/linux/$name --cog zips/linux --name $name \
       --files stage/$name zig-out/examples/$name/$name
   done
   mkdir -p ~/.local/share/applications ~/.local/share/icons
   cp bundles/linux/wickwalk/wickwalk.desktop ~/.local/share/applications/
   cp -R bundles/linux/wickwalk/icons/hicolor ~/.local/share/icons/
   ```

3. Start a mutter nested in the X11 session, on a session bus of its own and with no X server of its own, its window its screen, and see what it offers:

   ```sh
   MUTTER_DEBUG_DUMMY_MODE_SPECS=1920x1200 dbus-run-session -- mutter --nested --wayland --no-x11 --wayland-display=cog-nested &
   export WAYLAND_DISPLAY=cog-nested
   wayland-info | grep -E 'wp_fifo_manager_v1|zxdg_decoration_manager_v1|zwp_text_input_manager_v3|zwp_pointer_constraints_v1'
   ```

4. The suite once more, in both thread modes, the Wayland tests running on the nested mutter beside the X11 ones, none skipped for want of a GPU, focus or a compositor; the one that needs `fifo-v1` or decorations, which mutter before GNOME 48 lacks, skips saying so:

   ```sh
   zig build test
   zig build test -Dsingle-thread
   ```

5. Make every run Wayland's, and check it. cog takes Wayland where the compositor offers xdg-shell and `fifo-v1`; where it does not, as mutter before GNOME 48 does not, it would take X11, so unset `DISPLAY` too, and cog takes Wayland anyway, paced by frame callbacks, logging why once. `WAYLAND_DEBUG` prints the Wayland traffic:

   ```sh
   unset DISPLAY                                 # where wp_fifo_manager_v1 is not listed
   WAYLAND_DEBUG=client bundles/linux/slice/slice 2>wayland.log    # close its window
   grep -c xdg_toplevel wayland.log              # more than 0
   ```

6. Have at hand: the pads, plugged in by USB or paired over Bluetooth, each readable by the user as `/dev/input/event<n>`, as the desktop's udev rules open a pad's node to the user at the seat; IBus running in the session with a Japanese engine, Mozc from `ibus-mozc`, and a Korean one, Hangul from `ibus-hangul`, which IBus lists once restarted; and wired headphones on the box:

   ```sh
   for node in /dev/input/event*; do [ -r "$node" ] && echo "$node: $(cat /sys/class/input/${node##*/}/device/name)"; done
                                                   # the nodes open to the user, each pad's among them
   ibus restart && ibus engine mozc-jp
   ```

**Each example and the release game running**

- [ ] Check the release game's entry: `desktop-file-validate ~/.local/share/applications/wickwalk.desktop` prints nothing, and the desktop's application menu lists `wickwalk` with cog's icon, as the desktop makes it from the entry.
- [ ] Run `bundles/linux/minimal/minimal`: it logs `cog 0.2.0`, opens no window and ends at once, and `echo $?` then prints `0`.
- [ ] Run `bundles/linux/files/files`, and read its log: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Run it again: the run number is one more.
- [ ] Run `bundles/linux/slice/slice`: a window titled "cog: the thin slice" shows a sprite and a line of text, and a short tone is heard once as it starts. Close the window: it ends, and its log holds no error.
- [ ] Run `bundles/linux/sprites/sprites`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. Its log reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Run `bundles/linux/text/text`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Run `bundles/linux/meshes/meshes`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Run `bundles/linux/debug/debug`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, run `bundles/linux/sound/sound` and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. Its log holds no error.
- [ ] Run `bundles/linux/lifecycle/lifecycle` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. Its log has `device lost and made again: loss <n>` for each, and no error.
- [ ] Run `bundles/linux/ui/ui`: a window titled "cog: ui" shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. Its log holds no error.
- [ ] Run `bundles/linux/wickwalk/wickwalk`: a window titled "Wickwalk" shows its title menu over the dimmed yard, `Wickwalk` above Play, Settings and Quit. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] Run `zig build run-<name> -Dsingle-thread` for each example, wickwalk included: each shows and behaves as its item above says, but plays no sound, since native single-thread mode opens no audio output, and its log holds no error.

**Input**

- [ ] Open the input example on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with `setxkbmap fr` in a shell of the X11 session, whose keymap the nested mutter follows (and back with `setxkbmap us`, or the desktop's own layouts): the prompt reads Z Q S D, those keys, at the same places, move the marker, and the keys held are listed by their AZERTY labels.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off and the marker moves again.
- [ ] In the input example, with text input on, type `nihon` through IBus's Mozc engine in Hiragana mode, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and once committed its characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone. Cancel a second composition: nothing joins the line.
- [ ] Where `wayland-info` lists `zwp_text_input_manager_v3`, its input method is on and IBus is not running: in the input example, with text input on, type through it: what it commits joins the line, as through IBus.
- [ ] In the input example, move the mouse over the window: its position follows. Press each of its five buttons: each one's count rises once a press. Turn the wheel a notch at a time: the total moves by whole notches.
- [ ] In the input example, click: the cursor hides and holds still, the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`, and moving the mouse turns the pointer. Press Escape: the cursor shows again, and the line reads `cursor free: click to lock it`. Where `wayland-info` lists no `zwp_pointer_constraints_v1`, the click locks nothing and the line stays `cursor free: click to lock it`, with no error logged.
- [ ] In the input example, hold W, a mouse button and a pad's button, then click another window in the nested mutter: the line reads `focus lost: every key, button and finger held was released`, nothing is listed as held, and a cursor lock is let go. Switch back: `focus gained`.
- [ ] Connect an Xbox pad with the input example open: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad, where its driver has force feedback. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad, where its driver has force feedback. Open the close prompt: it reads `A: save  X: don't  B: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad, where its driver has force feedback. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad, where its driver has force feedback. Open the close prompt: it reads `Cross: save  Square: don't  Circle: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad, where its driver has force feedback. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad, where its driver has force feedback. Open the close prompt: it reads `B: save  Y: don't  A: play on`. Disconnect the pad mid-yard: the game pauses.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Ctrl+A selects all, Ctrl with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through IBus's Mozc engine in Hiragana mode: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with IBus's Hangul engine, after `ibus engine hangul`, click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, and Quit there quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones from the box: the sound moves to the box's speakers and goes on from where it was, with no click, and its log holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Vorbis loop streamed from data.pack, starts once it has loaded, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Run `bundles/linux/files/files`: its log reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**Closing, minimising and fullscreen**

- [ ] In wickwalk, click the window's close button: `Save before quitting?` and `Y: save  N: don't  Esc: play on` show and the game holds. Press Esc: it plays on. Click the window's close button and press Y: it saves and quits. Start it again: it begins at the level and the score its saved yard began with.
- [ ] In wickwalk, click the window's close button and press N: it quits without saving. In a new run, click the window's close button twice: the second quits.
- [ ] In the lifecycle example, click the window's close button: `close requested: close again to save and quit` shows and it keeps running. Click the window's close button again: `closed again: saved, quitting` shows and it ends.
- [ ] In the lifecycle example, minimise it from its title bar, wait five seconds and restore it with Alt+Escape over the nested mutter's window, which cycles its windows: `minimized` is logged while it is minimised, from an update, and `restored` once it is back.
- [ ] In the lifecycle example, click another window in the nested mutter and back, then resize the window: `focus lost`, `focus gained` and `resized to <w> by <h>` show and are logged.
- [ ] In wickwalk, press F11: the game fills the screen, its art refitted; press it again: the window comes back at its size. Do the same with Alt+Enter.
- [ ] In wickwalk, click another window in the nested mutter: the game pauses.
- [ ] Every window, wickwalk's included, has a title bar with its title and close, minimise and maximise buttons, drawn by the compositor through `xdg-decoration` or by libdecor's frame.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. Its log holds no error.

## The web: Chrome on Windows

On the owner's Windows box, in Git Bash. The log is the browser's console, in its developer tools. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   powershell -NoProfile -Command "Expand-Archive -Force zips/cog-0.2.0-web-wasm32-release.zip zips/web"
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   py -3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. Open `http://localhost:8080/` in Chrome, and each example from it.

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `http://localhost:8080/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `http://localhost:8080/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `http://localhost:8080/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first click on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `http://localhost:8080/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `http://localhost:8080/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `http://localhost:8080/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `http://localhost:8080/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `http://localhost:8080/sound/`, click the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `http://localhost:8080/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `http://localhost:8080/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.

**Input**

- [ ] Click the input example's page, then on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with Win+Space: the prompt reads Z Q S D, those keys, at the same places, move the marker, and the keys held are listed by their AZERTY labels, as the browser gives the layout.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held, and the page does not scroll or move focus. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off.
- [ ] In the input example, with text input on, type `nihon` through Microsoft IME in Hiragana mode, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and the committed characters join it at once, at the composition's end, each drawn as the default font's missing-glyph box.
- [ ] In the input example, move the mouse over the canvas: its position follows. Press each of the five buttons: each one's count rises once a press, and the back and forward buttons leave the page where it is. Turn the wheel a notch at a time: the total moves by whole notches.
- [ ] In the input example, press a mouse button and drag out of the browser's window: the position keeps following the pointer outside it until the button is let go.
- [ ] In the input example, click: the browser locks the pointer at that click, the cursor hides and the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`; moving the mouse turns the pointer. Press Escape: the browser lets it go, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W and a mouse button, then switch to another tab and back: the line reads `focus lost: every key, button and finger held was released`, then `focus gained`.
- [ ] In wickwalk, press Alt+Enter, then click: the canvas goes fullscreen at that click; press Alt+Enter and click again: it leaves. Go fullscreen again and press Escape: the browser leaves fullscreen; press Alt+Enter and click: it goes fullscreen again, since the game read the browser's leaving.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each, and the page does not scroll. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Ctrl+A selects all, Ctrl with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through Microsoft IME in Hiragana mode: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with Microsoft IME for Korean, added as in [Windows](#windows), click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, which has no Quit, since a page never quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Open the sound example and, before any click, listen: nothing plays. Click the page: the script's sound starts at that click.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the machine's speakers and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first click or key, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `http://localhost:8080/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**A hidden tab**

- [ ] In the sound example, switch to another tab for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another tab and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another tab and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

## The web: Edge on Windows

On the owner's Windows box, in Git Bash. The log is the browser's console, in its developer tools. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   powershell -NoProfile -Command "Expand-Archive -Force zips/cog-0.2.0-web-wasm32-release.zip zips/web"
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   py -3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. Open `http://localhost:8080/` in Edge, and each example from it.

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `http://localhost:8080/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `http://localhost:8080/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `http://localhost:8080/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first click on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `http://localhost:8080/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `http://localhost:8080/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `http://localhost:8080/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `http://localhost:8080/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `http://localhost:8080/sound/`, click the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `http://localhost:8080/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `http://localhost:8080/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.

**Input**

- [ ] Click the input example's page, then on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with Win+Space: the prompt reads Z Q S D, those keys, at the same places, move the marker, and the keys held are listed by their AZERTY labels, as the browser gives the layout.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held, and the page does not scroll or move focus. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off.
- [ ] In the input example, with text input on, type `nihon` through Microsoft IME in Hiragana mode, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and the committed characters join it at once, at the composition's end, each drawn as the default font's missing-glyph box.
- [ ] In the input example, move the mouse over the canvas: its position follows. Press each of the five buttons: each one's count rises once a press, and the back and forward buttons leave the page where it is. Turn the wheel a notch at a time: the total moves by whole notches.
- [ ] In the input example, press a mouse button and drag out of the browser's window: the position keeps following the pointer outside it until the button is let go.
- [ ] In the input example, click: the browser locks the pointer at that click, the cursor hides and the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`; moving the mouse turns the pointer. Press Escape: the browser lets it go, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W and a mouse button, then switch to another tab and back: the line reads `focus lost: every key, button and finger held was released`, then `focus gained`.
- [ ] In wickwalk, press Alt+Enter, then click: the canvas goes fullscreen at that click; press Alt+Enter and click again: it leaves. Go fullscreen again and press Escape: the browser leaves fullscreen; press Alt+Enter and click: it goes fullscreen again, since the game read the browser's leaving.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each, and the page does not scroll. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Ctrl+A selects all, Ctrl with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through Microsoft IME in Hiragana mode: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with Microsoft IME for Korean, added as in [Windows](#windows), click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, which has no Quit, since a page never quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Open the sound example and, before any click, listen: nothing plays. Click the page: the script's sound starts at that click.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the machine's speakers and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first click or key, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `http://localhost:8080/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**A hidden tab**

- [ ] In the sound example, switch to another tab for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another tab and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another tab and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

## The web: Firefox on Windows

On the owner's Windows box, in Git Bash. The log is the browser's console, in its developer tools. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   powershell -NoProfile -Command "Expand-Archive -Force zips/cog-0.2.0-web-wasm32-release.zip zips/web"
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   py -3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. Open `http://localhost:8080/` in Firefox, and each example from it.

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `http://localhost:8080/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `http://localhost:8080/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `http://localhost:8080/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first click on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `http://localhost:8080/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `http://localhost:8080/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `http://localhost:8080/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `http://localhost:8080/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `http://localhost:8080/sound/`, click the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `http://localhost:8080/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `http://localhost:8080/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] With WebGPU turned off, `dom.webgpu.enabled` set to false in `about:config`, open wickwalk: the page shows its message, saying the browser lacks WebGPU, in the canvas's place, and the console says why. Turn WebGPU back on.

**Input**

- [ ] Click the input example's page, then on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with Win+Space: the prompt still reads W A S D, US labels, since Firefox gives no layout, and the keys at those places, Z Q S D on AZERTY, move the marker.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held, and the page does not scroll or move focus. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off.
- [ ] In the input example, with text input on, type `nihon` through Microsoft IME in Hiragana mode, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and the committed characters join it at once, at the composition's end, each drawn as the default font's missing-glyph box.
- [ ] In the input example, move the mouse over the canvas: its position follows. Press each of the five buttons: each one's count rises once a press, and the back and forward buttons leave the page where it is. Turn the wheel a notch at a time: the total moves by whole notches.
- [ ] In the input example, press a mouse button and drag out of the browser's window: the position keeps following the pointer outside it until the button is let go.
- [ ] In the input example, click: the browser locks the pointer at that click, the cursor hides and the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`; moving the mouse turns the pointer. Press Escape: the browser lets it go, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W and a mouse button, then switch to another tab and back: the line reads `focus lost: every key, button and finger held was released`, then `focus gained`.
- [ ] In wickwalk, press Alt+Enter, then click: the canvas goes fullscreen at that click; press Alt+Enter and click again: it leaves. Go fullscreen again and press Escape: the browser leaves fullscreen; press Alt+Enter and click: it goes fullscreen again, since the game read the browser's leaving.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each, and the page does not scroll. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Ctrl+A selects all, Ctrl with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through Microsoft IME in Hiragana mode: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with Microsoft IME for Korean, added as in [Windows](#windows), click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, which has no Quit, since a page never quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Open the sound example and, before any click, listen: nothing plays. Click the page: the script's sound starts at that click.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the machine's speakers and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first click or key, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `http://localhost:8080/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**A hidden tab**

- [ ] In the sound example, switch to another tab for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another tab and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another tab and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

## The web: Chrome on macOS

On the owner's Mac. The log is the browser's console, in its developer tools. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-web-wasm32-release.zip -d zips/web
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   python3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. Open `http://localhost:8080/` in Chrome, and each example from it.

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `http://localhost:8080/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `http://localhost:8080/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `http://localhost:8080/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first click on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `http://localhost:8080/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `http://localhost:8080/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `http://localhost:8080/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `http://localhost:8080/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `http://localhost:8080/sound/`, click the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `http://localhost:8080/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `http://localhost:8080/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.

**Input**

- [ ] Click the input example's page, then on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with the input menu in the menu bar: the prompt reads Z Q S D, those keys, at the same places, move the marker, and the keys held are listed by their AZERTY labels, as the browser gives the layout.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held, and the page does not scroll or move focus. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off.
- [ ] In the input example, with text input on, type `nihon` through the Japanese (Romaji) input source, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and the committed characters join it at once, at the composition's end, each drawn as the default font's missing-glyph box.
- [ ] In the input example, move the mouse over the canvas: its position follows. Press each of the five buttons: each one's count rises once a press, and the back and forward buttons leave the page where it is. Turn the wheel a notch at a time: the total moves by whole notches, and a trackpad's two-finger scroll gives fractions of one.
- [ ] In the input example, press a mouse button and drag out of the browser's window: the position keeps following the pointer outside it until the button is let go.
- [ ] In the input example, click: the browser locks the pointer at that click, the cursor hides and the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`; moving the mouse turns the pointer. Press Escape: the browser lets it go, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W and a mouse button, then switch to another tab and back: the line reads `focus lost: every key, button and finger held was released`, then `focus gained`.
- [ ] In wickwalk, press Alt+Enter, then click: the canvas goes fullscreen at that click; press Alt+Enter and click again: it leaves. Go fullscreen again and press Escape: the browser leaves fullscreen; press Alt+Enter and click: it goes fullscreen again, since the game read the browser's leaving.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each, and the page does not scroll. On a trackpad, two-finger scrolling moves them at once, along both axes. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Cmd+A selects all, Option with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through the Japanese (Romaji) input source: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with the Korean 2-Set input source, added as in [macOS](#macos), click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, which has no Quit, since a page never quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Open the sound example and, before any click, listen: nothing plays. Click the page: the script's sound starts at that click.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the machine's speakers and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first click or key, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `http://localhost:8080/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**A hidden tab**

- [ ] In the sound example, switch to another tab for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another tab and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another tab and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

## The web: Firefox on macOS

On the owner's Mac. The log is the browser's console, in its developer tools. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-web-wasm32-release.zip -d zips/web
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   python3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. Open `http://localhost:8080/` in Firefox, and each example from it.

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `http://localhost:8080/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `http://localhost:8080/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `http://localhost:8080/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first click on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `http://localhost:8080/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `http://localhost:8080/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `http://localhost:8080/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `http://localhost:8080/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `http://localhost:8080/sound/`, click the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `http://localhost:8080/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `http://localhost:8080/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] With WebGPU turned off, `dom.webgpu.enabled` set to false in `about:config`, open wickwalk: the page shows its message, saying the browser lacks WebGPU, in the canvas's place, and the console says why. Turn WebGPU back on.

**Input**

- [ ] Click the input example's page, then on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with the input menu in the menu bar: the prompt still reads W A S D, US labels, since Firefox gives no layout, and the keys at those places, Z Q S D on AZERTY, move the marker.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held, and the page does not scroll or move focus. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off.
- [ ] In the input example, with text input on, type `nihon` through the Japanese (Romaji) input source, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and the committed characters join it at once, at the composition's end, each drawn as the default font's missing-glyph box.
- [ ] In the input example, move the mouse over the canvas: its position follows. Press each of the five buttons: each one's count rises once a press, and the back and forward buttons leave the page where it is. Turn the wheel a notch at a time: the total moves by whole notches, and a trackpad's two-finger scroll gives fractions of one.
- [ ] In the input example, press a mouse button and drag out of the browser's window: the position keeps following the pointer outside it until the button is let go.
- [ ] In the input example, click: the browser locks the pointer at that click, the cursor hides and the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`; moving the mouse turns the pointer. Press Escape: the browser lets it go, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W and a mouse button, then switch to another tab and back: the line reads `focus lost: every key, button and finger held was released`, then `focus gained`.
- [ ] In wickwalk, press Alt+Enter, then click: the canvas goes fullscreen at that click; press Alt+Enter and click again: it leaves. Go fullscreen again and press Escape: the browser leaves fullscreen; press Alt+Enter and click: it goes fullscreen again, since the game read the browser's leaving.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each, and the page does not scroll. On a trackpad, two-finger scrolling moves them at once, along both axes. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Cmd+A selects all, Option with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through the Japanese (Romaji) input source: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with the Korean 2-Set input source, added as in [macOS](#macos), click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, which has no Quit, since a page never quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Open the sound example and, before any click, listen: nothing plays. Click the page: the script's sound starts at that click.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the machine's speakers and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first click or key, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `http://localhost:8080/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**A hidden tab**

- [ ] In the sound example, switch to another tab for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another tab and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another tab and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

## The web: Safari on macOS

On the owner's Mac. The log is the browser's console, in its developer tools. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-web-wasm32-release.zip -d zips/web
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   python3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. Open `http://localhost:8080/` in Safari, and each example from it.

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `http://localhost:8080/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `http://localhost:8080/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `http://localhost:8080/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first click on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `http://localhost:8080/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `http://localhost:8080/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `http://localhost:8080/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `http://localhost:8080/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `http://localhost:8080/sound/`, click the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `http://localhost:8080/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `http://localhost:8080/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Click Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] With WebGPU turned off, Develop > Feature Flags > WebGPU unticked, open wickwalk: the page shows its message, saying the browser lacks WebGPU, in the canvas's place, and the console says why. Turn WebGPU back on.

**Input**

- [ ] Click the input example's page, then on a US layout: the prompt names W A S D, holding those keys moves the marker, and each key held is listed by its label. Tap a key as fast as you can: both its press and its release count. Switch to French (AZERTY) with the input menu in the menu bar: the prompt still reads W A S D, US labels, since Safari gives no layout, and the keys at those places, Z Q S D on AZERTY, move the marker.
- [ ] In the input example, press Enter and type a line: it appears after `> `, Backspace deletes and repeats while held, and the page does not scroll or move focus. On AZERTY, press the dead key ^, right of P, then E: `ê` appears, one character. Press Enter: text input turns off.
- [ ] In the input example, with text input on, type `nihon` through the Japanese (Romaji) input source, press Space to convert, and commit the conversion: nothing joins the line while the candidates show, and the committed characters join it at once, at the composition's end, each drawn as the default font's missing-glyph box.
- [ ] In the input example, move the mouse over the canvas: its position follows. Press each of the five buttons: each one's count rises once a press, and the back and forward buttons leave the page where it is. Turn the wheel a notch at a time: the total moves by whole notches, and a trackpad's two-finger scroll gives fractions of one.
- [ ] In the input example, press a mouse button and drag out of the browser's window: the position keeps following the pointer outside it until the button is let go.
- [ ] In the input example, click: the browser locks the pointer at that click, the cursor hides and the line reads `cursor locked: move the mouse to turn the pointer, Escape unlocks it`; moving the mouse turns the pointer. Press Escape: the browser lets it go, and the line reads `cursor free: click to lock it`.
- [ ] In the input example, hold W and a mouse button, then switch to another tab and back: the line reads `focus lost: every key, button and finger held was released`, then `focus gained`.
- [ ] In wickwalk, press Alt+Enter, then click: the canvas goes fullscreen at that click; press Alt+Enter and click again: it leaves. Go fullscreen again and press Escape: the browser leaves fullscreen; press Alt+Enter and click: it goes fullscreen again, since the game read the browser's leaving.
- [ ] In wickwalk, walk with W A S D, then with the arrows: the lamplighter walks with both, and the prompt goes. In headphones, left-click near a lantern: a spark flies to the cursor crackling, the crackle moving from side to side with it, and the first dark lantern it reaches lights with a chime as the score rises by 10.
- [ ] In wickwalk, press Esc, then Esc again; then P, then P again: each first press holds the yard still under the pause menu, `Paused` above Resume, Restart and Quit to title, and the second plays on.
- [ ] In wickwalk, press H: every hitbox is drawn; press H again: they go.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, click Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the pointer is over it, and more while pressed. Click a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a click on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with the mouse: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, turn the wheel over the tiles a notch at a time: they glide a step each, and the page does not scroll. On a trackpad, two-finger scrolling moves them at once, along both axes. Drag the tiles themselves with the mouse: they follow, and coast on after the release, stopping at the ends; a click while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Click a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then click its track: the thumb follows, and the percentage beside it. Click Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Click `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Click `Turn it` on the panel in 3D: the panel turns the other way, and still takes clicks where it is drawn.
- [ ] In the ui example, click the name field: a caret blinks there, solid while typing. Type `Ada 42`: the placeholder goes, and the letters and the space join it but not the digits; type on: it stops at 20 characters. Press Enter: editing ends, and the last line reads `Hello, ` and the name.
- [ ] In the ui example, click the password field and type: each character shows as a dot, •. Click it twice: all of it is selected.
- [ ] In the ui example, click the notes field and type several lines, Enter breaking each: the field grows to its largest, then scrolls, keeping the caret in sight. Drag across the text: it selects, under a translucent blue; two clicks select a word, three a line, and Shift+click extends. Cmd+A selects all, Option with the arrows moves by word, Up and Down keep their column, and Escape ends editing, the text kept as typed.
- [ ] In the ui example, press Tab: Add shows the focused look, amber. Tab and Shift+Tab move it through every control in turn, and the arrows to the nearest that way; Enter presses what has it. Move the mouse: the look hides, and the next key only shows it again. Focus the volume slider: Left and Right move it. Focus a row and press Enter: the dialog opens with Throw away focused, Tab stays inside it, and Escape closes it, focus back on the row.
- [ ] With each pad, in the ui example: the D-pad and the left stick show the focused look and move it, south presses, and on a row south opens the dialog, which east closes.
- [ ] In the ui example, click the notes field and type `nihon` through the Japanese (Romaji) input source: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, since the font draws Latin-1 alone, over a translucent amber block, with the caret in it. The candidates stand beside the field's line, and the system draws no second composition of its own. Press Space to convert, and commit with Enter: the characters join the text, and that Enter breaks no line. Start another composition and cancel it: nothing joins.
- [ ] In the ui example, with the Korean 2-Set input source, added as in [macOS](#macos), click the name field and type `gks`, 한, then click the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, move the mouse over each button: it lightens, and more while pressed. Click Settings: `Settings` shows sliders for Music and Sound, the keys' controls, `WASD or arrows: walk`, `Click: throw spark`, `Esc or P: pause`, `H: hitboxes` and `F11 or Alt+Enter: fullscreen`, and Back. Drag the Music slider's thumb and press its track: the music's volume follows; Sound sets the effects'. Click Back, then Play, and press Esc: in the pause menu, Restart lays the yard out again with the score it began with, Quit to title saves and shows the title, which has no Quit, since a page never quits.
- [ ] In wickwalk, use the menus by the keys alone: at the title the first arrow shows the focused look, amber, on Play, and the arrows then move it between the buttons, Enter pressing one. In the settings Up and Down move between the sliders and Back, Left and Right move the focused slider, and Esc or P go back to the title; in the pause menu, Esc or P resume.
- [ ] With each pad, use wickwalk's menus: the D-pad and the left stick show the focused look and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east: `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad, `Cross`, `Options` and `Circle` on a PlayStation pad, and `B`, `+` and `A` on a Switch Pro Controller.

**Sound**

- [ ] Open the sound example and, before any click, listen: nothing plays. Click the page: the script's sound starts at that click.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the machine's speakers and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first click or key, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In Safari, reload wickwalk and wait ten seconds before the first click: its music, an Ogg Opus file decoded by the browser's `AudioDecoder`, as every streamed one is on the web, is heard from its start at that click. Leave it on the title for a minute: it goes round twice, every 27 seconds, with no gap or click, and the console holds no error.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `http://localhost:8080/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**A hidden tab**

- [ ] In the sound example, switch to another tab for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another tab and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another tab and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Device loss**

- [ ] In wickwalk, mid-yard, press F9: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

## The web on Linux, without WebGPU

On the owner's Linux box, in its X11 desktop session, where neither browser gives cog WebGPU: Firefox on Linux does not turn it on, and Chrome on Linux turns it on only for the GPUs it enables itself, as Targets says, which the box's is not. These items check the page's message, in both ways a browser can lack WebGPU; the web's other items run in the browsers that have it. The log is the browser's console, in its developer tools. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-web-wasm32-release.zip -d zips/web
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   python3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. See what each browser gives: in Firefox's console, `navigator.gpu` is `undefined`; in Chrome's, `await navigator.gpu.requestAdapter()` is `null`, and `chrome://gpu` lists no adapter of the box's GPU under Dawn Info but those it blocklists or offers in compatibility mode alone.

**The message without WebGPU**

- [ ] In Firefox, open `http://localhost:8080/wickwalk/`: the page shows its message, saying the browser lacks WebGPU, in the canvas's place, and the console says why: the browser has no WebGPU.
- [ ] In Chrome, open `http://localhost:8080/wickwalk/`: the page shows its message, saying the browser lacks WebGPU, in the canvas's place, and the console says why: the browser offers no WebGPU adapter.

## The web: Chrome on Android

On a desktop host with `adb`, the Android phone attached by USB with USB debugging on. The log is the browser's console, in its developer tools, which `chrome://inspect` on the desktop's Chrome opens for the phone's tab. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-web-wasm32-release.zip -d zips/web
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Serve it on localhost, a secure context, with no COOP or COEP headers:

   ```sh
   python3 -m http.server 8080 --bind 127.0.0.1 --directory bundles/web
   ```

3. Make the phone's localhost the desktop's, then open `http://localhost:8080/` in Chrome on the phone, and each example from it:

   ```sh
   adb reverse tcp:8080 tcp:8080
   ```

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `http://localhost:8080/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `http://localhost:8080/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `http://localhost:8080/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first tap on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `http://localhost:8080/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `http://localhost:8080/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `http://localhost:8080/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `http://localhost:8080/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `http://localhost:8080/sound/`, tap the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `http://localhost:8080/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `http://localhost:8080/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Tap Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] Touch the page in wickwalk: the stick shows in its lower left and the button in its lower right, and the bottom wall reads `Left stick: walk  Right button: throw spark`.

**Input**

- [ ] In the input example, put one, two and then five fingers down and move them: each is listed with its id and position while down, and the page neither scrolls nor zooms.
- [ ] In the input example, tap the text lines under `Text`: the on-screen keyboard comes up and the prompt reads `text input on: type, Backspace deletes, Enter or a tap here stops`. The page does not zoom in on it. Type a word on it: its letters join the line after `> ` as they are typed, and the keyboard's delete key takes the last one off. Tap the lines again: the keyboard goes, and the prompt reads `text input off: Enter or a tap here turns it on`.
- [ ] In the input example, with the on-screen keyboard up, tap one of its suggestions: the word joins the line once. Switch the keyboard to Japanese (Romaji) and type `nihon`, then pick a conversion: nothing joins the line while it composes, and the committed characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone.
- [ ] In wickwalk, hold the stick with one thumb and tap the button with the other: the lamplighter walks the way the stick points and throws a spark the way it last walked, both at once.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, tap Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the finger is on it, and nothing stays lit once the finger lifts. Tap a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a tap on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with a finger: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, drag the tiles with a finger: they follow, and coast on after the release, stopping at the ends; a tap while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Tap a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then tap its track: the thumb follows, and the percentage beside it. Tap Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Tap `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Tap `Turn it` on the panel in 3D: the panel turns the other way, and still takes taps where it is drawn.
- [ ] In the ui example, tap the notes field: the on-screen keyboard comes up, the page does not zoom in on it, and the field stays in sight above it: where the keyboard would cover it, the screen slides up just far enough. Type several lines: the field grows to its largest, then scrolls, keeping the caret in sight, and the screen keeps it clear of the keyboard as it grows. Tap a tile: editing ends, the keyboard goes, and the screen slides back.
- [ ] In the ui example, tap the name field and type `Ada 42` on the on-screen keyboard: the placeholder goes, and the letters and the space join it but not the digits. Tap the password field and type: each character shows as a dot, •.
- [ ] In the ui example, switch the keyboard to Japanese (Romaji) and type `nihon` in the notes field: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, over a translucent amber block, with the conversions offered in the keyboard and no second composition drawn by the system. Pick one: the characters join the text.
- [ ] In the ui example, switch the keyboard to Korean and type 한 in the name field, then tap the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, tap Settings: `Settings` shows sliders for Music and Sound, the touch controls, `Left stick: walk` and `Right button: throw spark`, and Back. Drag the Music slider's thumb and tap its track: the music's volume follows; Sound sets the effects'. Tap Back, then Play: the menu goes, and a tap in the yard throws no spark at it. Switch to another app and back: in the pause menu, Restart lays the yard out again with the score it began with, and Quit to title saves and shows the title, which has no Quit.
- [ ] With a pad, use wickwalk's menus: the D-pad and the left stick show the focused look, amber, and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east, such as `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad.

**Sound**

- [ ] Open the sound example and, before any tap, listen: nothing plays. Tap the page: the script's sound starts at that tap.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the phone's speaker and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first tap, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `http://localhost:8080/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**Going to the background and back**

- [ ] In the sound example, switch to another app for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another app and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another app and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Rotation and the safe area**

- [ ] Rotate the phone with wickwalk open: the canvas fills the page in each orientation, the art refits, and the stick and the button stay in the lower corners.
- [ ] Rotate the phone with the lifecycle example open: `resized to <w> by <h>` is logged for each turn, and the `devices lost` count goes on, so the page did not reload.

**Device loss**

- [ ] In wickwalk, mid-yard, put three fingers down at once: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

**Frame pacing**

- [ ] Watch the sprites example for 30 seconds: the critters and the runner move evenly at the display's rate, with no hitch or stutter.
- [ ] Play wickwalk for a minute: the lamplighter and the wisps move evenly, with no hitch or stutter, also while a level loads.

## The web: Safari on iOS

On a desktop host, with an HTTPS host to copy the bundles to. The log is the browser's console, in its developer tools, which the Mac's Safari opens for the iPhone's tab under Develop > <iPhone>, with Web Inspector on in the iPhone's Settings > Apps > Safari > Advanced. The browser's own console line for a 404, which it may log for each file a read finds missing, is the read-only disk's not found, no error of the example's.

1. Every example and the release game as a web folder, with `cogtool bundle web`, and a page linking them:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-web-wasm32-release.zip -d zips/web
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name.wasm stage/$name/cog.js
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle web --out bundles/web/$name --cog zips/web --name $name \
       --files stage/$name zig-out/examples/$name/$name.wasm
   done
   { echo '<!doctype html><title>cog 0.2.0</title><ul>'
     for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
       echo "<li><a href=\"$name/\">$name</a></li>"
     done
     echo '</ul>'; } > bundles/web/index.html
   ```

2. Copy the folder to an HTTPS host that sends no COOP or COEP headers, since WebGPU needs a secure context, such as a GitHub Pages site of the owner's own, which serves its repository's default branch:

   ```sh
   git clone https://github.com/<owner>/<pages repository>.git pages
   mkdir -p pages/cog-0.2.0 && cp -R bundles/web/. pages/cog-0.2.0/
   git -C pages add -A && git -C pages commit -m "cog 0.2.0 checklist" && git -C pages push
   ```

3. On the iPhone, open `https://<owner>.github.io/<pages repository>/cog-0.2.0/` in Safari, and each example from it.

4. The decoders', audio's and gfx's test programs, as pages that need no runner, copied to the same host. Building them runs them in Playwright's Chromium first, as `zig build test` does for the web:

   ```sh
   zig build test-decoder test-audio test-gfx -Dtarget=wasm32-wasi
   for page in $(find .zig-cache/o -name harness.html); do
     for program in decoder:a_lossless_webp_reads audio:a_streamed_ogg_opus_loops gfx:draws_astc; do
       if /usr/bin/grep -qa ${program#*:} $(dirname $page)/game.wasm; then
         mkdir -p pages/cog-0.2.0/tests/${program%%:*} && cp $(dirname $page)/* pages/cog-0.2.0/tests/${program%%:*}/
       fi
     done
   done
   git -C pages add -A && git -C pages commit -m "cog 0.2.0 test pages" && git -C pages push
   ```

**Each example and the release game running**

- [ ] Open each example and the release game from the index: each tab shows cog's favicon and is titled by the window title its game sets, such as "cog: the thin slice" for slice and "Wickwalk" for wickwalk, or by its name for minimal and files, which open no window; the console logs `cog 0.2.0` and no error.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/minimal/`: the console logs `cog 0.2.0` and no error, and the page shows no failure message.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/files/`, and read the console: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Reload the page: the run number is one more, kept in the browser's IndexedDB.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/slice/`: the tab is titled "cog: the thin slice", a sprite and a line of text show, and a short tone is heard once at the first tap on the page, since the browser holds sound back until then. The console holds no error.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/sprites/`: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The console reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Resize the browser's window with the sprites example open, smaller and larger: the art is redrawn at the largest whole-number zoom that fits, its pixels square at every size.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/text/`: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/meshes/`: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/debug/`: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, open `https://<owner>.github.io/<pages repository>/cog-0.2.0/sound/`, tap the page once to let sound start, and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The console holds no error.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/lifecycle/` and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The console has `device lost and made again: loss <n>` for each, and no error.
- [ ] Open `http://localhost:8080/ui/`: the tab is titled "cog: ui", and the page shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The console holds no error.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/wickwalk/`: the tab is titled "Wickwalk", and the page shows its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since a page never quits. Tap Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. Until the lamplighter first walks, a prompt in the middle names the walking keys as the layout labels them, and the bottom wall reads `WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen`.
- [ ] Touch the page in wickwalk: the stick shows in its lower left and the button in its lower right, and the bottom wall reads `Left stick: walk  Right button: throw spark`.

**Input**

- [ ] In the input example, put one, two and then five fingers down and move them: each is listed with its id and position while down, and the page neither scrolls nor zooms.
- [ ] In the input example, tap the text lines under `Text`: the on-screen keyboard comes up and the prompt reads `text input on: type, Backspace deletes, Enter or a tap here stops`. The page does not zoom in on it. Type a word on it: its letters join the line after `> ` as they are typed, and the keyboard's delete key takes the last one off. Tap the lines again: the keyboard goes, and the prompt reads `text input off: Enter or a tap here turns it on`.
- [ ] In the input example, with the on-screen keyboard up, tap one of its suggestions: the word joins the line once. Switch the keyboard to Japanese (Romaji) and type `nihon`, then pick a conversion: nothing joins the line while it composes, and the committed characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone.
- [ ] In wickwalk, hold the stick with one thumb and tap the button with the other: the lamplighter walks the way the stick points and throws a spark the way it last walked, both at once.
- [ ] Connect an Xbox pad with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open, pressing one of its buttons once, since a browser shows a pad only once it has been used: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad where the browser gives it a `vibrationActuator`, which `navigator.getGamepads()` in the console shows; elsewhere nothing rumbles and no error is logged. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, tap Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the finger is on it, and nothing stays lit once the finger lifts. Tap a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a tap on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with a finger: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, drag the tiles with a finger: they follow, and coast on after the release, stopping at the ends; a tap while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Tap a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then tap its track: the thumb follows, and the percentage beside it. Tap Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Tap `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Tap `Turn it` on the panel in 3D: the panel turns the other way, and still takes taps where it is drawn.
- [ ] In the ui example, tap the notes field: the on-screen keyboard comes up, the page does not zoom in on it, and the field stays in sight above it: where the keyboard would cover it, the screen slides up just far enough. Type several lines: the field grows to its largest, then scrolls, keeping the caret in sight, and the screen keeps it clear of the keyboard as it grows. Tap a tile: editing ends, the keyboard goes, and the screen slides back.
- [ ] In the ui example, tap the name field and type `Ada 42` on the on-screen keyboard: the placeholder goes, and the letters and the space join it but not the digits. Tap the password field and type: each character shows as a dot, •.
- [ ] In the ui example, switch the keyboard to Japanese (Romaji) and type `nihon` in the notes field: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, over a translucent amber block, with the conversions offered in the keyboard and no second composition drawn by the system. Pick one: the characters join the text.
- [ ] In the ui example, switch the keyboard to Korean and type 한 in the name field, then tap the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In wickwalk's title menu, tap Settings: `Settings` shows sliders for Music and Sound, the touch controls, `Left stick: walk` and `Right button: throw spark`, and Back. Drag the Music slider's thumb and tap its track: the music's volume follows; Sound sets the effects'. Tap Back, then Play: the menu goes, and a tap in the yard throws no spark at it. Switch to another app and back: in the pause menu, Restart lays the yard out again with the score it began with, and Quit to title saves and shows the title, which has no Quit.
- [ ] With a pad, use wickwalk's menus: the D-pad and the left stick show the focused look, amber, and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east, such as `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad.

**Sound**

- [ ] Open the sound example and, before any tap, listen: nothing plays. Tap the page: the script's sound starts at that tap.
- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones, or take AirPods out: the sound moves to the phone's speaker and goes on from where it was, with no click, and the console holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Opus loop streamed from data.pack, starts once it has loaded and the page has had its first tap, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In Safari, reload wickwalk and wait ten seconds before the first tap: its music, an Ogg Opus file decoded by the browser's `AudioDecoder`, as every streamed one is on the web, is heard from its start at that tap. Leave it on the title for a minute: it goes round twice, every 27 seconds, with no gap or click, and the console holds no error.
- [ ] In wickwalk, walk into a wisp: it thuds, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Images and sounds, decoded by Safari**

Each opens a test program's page, whose tests run by themselves; the console's last line counts them. The page needs WebAssembly's JSPI, which games do not: a Safari without it throws at `WebAssembly.Suspending`, and tells nothing of the decoders. What fails is a ticket of its own.

- [ ] WebP: open `https://<owner>.github.io/<pages repository>/cog-0.2.0/tests/decoder/harness.html?args=["webp"]`: the lossless and the lossy one read as their pixels, the console ending with `test: 2 passed, 0 failed, 0 skipped`.
- [ ] Ogg Opus, decoded whole and streamed: open `https://<owner>.github.io/<pages repository>/cog-0.2.0/tests/decoder/harness.html?args=["ogg_opus"]`: the console ends with `test: 9 passed, 0 failed, 0 skipped`.
- [ ] Ogg Vorbis, streamed: open `https://<owner>.github.io/<pages repository>/cog-0.2.0/tests/audio/harness.html?args=["with_no_gap"]`: the console ends with `test: 5 passed, 0 failed, 0 skipped`, the loops of Vorbis, Opus, MP3 and WAV streamed and of Opus decoded.
- [ ] Ogg Vorbis, decoded whole: open `https://<owner>.github.io/<pages repository>/cog-0.2.0/tests/decoder/harness.html?args=["an_ogg_vorbis_reads_whole"]`: it may fail as it does in the Mac's Safari, which drops the first 128 frames, so that `CHECK_EQ_FLOAT(0, worst)` alone fails. A failed `CHECK_EQ_INT(COG_DECODER_DONE, ...)` would be new: the file refused.
- [ ] A splat map read exactly where its fourth weight is 0: open `https://<owner>.github.io/<pages repository>/cog-0.2.0/tests/decoder/harness.html?args=["exact_png"]`, on the iPhone, then in the Mac's Safari, and tick it once both pass: the console ends with `test: 4 passed, 0 failed, 0 skipped`.
- [ ] An ASTC image: open `https://<owner>.github.io/<pages repository>/cog-0.2.0/tests/gfx/harness.html?args=["astc"]`: the console ends with `test: 4 passed, 0 failed, 0 skipped`, none skipped for a GPU without the format.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Open `https://<owner>.github.io/<pages repository>/cog-0.2.0/files/`: the console reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**Going to the background and back**

- [ ] In the sound example, switch to another app for ten seconds, then back: nothing plays while it is hidden, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, switch to another app and back: the console has `suspended: saved`, then `resumed`.
- [ ] In wickwalk, switch to another app and back: the pause menu shows. Then reload the page: it begins at the level and the score the saved yard began with.

**Rotation and the safe area**

- [ ] Rotate the phone with wickwalk open: the canvas fills the page in each orientation, the art refits, and the stick and the button stay in the lower corners.
- [ ] Rotate the phone with the lifecycle example open: `resized to <w> by <h>` is logged for each turn, and the `devices lost` count goes on, so the page did not reload.

**Device loss**

- [ ] In wickwalk, mid-yard, put three fingers down at once: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The console holds no error.

**Frame pacing**

- [ ] Watch the sprites example for 30 seconds: the critters and the runner move evenly at the display's rate, with no hitch or stutter.
- [ ] Play wickwalk for a minute: the lamplighter and the wisps move evenly, with no hitch or stutter, also while a level loads.

## The iPhone

It runs outside v0.1.0's release gate, under [#1672](https://github.com/dvoyni/cog/issues/1672), once the owner tests on an iPhone ([#1652](https://github.com/dvoyni/cog/issues/1652)); until then a release goes out without it. Safari on the iPhone stays in the gate, in [The web: Safari on iOS](#the-web-safari-on-ios).

On the owner's Mac, with the iPhone attached, Developer Mode on, and a free Apple ID's provisioning profile minted once by Xcode for one bundle id, `<id>`. Every app reuses that id and profile, so each installs over the last. The log is the terminal's where `xcrun devicectl` launches the app.

1. The suite as test apps: each module's test program, bundled with the profile, installed and run on the iPhone, each passing with no test skipped for want of a GPU. `zig build test -Dtarget=aarch64-ios` builds each program, `test-<module>`, and then fails, since the Mac cannot run them; the loop bundles each:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build -Doptimize=ReleaseFast
   gh run download <run id> --repo dvoyni/cog --name zips-macos --dir zips
   unzip -q zips/cog-0.2.0-ios-aarch64-release.zip -d zips/ios
   zig build test -Dtarget=aarch64-ios
   for program in $(find .zig-cache/o -name 'test-*' -type f -perm -u+x); do
     zig-out/bin/cogtool bundle ios --out bundles/ios-tests --cog zips/ios --name $(basename $program) \
       --id <id> --version 0.2.0 --profile <profile> --sign "Apple Development: <name> (<team id>)" $program
     xcrun devicectl device install app --device <device> bundles/ios-tests/$(basename $program).app
     xcrun devicectl device process launch --console --terminate-existing --device <device> <id>
   done
   ```

2. Every example and the release game as an app, with `cogtool bundle ios`, `<profile>` being the profile's file under `~/Library/Developer/Xcode/UserData/Provisioning Profiles/` and `<device>` the iPhone's identifier from `xcrun devicectl list devices`:

   ```sh
   zig build examples -Dtarget=aarch64-ios -Doptimize=ReleaseFast
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/$name
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle ios --out bundles/ios --cog zips/ios --name $name --id <id> \
       --version 0.2.0 --profile <profile> --sign "Apple Development: <name> (<team id>)" \
       --files stage/$name zig-out/examples/$name/$name
   done
   ```

   And Pop, the example in Zig, by its own build, with the id the profile is for in place of its own:

   ```sh
   sed -i '' 's/com.dvoyni.cog.pop/<id>/' bindings/zig/example/build.zig
   (cd bindings/zig/example && zig build bundle -Dtarget=aarch64-ios -Doptimize=ReleaseFast \
     -Dprofile=<profile> -Dsign="Apple Development: <name> (<team id>)")
   cp -R bindings/zig/example/zig-out/pop-bundle/Pop.app bundles/ios/pop.app
   ```

3. Install and launch each in turn, its log in the terminal:

   ```sh
   xcrun devicectl device install app --device <device> bundles/ios/<name>.app
   xcrun devicectl device process launch --console --terminate-existing --device <device> <id>
   ```

4. Have at hand: a pad among Xbox, PlayStation and Switch Pro, paired over Bluetooth; a Bluetooth keyboard, if there is one; and wired headphones or AirPods.

**Each example and the release game running**

- [ ] Each app but Pop, as it installs over the last, shows on the home screen by its name with cog's icon.
- [ ] Launch minimal (step 3): the terminal shows `cog 0.2.0` and no error, and the app stays open with nothing drawn, since an iOS app cannot quit itself.
- [ ] Launch files (step 3), and read the terminal: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Start it again: the run number is one more.
- [ ] Launch slice (step 3): a sprite and a line of text show, and a short tone is heard once as it starts. The terminal holds no error.
- [ ] Launch sprites (step 3): a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. The terminal reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Rotate the phone with the sprites example open: the art is redrawn at the largest whole-number zoom that fits the new shape, its pixels square.
- [ ] Launch text (step 3): the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Launch meshes (step 3): a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Launch debug (step 3): red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, launch sound (step 3) and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. The terminal holds no error.
- [ ] Launch lifecycle (step 3) and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. The terminal has `device lost and made again: loss <n>` for each, and no error.
- [ ] Launch ui (step 3): it shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. The terminal holds no error.
- [ ] Launch wickwalk (step 3): it plays in landscape, its title menu over the dimmed yard, `Wickwalk` above Play and Settings, with no Quit, since an iOS app never quits. Tap Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. A stick shows in the lower left of the safe area and a button in its lower right, and the bottom wall reads `Left stick: walk  Right button: throw spark`.
- [ ] Launch pop (step 3): it plays in landscape, and the home screen has it as `Pop`, with an icon of its own, four discs on a dark square. Twelve discs in four colours drift about and turn back at the screen's edges, over the line `Click the discs`; a panel at the top left reads `Score 0` and `Best 0` above `Start over`. Tap a disc: it goes with a short pop, higher for a small disc than for a large one, another disc comes, and the score and the best go up by one. Tap `Start over`: the score is 0 and the best stays. Launch it again: the best is as it was. The terminal holds no error.

**Input**

- [ ] In the input example, put one, two and then five fingers down and move them: each is listed with its id and position while down, and lifting each takes it off the list.
- [ ] In the input example, tap the text lines under `Text`: the on-screen keyboard comes up and the prompt reads `text input on: type, Backspace deletes, Enter or a tap here stops`. Type a word on it: its letters join the line after `> ` as they are typed, and the keyboard's delete key takes the last one off. Tap the lines again: the keyboard goes, and the prompt reads `text input off: Enter or a tap here turns it on`.
- [ ] In the input example, with the on-screen keyboard up: it shows no suggestions or autocorrection for cog's text field, and a word typed whole, accented letters included, such as `café` with é from a held e, joins the line once. Switch the keyboard to Japanese (Romaji) and type `nihon`, then pick a conversion: nothing joins the line while it composes, and the committed characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone.
- [ ] In the input example, with Chinese, Simplified (Pinyin) and Japanese (Kana) added in Settings > General > Keyboard > Keyboards: the globe key offers both for cog's text field. On Pinyin, type `zhongwen` and pick 中文 from the candidates in the keyboard; on Kana, type に and ほ and pick a conversion: each time nothing joins the line while it composes, the committed characters join it at once, and tapping the lines while composing turns text input off with what was composed joining the line.
- [ ] With a Bluetooth keyboard connected, if there is one: in the input example, hold W A S D: the marker moves, and each key held is listed by its label.
- [ ] In wickwalk, hold the stick with one thumb and tap the button with the other: the lamplighter walks the way the stick points and throws a spark the way it last walked, both at once.
- [ ] In wickwalk, throw sparks at a lantern until it lights: each spark crackles as it flies, the lantern lights with a chime and the score rises by 10.
- [ ] Connect an Xbox pad with the input example open: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, tap Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the finger is on it, and nothing stays lit once the finger lifts. Tap a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a tap on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with a finger: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, drag the tiles with a finger: they follow, and coast on after the release, stopping at the ends; a tap while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Tap a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then tap its track: the thumb follows, and the percentage beside it. Tap Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Tap `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Tap `Turn it` on the panel in 3D: the panel turns the other way, and still takes taps where it is drawn.
- [ ] In the ui example, tap the notes field: the on-screen keyboard comes up and the field stays in sight above it: where the keyboard would cover it, the screen slides up just far enough. Type several lines: the field grows to its largest, then scrolls, keeping the caret in sight, and the screen keeps it clear of the keyboard as it grows. Tap a tile: editing ends, the keyboard goes, and the screen slides back.
- [ ] In the ui example, tap the name field and type `Ada 42` on the on-screen keyboard: the placeholder goes, and the letters and the space join it but not the digits. Tap the password field and type: each character shows as a dot, •.
- [ ] In the ui example, switch the keyboard to Japanese (Romaji) and type `nihon` in the notes field: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, over a translucent amber block, with the conversions offered in the keyboard and no second composition drawn by the system. Pick one: the characters join the text.
- [ ] In the ui example, switch the keyboard to Korean and type 한 in the name field, then tap the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In the ui example, with Chinese, Simplified (Pinyin) and Japanese (Kana) added in Settings > General > Keyboard > Keyboards: the globe key offers both for its fields. On Pinyin, type `zhongwen` in the notes field: the composition draws in the field, the candidates in the keyboard; pick 中文: it joins the text as two missing-glyph boxes. On Kana, type に and ほ and pick a conversion: it joins the text alike.
- [ ] In wickwalk's title menu, tap Settings: `Settings` shows sliders for Music and Sound, the touch controls, `Left stick: walk` and `Right button: throw spark`, and Back. Drag the Music slider's thumb and tap its track: the music's volume follows; Sound sets the effects'. Tap Back, then Play: the menu goes, and a tap in the yard throws no spark at it. Go to the home screen and back: in the pause menu, Restart lays the yard out again with the score it began with, and Quit to title saves and shows the title, which has no Quit.
- [ ] With a pad, use wickwalk's menus: the D-pad and the left stick show the focused look, amber, and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east, such as `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad.

**Sound**

- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones, or take the AirPods out: the sound moves to the phone's speaker and goes on from where it was, with no click, and the terminal holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Vorbis loop streamed from data.pack, starts once it has loaded, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the phone vibrates, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Launch files (step 3): the terminal reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.

**Going to the background and back**

- [ ] In the sound example, go to the home screen for ten seconds and come back: nothing plays while it is away, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, go to the home screen and come back: the terminal has `suspended: saved`, then `resumed`, and the screen shows everything as it was.
- [ ] In wickwalk, go to the home screen and come back: the pause menu shows, `Paused` above Resume, Restart and Quit to title; tap Resume: it plays on. Go home again, then close the app from the app switcher and start it: it begins at the level and the score the saved yard began with.

**Rotation and the safe area**

- [ ] Rotate the phone with wickwalk open, to portrait and to each landscape: it stays in landscape, following the game's lock, and turns to whichever landscape the phone is held in.
- [ ] In each landscape, wickwalk's stick and button sit inside the safe area, clear of the notch or Dynamic Island and the home indicator, and the yard is not cut by them.
- [ ] Rotate the phone with the lifecycle example open: `resized to <w> by <h>` is logged for each turn, and the `devices lost` count goes on.

**Device loss**

- [ ] In wickwalk, mid-yard, put three fingers down at once: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. The terminal holds no error.
- [ ] With a hardware keyboard connected, if there is one, press F9 in wickwalk: the same happens.

**Frame pacing**

- [ ] Watch the sprites example for 30 seconds: the critters and the runner move evenly at the display's rate, 120 Hz on a ProMotion screen, with no hitch or stutter.
- [ ] Play wickwalk for a minute: the lamplighter and the wisps move evenly, with no hitch or stutter, also while a level loads.

## The Android phone

On a desktop host with the NDK, the Android SDK with its build-tools, a JDK and `adb`, the Android phone attached by USB with USB debugging on, as `adb devices` lists it. `<NDK>` is the NDK's folder. The log is logcat's.

1. The offscreen suite through `adb shell`, built for arm64, in both thread modes, passing with no test skipped for want of a GPU:

   ```sh
   git clone https://github.com/dvoyni/cog.git cog-release && cd cog-release && git checkout <commit>
   zig version                                   # 0.17.1
   zig build test -Dtarget=aarch64-linux-android -Dndk=<NDK>
   zig build test -Dtarget=aarch64-linux-android -Dndk=<NDK> -Dsingle-thread
   ```

2. Every example and the release game as an APK, with `cogtool bundle android`, signed with the debug key:

   ```sh
   zig build -Doptimize=ReleaseFast
   zig build examples -Dtarget=aarch64-linux-android -Doptimize=ReleaseFast -Dndk=<NDK>
   gh run download <run id> --repo dvoyni/cog --name zips-linux --dir zips
   unzip -q zips/cog-0.2.0-android-aarch64-release.zip -d zips/android
   mkdir -p stage && for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     rm -rf stage/$name && cp -R zig-out/examples/$name stage/$name && rm -f stage/$name/lib$name.so
   done
   for name in debug files input lifecycle meshes minimal slice sound sprites text ui wickwalk; do
     zig-out/bin/cogtool bundle android --out bundles/android --cog zips/android --name $name \
       --id com.dvoyni.cog.$name --version 0.2.0 --files stage/$name zig-out/examples/$name/lib$name.so
   done
   ```

   And Pop, the example in Zig, by its own build, one APK of both CPUs:

   ```sh
   (cd bindings/zig/example && zig build bundle -Dtarget=aarch64-linux-android -Doptimize=ReleaseFast -Dndk=<NDK>)
   cp bindings/zig/example/zig-out/pop-bundle/Pop.apk bundles/android/pop.apk
   ```

3. Install each, start it from the launcher, or with `am start`, and read its log:

   ```sh
   adb install -r bundles/android/<name>.apk
   adb shell am start -n com.dvoyni.cog.<name>/com.dvoyni.cog.CogActivity
   adb logcat --pid=$(adb shell pidof com.dvoyni.cog.<name>)
   ```

4. Have at hand: a pad among Xbox, PlayStation and Switch Pro, paired over Bluetooth; and wired headphones.

**Each example and the release game running**

- [ ] Each APK installs, and the launcher shows it by its name with cog's icon, but for Pop's own.
- [ ] Start minimal from the launcher: the app closes at once, back to the launcher, and logcat shows `cog 0.2.0` and no error.
- [ ] Start files from the launcher, and read logcat: the root's entries, from the disk, data.pack, patch/ and saves/ merged; `levels/2.txt reads "Level 2, patched."` and `hello.txt reads "Hello from data.pack."`, each followed by its size, "as read"; `settings.txt is not there: the defaults stand`; `dlc/ is unmounted and destroyed`; `this is run <n>, counted in saves/runs.txt`; and `../outside.txt is refused:` with the reason. The one error is the line cog logs as it refuses that path, `fs_api->read: "../outside.txt": paths may not contain ".."`, as it logs every refused call. Start it again: the run number is one more.
- [ ] Start slice from the launcher: a sprite and a line of text show, and a short tone is heard once as it starts. Logcat holds no error.
- [ ] Start sprites from the launcher: a crowd of 40 critters walks across the top, each tinted its own colour, mirrored to face the way it walks and turning at the sides, its pixels square and sharp. A 9-slice panel at the left, stretched wide and tall, keeps its rounded corners, light rivets and gold frame at their pixel size in both. A grass and dirt tile repeats along the ground strip with no seam. Between the panels and the critters at the right, a gold star has a smooth blue halo around it, which swells and shrinks, and a thin light line all along its outline. At the right, three critters and a runner crumble away pixel by pixel behind a glowing orange edge and come back, each at its own pace.
- [ ] In the sprites example, watch the runner on the ground strip for 16 seconds: it plays its run cycle standing on its feet in every frame, its legs and its pace easing from slow to fast and back every 8 seconds, and it turns at the strip's ends. Logcat reads `run cycle: foot down, frame <n> at <s> s into the cycle, speed <x>` for frames 0 and 4 alone, and holds no error.
- [ ] Rotate the phone with the sprites example open: the art is redrawn at the largest whole-number zoom that fits the new shape, its pixels square.
- [ ] Start text from the launcher: the default font at 12 to 64 pixels per em, sharp at each size, in five colours and with two outlines; one paragraph three times, wrapped and aligned left, centre and right; a counter changing every second, never half drawn; the same line in a bitmap font and in a pixel font; a line with a gold coin, a blue gem and a red heart among its yellow letters, each as tall as the line, in its own colours and smooth, the letters alone outlined in red, and its words "mends one" in the larger letters of a second font, on the same baseline; a line waving in a custom material, a gem waving with it in its own blue; and a caret stepping through a line twice a second, its byte offset written beside it.
- [ ] Start meshes from the launcher: a ground plane, spheres, a cube and a pyramid under a camera looking down. A back row of spheres runs from glossy and matte plastic to gold and copper; the teal cube and the terracotta pyramid turn; a blue light circles the meshes beside its marker, its highlights moving over them; a warm spot light shines down on the pyramid; a marker glows on its own; and the sphere at the front right, lit only by the circling light and the ambient colour, reads darker than the rest.
- [ ] Start debug from the launcher: red, green and blue axes at the origin; each mesh's bounds as a white wireframe box; a cyan wireframe sphere circling the meshes; each mesh's name over it, facing the camera; the scene time and a legend at the top left. A yellow ray sweeps across the meshes from a marked origin at the left, its hits marked by small spheres that trail it for two seconds, the nearest red and the others orange, the ground never hit. A ring of twelve posts rises and falls in turn, each with a sphere on top, and a magenta line passes behind the meshes, its hidden parts faint.
- [ ] In headphones, start sound from the launcher and listen through two loops of its 8-second script: four chords (C, A minor, F, G), two seconds each, with no gap or click where the loop starts again; four short blips a second, each at its own pitch and from its own side; at 2 s the music fading to half over a second, and at 6 s back to full; just after 4 s the blips held for half a second, the two held sounding together as they resume. The line at the bottom names each step as it comes. Nothing clicks.
- [ ] In headphones, follow the sound example's orange disc circling the blue one: a buzzing hum circles your head with it once every four seconds, loud and fully in one ear as the disc passes beside the blue one, quiet and centred as it swings far above or below. Logcat holds no error.
- [ ] Start lifecycle from the launcher and watch for 30 seconds: every five seconds the device is lost, the `devices lost` count at the bottom rises, and everything on screen comes back as it was: the managed texture with its yellow band, the unmanaged texture, the two gem sprites, the ring sprite and every line of text. Logcat has `device lost and made again: loss <n>` for each, and no error.
- [ ] Start ui from the launcher: it shows three panels at its left: `Inventory (5)`, five rows, each a swatch, an item's name and its count, `x1`, above Add, Loot and Shuffle and a bin reading `Drop a row in the bin`; `Form`, a name field, a password field and a notes field, each showing its placeholder dimmed, a `Volume` slider at `50%`, a ticked `Music` checkbox and `Nothing happened yet`; and `Tiles`, a scroll area of numbered tiles with a scrollbar along its bottom and its right. At its top right, in a viewport of its own, `A screen in a viewport` stands above a `Pressed 0 times` button; at its bottom right, a panel turned in 3D, `A panel in 3D` above `Turn it`. Logcat holds no error.
- [ ] Start wickwalk from the launcher: it plays in landscape, its title menu over the dimmed yard, `Wickwalk` above Play, Settings and Quit. Tap Play: the menu goes, leaving the yard named "The Lantern Yard" at one top corner of the floor and `Score 0` at the other, the lamplighter, five dark lanterns, drifting wisps and standing stones lit by the moon. A stick shows in the lower left of the safe area and a button in its lower right, and the bottom wall reads `Left stick: walk  Right button: throw spark`.
- [ ] Start Pop from the launcher: it plays in landscape, and the launcher has it as `Pop`, with an icon of its own, four discs on a dark square. Twelve discs in four colours drift about and turn back at the screen's edges, over the line `Click the discs`; a panel at the top left reads `Score 0` and `Best 0` above `Start over`. Tap a disc: it goes with a short pop, higher for a small disc than for a large one, another disc comes, and the score and the best go up by one. Tap `Start over`: the score is 0 and the best stays. Close it, and start it again: the best is as it was. Logcat holds no error.

**Input**

- [ ] In the input example, put one, two and then five fingers down and move them: each is listed with its id and position while down, and lifting each takes it off the list.
- [ ] In the input example, tap the text lines under `Text`: the on-screen keyboard comes up and the prompt reads `text input on: type, Backspace deletes, Enter or a tap here stops`. Type a word on it: its letters join the line after `> ` as they are typed, and the keyboard's delete key takes the last one off. Tap the lines again: the keyboard goes, and the prompt reads `text input off: Enter or a tap here turns it on`.
- [ ] In the input example, with the on-screen keyboard up, tap one of its suggestions: the word joins the line once. Switch the keyboard to Japanese (Romaji) and type `nihon`, then pick a conversion: nothing joins the line while it composes, and the committed characters join it at once, each drawn as the default font's missing-glyph box, since the font draws Latin-1 alone.
- [ ] In the lifecycle example, press Back: `close requested: close again to save and quit` shows and it keeps running; Back again: `closed again: saved, quitting`, and the app ends.
- [ ] In wickwalk, press Back: `Save before quitting?` and `Tap left: save  right: play on` show; tap the right: it plays on. Back again, tap the left: it saves and quits.
- [ ] In wickwalk, hold the stick with one thumb and tap the button with the other: the lamplighter walks the way the stick points and throws a spark the way it last walked, both at once.
- [ ] In wickwalk, throw sparks at a lantern until it lights: each spark crackles as it flies, the lantern lights with a chime and the score rises by 10.
- [ ] Connect an Xbox pad with the input example open: it fills a slot with the pad's name and its family, `Xbox`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (A) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With an Xbox pad, play wickwalk: the bottom wall reads `Stick/D-pad: walk  A: throw spark  Menu: pause`; the left stick and the D-pad walk; A throws the way the lamplighter faces; Menu pauses, the pause menu showing, and Menu again plays on. A wisp's hit rumbles the pad. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a PlayStation pad (DualShock 4 or DualSense) with the input example open: it fills a slot with the pad's name and its family, `PlayStation`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (Cross) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a PlayStation pad (DualShock 4 or DualSense), play wickwalk: the bottom wall reads `Stick/D-pad: walk  Cross: throw spark  Options: pause`; the left stick and the D-pad walk; Cross throws the way the lamplighter faces; Options pauses, the pause menu showing, and Options again plays on. A wisp's hit rumbles the pad. Disconnect the pad mid-yard: the game pauses.
- [ ] Connect a Switch Pro Controller with the input example open: it fills a slot with the pad's name and its family, `Switch`, its sticks and triggers move their numbers, its face buttons show by position, south, east, west and north, the last event reads `<slot> connected: <name>`, and south (B) rumbles the pad. Disconnect it: `<slot> disconnected`.
- [ ] With a Switch Pro Controller, play wickwalk: the bottom wall reads `Stick/D-pad: walk  B: throw spark  +: pause`; the left stick and the D-pad walk; B throws the way the lamplighter faces; + pauses, the pause menu showing, and + again plays on. A wisp's hit rumbles the pad. Disconnect the pad mid-yard: the game pauses.

**Menus and text fields**

- [ ] In the ui example, tap Add: a row joins the middle of the list, and the title counts it; Loot: one row's count rises; Shuffle: the rows change places, none blinking or made anew. Each button lightens while the finger is on it, and nothing stays lit once the finger lifts. Tap a row: the screen dims under `Throw away the <item>?`, with Throw away and Keep; Keep, or a tap on the dimmed screen, closes it, and Throw away takes the row away.
- [ ] In the ui example, drag a row with a finger: past a few pixels a stand-in with its item's name follows from where it was held, the row fades, and the bin lights while the stand-in is over it. Drop it on the bin: the row goes, and the form's last line reads `Dropped in the bin`. Drop another elsewhere: it comes back as it was.
- [ ] In the ui example, drag the tiles with a finger: they follow, and coast on after the release, stopping at the ends; a tap while they coast stops them and chooses no tile. Drag a scrollbar's thumb, and press its track: the tiles follow. Tap a tile: the form's last line reads `Tile <n>`, its number.
- [ ] In the ui example, drag the volume slider's thumb, then tap its track: the thumb follows, and the percentage beside it. Tap Music: its box goes dark and the last line reads `Music off`; again: `Music on`. Tap `Pressed 0 times` in the viewport: it reads `Pressed 1 time`, then `Pressed 2 times`. Tap `Turn it` on the panel in 3D: the panel turns the other way, and still takes taps where it is drawn.
- [ ] In the ui example, tap the notes field: the on-screen keyboard comes up and the field stays in sight above it: where the keyboard would cover it, the screen slides up just far enough. Type several lines: the field grows to its largest, then scrolls, keeping the caret in sight, and the screen keeps it clear of the keyboard as it grows. Tap a tile: editing ends, the keyboard goes, and the screen slides back.
- [ ] In the ui example, tap the name field and type `Ada 42` on the on-screen keyboard: the placeholder goes, and the letters and the space join it but not the digits. Tap the password field and type: each character shows as a dot, •.
- [ ] In the ui example, switch the keyboard to Japanese (Romaji) and type `nihon` in the notes field: the composition draws in the field at the caret, its characters the default font's missing-glyph boxes, over a translucent amber block, with the conversions offered in the keyboard and no second composition drawn by the system. Pick one: the characters join the text.
- [ ] In the ui example, switch the keyboard to Korean and type 한 in the name field, then tap the notes field while the syllable is still composing: 한 stays in the name field, once, and nothing of it shows in the notes field.
- [ ] In the ui example, open the dialog on a row and press Back: it closes. Press Back again: the app ends.
- [ ] In wickwalk's title menu, tap Settings: `Settings` shows sliders for Music and Sound, the touch controls, `Left stick: walk` and `Right button: throw spark`, and Back. Drag the Music slider's thumb and tap its track: the music's volume follows; Sound sets the effects'. Tap Back, then Play: the menu goes, and a tap in the yard throws no spark at it. Go to the home screen and back: in the pause menu, Restart lays the yard out again with the score it began with, and Quit to title saves and shows the title, where Quit quits.
- [ ] With a pad, use wickwalk's menus: the D-pad and the left stick show the focused look, amber, and move it between the buttons and the sliders, left and right move a slider, south presses, and east or start go back. The settings list `Stick or D-pad: walk` and the pad's own names for south, start and east, such as `A: throw spark`, `Menu: pause` and `B: back` on an Xbox pad.

**Sound**

- [ ] Play the sound example in headphones and, mid-loop, unplug the headphones: the sound moves to the phone's speaker and goes on from where it was, with no click, and logcat holds no error. Plug them back in and choose them again as the output if the system does not: the sound moves back.
- [ ] In wickwalk, listen: the music, an Ogg Vorbis loop streamed from data.pack, starts once it has loaded, loops with no gap, and plays on through every level's load, the effects over it; nothing clicks.
- [ ] In wickwalk, walk into a wisp: it thuds, the phone vibrates, the lamplighter is tinted red for about a second, during which wisps pass through it, and one of the flames on the wall at the top left goes out. Lose the last flame: the yard is laid out again.

**Loading from a pack**

- [ ] In wickwalk, light all five lanterns: the last rings an arpeggio and the next yard, "The Mossy Court", comes in, named at the floor's corner, then "The Verdigris Walk", then "The Lantern Yard" again with more wisps. Each level, its map and its stones' materials are read from data.pack, so each yard coming in is a load from the pack, under a loading screen counting `Loading <n>%` where it was not ready in time.
- [ ] Start files from the launcher: logcat reads `hello.txt reads "Hello from data.pack."`, a file data.pack alone holds, and `levels/2.txt reads "Level 2, patched."`, the packed file overridden by the loose patch/ folder mounted above it.
- [ ] Run `unzip -l bundles/android/wickwalk.apk`: it lists `assets/data.pack`, the APK's assets being where the levels above were read from.

**Going to the background and back**

- [ ] In the sound example, go to the home screen for ten seconds and come back: nothing plays while it is away, and the script goes on from the step it was at, as the line at the bottom shows, with no jump in time.
- [ ] In the lifecycle example, go to the home screen and come back: logcat has `suspended: saved`, then `resumed`, and the screen shows everything as it was.
- [ ] In wickwalk, go to the home screen and come back: the pause menu shows, `Paused` above Resume, Restart and Quit to title; tap Resume: it plays on. Go home again, then close the app from the app switcher and start it: it begins at the level and the score the saved yard began with.

**Rotation and the safe area**

- [ ] Rotate the phone with wickwalk open, to portrait and to each landscape: it stays in landscape, following the game's lock, and turns to whichever landscape the phone is held in.
- [ ] In each landscape, wickwalk's stick and button sit inside the safe area, clear of the cutout and the gesture bar, and the yard is not cut by them.
- [ ] Rotate the phone with the lifecycle example open: `resized to <w> by <h>` is logged for each turn, the `devices lost` count goes on, and the app never restarts.

**Device loss**

- [ ] In wickwalk, mid-yard, put three fingers down at once: the GPU device is lost and the game carries on, its loading screen shown while everything reloads, then the yard as it was, every sprite, stone, line of text and help line redrawn, the music playing on. Logcat holds no error.
- [ ] With a hardware keyboard connected, if there is one, press F9 in wickwalk: the same happens.

**Frame pacing**

- [ ] Watch the sprites example for 30 seconds: the critters and the runner move evenly at the display's rate with no hitch or stutter.
- [ ] Play wickwalk for a minute: the lamplighter and the wisps move evenly, with no hitch or stutter, also while a level loads.

**Profiling**

- [ ] The debug example's text, and what profiling costs on the phone. The bench draws offscreen, so the screen shows nothing of it.
  1. Start debug from the launcher and turn the phone sideways: from the second second on, lines of numbers stand under the legend, `game: raycast` the first and those of `cog.gfx:` the last. Each can be read, and none runs off the screen.
  2. Look for `gpu` in the group that begins `cog: frame`, and write down whether it is there and its two numbers.
  3. Build the sprites benchmark with profiling off and on, `<host>` being the one folder in the NDK's `toolchains/llvm/prebuilt/`:

     ```sh
     zig build -Dtarget=aarch64-linux-android -Doptimize=ReleaseFast -Dndk=<NDK> --prefix stage/bench
     cp bench/sprites/bench.c stage/bench/off.c
     sed 's/^    cog_plugin_register_builtins();/& cog_core_metrics_register();/' bench/sprites/bench.c > stage/bench/on.c
     for kind in off on; do
       <NDK>/toolchains/llvm/prebuilt/<host>/bin/aarch64-linux-android29-clang -std=c23 -O2 -Iinclude -Ibench/sprites \
         stage/bench/$kind.c bench/sprites/world.c stage/bench/lib/libcog.a -lm -llog -landroid -o stage/bench/bench-$kind
     done
     adb push stage/bench/bench-off stage/bench/bench-on /data/local/tmp/
     ```

  4. Run the two in turn, three times, the phone's screen on and nothing else running:

     ```sh
     for round in 1 2 3; do for kind in off on; do echo $kind; adb shell /data/local/tmp/bench-$kind; done; done
     adb shell rm /data/local/tmp/bench-off /data/local/tmp/bench-on
     ```

     Each prints a row for 100, 1000 and 10000 sprites, and logs no error. Write down `frame ms`, on beside off. Where on is longer by more than the runs of one kind differ among themselves, and `gpu` was there in step 2, tell the owner before ticking: whether `cog.gpu` stays with the one call is theirs to decide.
- [ ] The characters example's crowd of 100, with profiling on. The owner runs it.
  1. Build and bundle the example with its numbers shown:

     ```sh
     zig build examples -Dtarget=aarch64-linux-android -Doptimize=ReleaseFast -Dndk=<NDK> -Dprofiling --prefix stage/profiling
     rm -rf stage/characters && cp -R stage/profiling/examples/characters stage/characters && rm stage/characters/libcharacters.so
     zig-out/bin/cogtool bundle android --out bundles/android --cog zips/android --name characters \
       --id com.dvoyni.cog.characters --version 0.2.0 --orientation landscape --files stage/characters \
       stage/profiling/examples/characters/libcharacters.so
     adb install -r bundles/android/characters.apk
     ```

  2. Start it from the launcher, with the phone's display at 60 frames a second. From the second second on, lines of numbers stand at the top left.
  3. Press `Crowd`. 100 figures walk and run behind the first one, every one of them in view, with no hitch or stutter.
  4. Watch for a minute. The first number after `frame`, its mean, stays at 16.7 ms, 60 frames a second. In the lines of `cog.mesh_anim` `characters` is 101 or more.
  5. Write down the phone's model, both numbers after `pose`, the mean and the highest, and those after `characters` and `updates`.

**Terrain's speed**

- [ ] The terrain benchmark, once, with 4 grounds and with 8: the first time a phone is measured. The owner runs it. It draws offscreen, so the screen shows nothing of it, and it leaves nothing on the phone.
  1. Let the phone cool, close every app, unlock it and keep its screen on until the end.
  2. Run it from the clone, in one command:

     ```sh
     zig build bench-terrain -Dtarget=aarch64-linux-android -Dndk=<NDK>
     ```

     Its first line names the phone's GPU. The rows come one by one, in a few minutes, the last of them `1000 level rays, 2 m up`.
  3. Look at the two rows `4 grounds, from the air` and `4 grounds, from the ground`, and under `a whole frame` at the second number, the median. Both are 16.7 or less: the phone holds 60 frames a second. Then come the two of `8 grounds`, which have no limit.
  4. Keep all that it printed, with the phone's model. The numbers of `4 grounds` and `8 grounds` go into [architecture.md, What terrain costs](architecture.md#what-terrain-costs), a column for the phone beside `Native` and `Chromium`, in the table under "What it gave".
  5. Where a row of `4 grounds` is over 16.7, terrain's build is not done yet: send all of the rows back, and what costs the most is seen to first. The rows below tell which it is: `a colour picture`, `HIDE_REPEATS`, `TRIPLANAR`, the lights and `terrain's own`, each beside `4 grounds` or the plain cliff.

## Steam

On the owner's Windows box, Linux box and Mac, and a Steam Deck, or Big Picture on one of the three. It checks the storefront example, [`examples/storefront`](../examples/storefront/README.md), on Valve's test app, 480, Spacewar. Get it ready:

1. Follow the README's "Adding Steam's library" on the Linux box and on the Mac, in the clone each builds in.
2. Follow its "Bundling it" on the Linux box, for Linux and for Windows, and on the Mac, for macOS. Copy the Windows folder to the Windows box and the Linux one to the Steam Deck. The items call the program in the bundle `storefront`: `storefront.exe` on Windows, `storefront.app/Contents/MacOS/storefront` on macOS.
3. On each machine follow its "Starting it from Steam", up to the Launch Options.
4. Take back what an earlier run unlocked, so that the popup can show: open `steam://open/console` in a browser, and in the console that opens in Steam enter `achievement_clear 480 ACH_WIN_ONE_GAME`.

**With Steam closed,** on Windows, Linux and macOS

- [ ] Quit Steam from its menu, not only its window. Run `storefront` in a terminal. A window opens, showing `Player: none` and the system's language. The log has one warning, `the game runs without Steam: Steam is not running`, and no error.
- [ ] Press each button. The line at the bottom says what was done. The link and Portal 2's store page open in the system's browser. The log has no new warning and no error.
- [ ] Close the window. The program ends.

**With Steam open,** on Windows, Linux and macOS

- [ ] Start Steam and sign in. Press Play on Spacewar. The example's window opens, with your Steam name after `Player:` and the language Steam has for Spacewar after `Language:`. Within some seconds Steam's notice shows in a corner of the window.
- [ ] Press Shift+Tab. Steam's overlay opens over the window. Press it again: it closes.
- [ ] Press "Unlock an achievement". Steam's popup shows an achievement over the window.
- [ ] Press "Unlock an achievement" again. No popup shows.
- [ ] Press "Set a stat" three times. The bottom line counts to `Set NumGames to 3`. The log has no warning and no error.
- [ ] Press "Open a link". cog's page on GitHub opens in the overlay, over the window. Press Shift+Tab to close it.
- [ ] Press "Open a store page". Portal 2's store page opens in the overlay. Press Shift+Tab to close it, then close the window.

**Starting again through Steam,** on Windows, Linux and macOS

- [ ] Leave Steam running. See that there is no `steam_appid.txt` in the folder the terminal is in, and run `storefront` there. It logs `Steam starts the game again, as app 480: this process ends`, and ends with no window. Then Steam starts Spacewar by its Launch Options, so the example's window opens. Close it.

**Linux on Wayland**

- [ ] In a Wayland session, press Play on Spacewar. Steam's notice shows in a corner of the window.
- [ ] Press Shift+Tab. The overlay opens. Move the mouse over it, click a button in it and scroll in it: it answers, and nothing in the example's window is pressed. Press Shift+Tab again: it closes.

**Steam's keyboard,** on a Steam Deck, or in Big Picture

- [ ] Start Spacewar, with the same Launch Options. Press the text field. Steam's keyboard comes, clear of the field.
- [ ] Type a few letters on it. They appear in the field.
- [ ] Close the keyboard with its own button, not with Enter. Press the field again. The keyboard comes back, and the letters are still there.
- [ ] Press Enter on the keyboard. It closes, and the bottom line says `Entered`, with what you typed.

**Gamepads behind Steam Input,** on a Steam Deck

- [ ] On the Linux box, run `zig build examples -Dtarget=x86_64-linux-gnu -Doptimize=ReleaseFast`, and copy `zig-out/examples/input` to the Deck. Add its `input` program to Steam there as a non-Steam game, and start it in gaming mode. The first pad's line shows the family `Steam`.
- [ ] Connect a DualSense to the Deck and press one of its buttons. Its line shows the family `PlayStation`, and the Deck's own stays `Steam`.
- [ ] Connect an Xbox pad to the Deck and press one of its buttons. Its line shows the family `Xbox`.

Clear Spacewar's Launch Options once done. What fails gets an issue of its own.

## Network

On each system the sections above name, and in each browser. It checks the network example, [`examples/network`](../examples/network/main.c), with its server GitHub and its echo server someone else's, so the machine needs a network. Build and bundle it as each system's section says, with `network` among the names. On Android give `cogtool bundle android` `--permission android.permission.INTERNET` too.

- [ ] Start the example. Nothing is asked before a button is pressed: it shows `Not asked yet`, `Not connected yet` and `Nothing heard yet`. Press "Ask for cog's latest release": the line under it shows the latest release's name, as cog's releases page on GitHub has it. Press "Talk to an echo server": it says `Connected`, then `It sent back: Hello 1`, and a higher number every 5 seconds. On a phone go to the home screen for a minute and come back: within 30 seconds it says `Connected` and the number goes on. Press the first button again: the release's name shows again. The log has no error.
- [ ] On a Mac, with the example saying `Connected`, click the window's green button, and once it is fullscreen press Cmd-Q. The desktop is back at once, with no black screen.

## Localization

On each system the sections above name, and in each browser. It checks the localization example, [`examples/localization`](../examples/localization/main.c). Build and bundle it as each system's section says, with `localization` among the names. Its buttons take a click or a tap, or the arrows and Enter.

- [ ] With the system, or the browser, in English, Russian or Japanese, start the example: its texts are in that language, and in English with the system in any other. Three buttons at the top read `English`, `Русский` and `日本語`, in every language.
- [ ] Press each of the three in turn, a few times over: every text but those names, the count's `-1` and `+1` and the key at the bottom changes at once. No key such as `shop.greeting` shows for a moment, no letter shows as an empty box, and nothing is cut off. The greeting ends in `…`, its dots low on the line in English and Russian and in the middle of it in Japanese.
- [ ] In Russian, start from `У вас 1 монета` and press `+1`: `2 монеты`, `3 монеты`, `4 монеты`, `5 монет`, and on through `20 монет` to `21 монета` and `22 монеты`. Press `-1` down to 0: `У вас нет монет`, and pressing it again changes nothing. In English the counts read `You have no coins`, `You have 1 coin`, `You have 2 coins`.
- [ ] With 1 coin press the last of the count's buttons: it reads `+1 000` in Russian, and the count `1 001 монета`; in English they read `+1,000` and `1,001 coins`, and in Japanese `+1,000` and `1,001枚`.
- [ ] Press `Winter sale`: the greeting becomes `Winter sale: everything at half price…`, in the other languages too as they are switched to. Press it again: the first greeting is back.
- [ ] The last line shows `shop.forgotten`, a key with no translation, as it is. The log has one error for each language shown, `"shop.forgotten": no translation in "en"`, and no other.

## Prefabs

On each system the sections above name, and in each browser. It checks the prefabs example, [`examples/prefabs`](../examples/prefabs/main.c). Build and bundle it as each system's section says, with `prefabs` among the names. On a phone a tap is the click, and the steps with a key are left out.

1. [ ] Start the example. On a dark ground a grey tower at the left holds two blue turrets, its left one's barrel yellow and its right one's red; a turret stands in the middle, its barrel yellow; and a square target, white, red and white, is at the right. `Turret` is written under each of the three turrets.
2. [ ] Move the mouse around the turrets; on a phone drag a finger. Every barrel points at it, and each turret fires a small bullet that way, more than one a second. Each bullet leaves from its barrel's end and vanishes after about 300 pixels in a window of the size it opens at.
3. [ ] Click an empty place, then two more. A turret appears at each as the button goes down, with its label and a yellow barrel, and aims and fires as the others do.
4. [ ] Press W. The log says `wrote saves/target.prefab.json:`, then the file: three entities, the first named `target` and the last `middle`, each with `cog_transform`, `cog_node` and `cog_sprite`.
5. [ ] Press M. At once 1000 small turrets stand in 25 rows over the window, all aiming at the mouse, and bullets stream towards it. Move the mouse in a circle: they all follow it.
6. [ ] Start the example anew and click two empty places. Look at `Shots`, the count at the top, and press S with bullets in the air: the log says `saved saves/quick.json`, with that count. Click a third place, move the mouse elsewhere and wait a few seconds, then press L. The third turret is gone, the first two are there with every other, the bullets fly on from where they were as S was pressed, and the count goes on from what it was then. The words at the top stand as before, once.
7. [ ] Quit, on the web reload the page, start the example again and press L. It is as S left it.
8. [ ] Press C: the log says `saved saves/quick.json` and `cut off half way`. Press L: the log has one error, from `cog_world_read_json`, then `saves/quick.json is refused, and the game goes on as it was`, and nothing in the window jumps. Press S, then L: it loads again.
9. [ ] The log has `the prefabs are loaded` once a start, and no other error and no warning.

## Models

On each system the sections above name, and in each browser. It checks the models example, [`examples/models`](../examples/models/README.md). Build and bundle it as each system's section says, with `models` among the names. On a phone a tap is the click.

1. [ ] Start the example. `Loading` over a yellow bar shows for a moment, or too briefly to see. Then a paved yard is seen from above, under a dark blue sky: a broken wall of bricks at the back and the left, a pine in each back corner, a lantern left of the middle and a pond at the right. `Click: a crate` is at the bottom.
2. [ ] Look at the light. The paving around the lantern is lit in a warm yellow, which fades with the distance, and the lantern's own head glows. The rest is dim, the tops of things brighter than their sides.
3. [ ] Look at the paving close by. Each tile's edges catch the light differently on its two sides, as if rounded, and nothing on the ground flickers.
4. [ ] Look at the pond. Its water is blue-green, with ripples and small pale crests that move all the time without a jump, and the bed's tiles show faintly through it.
5. [ ] Count the crates: five, a red and a green one at the back, a blue and a yellow one at the left, and a larger one in the middle, in the pale colour of its boards.
6. [ ] Click the ground at six empty places. A crate appears at each as the button goes down, each turned a little further than the last: red, yellow, green, turquoise, blue and violet.
7. [ ] Click the top of a crate, then the pond. A crate stands on top of the one clicked, and one on the water. Click the sky: nothing appears.
8. [ ] The log has `loading: 100%`, then `the level is shown` once, and no error and no warning.

On one desktop, Khronos' sample models:

1. [ ] Run `tests/gltf/fetch_models.sh`, then `zig build`, then `zig-out/bin/cogtool write-traits tests/gltf/models`, then `zig build run-models`. The level is as above, and the line at the bottom is `Click: a crate   Left, Right: Khronos' models`.
2. [ ] Press Right. In place of the level a chess set is in the left half, seen whole, and its photograph-like picture in the right half; `ABeautifulGame/glTF/ABeautifulGame.gltf   1 of 190` is at the top.
3. [ ] Press Right about twenty more times, waiting for each. Every model is whole in its half, and looks as its picture does but for what [architecture.md](architecture.md#how-khronos-models-look) lists. Where the picture is a `.gif`, the right half says that cog cannot show it.
4. [ ] Look at page 22, `BoxAnimated`. A pink box rises out of a blue one, turns in the air and sinks back, over and over, the blue one still. `Clip 1 of 1: #motion/0   Space: the next` is at the bottom. On page 4, `AnimatedCube`, the line has `which moves nothing here`, and the cube stands still.
5. [ ] Press Right to page 83, `Fox`. The fox stands and looks around, and the line is `Clip 1 of 3: #motion/Survey   Space: the next`. Press Space: it walks on the spot, `Clip 2 of 3: #motion/Walk`. Again: it runs, `Clip 3 of 3: #motion/Run`. Again: it looks around as at first.
6. [ ] Press Left back to the first model, and once more. The level is back, and a click puts a crate on it.
7. [ ] Press Left once more. The last model, `190 of 190`, a rounded cube, is shown. Close the window: the example ends.

## Characters

On each system the sections above name, and in each browser. It checks the characters example, [`examples/characters`](../examples/characters/README.md). Build and bundle it as each system's section says, with `characters` among the names. On a phone a tap is the click, the head turns to where a finger is or last was, and the step with a key is left out.

1. [ ] Start the example. A figure of boxes in a blue shirt stands on grey-green ground, a sword in its right hand and a pistol in its left, beside a shut chest at the right. It breathes: its shoulders rise and fall a little, and its feet stay still. At the bottom are a slider under `Stand`, `Walk` and `Run`, its thumb at the left, and a button, `Crowd`.
2. [ ] Move the pointer around the window; on a phone drag a finger over the ground. The figure's head turns to it at once, up, down and to both sides, and its body does not.
3. [ ] Draw the slider slowly to the middle. The figure begins to step and comes to a walk, its arms swinging against its legs. Nothing jumps on the way.
4. [ ] Draw it slowly to the right. The walk becomes a run, leaning forward, with both feet off the ground at moments. Neither foot goes into the ground, and the two never lose step.
5. [ ] Draw it quickly to and fro. The figure follows at once, and never starts its cycle over.
6. [ ] With the figure running, click the ground. It raises its left arm, a yellow line flies from the pistol, the arm is thrown up, and it is running as before in under a second. Its legs run on all the while, and its head still follows the pointer.
7. [ ] Click quickly five times. It shoots anew at each, and ends running as before.
8. [ ] Look at the sword through all of this. It stays in the right hand, and turns with it.
9. [ ] Click the chest. Its lid swings up and stays, and gold shows inside. Click it again: it shuts. Click it twice quickly: the lid turns back from where it is, with no jump.
10. [ ] Press `Crowd`. The camera steps back at once, and behind the figure stands a crowd of the same one, 100 on a phone and on the web and 1000 on a desktop, each with its sword, at paces from a slow walk to a run. They soon fall out of step, and none flickers or vanishes at the window's edges.
11. [ ] Draw the slider and click the ground: the figure in front alone answers. Press `Crowd` again: the crowd is gone and the camera is back.
12. [ ] Press C, twice: the crowd comes and goes as by the button.
13. [ ] The log has `the characters are shown` once, and no error and no warning.

## Faces

On each system the sections above name, and in each browser. It checks the faces example, [`examples/faces`](../examples/faces/README.md). Build and bundle it as each system's section says, with `faces` among the names. On a phone a finger draws the sliders and a tap is the click.

1. [ ] Start the example. A head in a red and cream knitted hat with a ball on it, brown hair, blue-green eyes and a blue sweater, stands in the middle, before a grey-blue ground. It talks with no sound: its lips open, round and widen, its cheeks fill and its brows rise and fall. It smiles at the end of what it says, and begins anew after some 5 seconds, with no jump. At the right an orange flag with a blue cog waves on a pole.
2. [ ] Watch it for ten seconds. Its neck nods and turns a little all the while, and it blinks now and then, whatever its mouth does. The hat, the brows and the teeth go with the head, and no eye shows through a lid. Nothing flickers.
3. [ ] Look at the sliders at the left, `Smile`, `JawOpen`, `Blink` and `Size`, each with a grey thumb and a dark button, `Let go`. The thumb of `JawOpen` moves as the mouth opens and shuts, and that of `Blink` jumps to the right at each blink. That of `Size` stays in the middle.
4. [ ] Press `Talk`, which turns dark. The mouth closes in a moment, with no jump, and stays shut. The head nods and blinks on.
5. [ ] Draw `Smile` slowly to the right and back. The thumb is yellow and its `Let go` blue. The corners of the mouth rise, the cheeks fill and the lower lids lift, evenly with the slider.
6. [ ] Draw `JawOpen` to the right. The mouth opens wide, and the lower teeth and the tongue go down with the jaw; the upper teeth stay. No tooth comes through the skin on the way.
7. [ ] Draw `Blink` slowly to the right. Both eyes close to a line, and no eye comes through its lid on the way. In the middle they stay half shut, and the head no longer blinks by itself.
8. [ ] Draw `Size` to the left, then to the right. The head grows thin, then round. The hat, the brows and the ears fit it all the way, with no gap.
9. [ ] With `JawOpen` at its right end press `Talk`. The mouth stays wide open, while the lips and the brows talk on. Press `Let go` beside `JawOpen`: in about a third of a second, with no jump, the jaw talks too, and the thumb is grey and moves by itself.
10. [ ] Press each other `Let go`. The smile goes, the head blinks again, and `Size` goes back to the middle. Pressed once more, a dark one does nothing.
11. [ ] Look at the flag. Waves run along it away from the pole, light and shade with them, its edges and its cog bend with the cloth, and it stays on the pole. It never stops and never jumps.
12. [ ] The log has `the face is shown` once, and no error and no warning.

## Terrain

On each system the sections above name, and in each browser. It checks the terrain example, [`examples/terrain`](../examples/terrain/README.md). Build and bundle it as each system's section says, with `terrain` among the names. On a phone a tap is the click, one finger drags, and the steps with a key or the right button are left out. Its fog is not seen yet in Safari, in Firefox and on an iPhone.

1. [ ] Start the example. An island in a blue sea, whose far end fades into the sky with no line, is seen from the air: a sandy beach, grass with some 300 pines, a grey mountain with a cliff at the back, brown paths that meet in the middle, a few burnt spots, and the grey stairs of a hole right of the middle. No line and no gap shows where the four terrains meet, in the middle of the island. At the left is a dark square, `Go`, and at the bottom the buttons `Walk`, `Paint`, `Winter`, `Triplanar`, `Hide repeats`, which is orange, and `Fog: haze`, and two sliders, `Detail`, its thumb in the middle, and `Picture`, its thumb at the right end.
2. [ ] Drag over the land, to all sides. The view looks where the drag goes, as by mouse look: to the right as it goes right, and up as it goes up. Nothing is dug.
3. [ ] Press on `Go` above its middle and hold, then move to its sides, then below its middle. The camera flies on where it looks, turns to that side, and flies back. It stops as the button or the finger goes up.
4. [ ] Hold W, A, S and D, then each arrow. The camera flies forward, left, back and right, and never goes into the ground.
5. [ ] Fly low over the island from one end to the other. The land ahead grows finer with no jump that catches the eye, no gap opens in it, and it does not flicker.
6. [ ] Click the grass. A round crater is there at once, dark at its bottom, and the pines that stood there stand in it. Click its rim: it grows. Click where the paths meet: that crater has no gap and no step across it either.
7. [ ] Hold the right button and move over the grass, quickly too. A brown path follows the pointer with no break. The view does not turn.
8. [ ] Press `Paint`, which turns orange, and drag. A path follows as in step 7. Press it again: a drag looks around.
9. [ ] Fly to the hole and look into it. Stairs go down between stone walls. The hole's edge lies on the ground's with no gap, and the grass around it is whole.
10. [ ] Before the top of the stairs press `Walk`. The camera goes down to a person's height. Go on with W or `Go`: down the stairs, into a cave with crystals under a warm lamp, whose light stays in the cave. Turn around and go up the stairs again.
11. [ ] On foot, walk over a hill, and into a crater and out of it. The eye follows the ground with no shaking. Walk to the beach and on: the sea stops you once it is a metre deep. Press `Walk` again: the camera flies.
12. [ ] Press `Winter`. The grass is snow and the pines are white, and the paths, the craters and what was painted are where they were. Press it again: it is summer as before.
13. [ ] Fly up to the cliff and press `Triplanar`. The land may be gone for a moment, the first time alone. Before, the rock's pattern breaks along upright lines where the cliff turns; now it has no line, and is a little softer.
14. [ ] From the air, press `Hide repeats`, which turns blue. The land may be gone for a moment, the first time alone. The grass and the rock are now an even pattern that repeats; press it again, and no repeat catches the eye.
15. [ ] Draw `Detail` to the left. The mountain and the far land grow simpler, with no gap. Draw it to the right: they are as fine as they get. No tree or stone changes.
16. [ ] From the air, draw `Picture` slowly to the left. From the far end nearer and nearer the grounds lose their patterns and keep their colours, with no line, and the craters and what was painted go there. At the left end all of the land is so. Press `Winter`: all of it is snow with its pattern. Press it again, and draw `Picture` to the right end: all is as it was.
17. [ ] From the air, press `Fog: haze`. It reads `Fog: mist`: the sky is pale, mist lies on the sea and the beach, the land shows through it and the mountain stands out of it. Press again, `Fog: none`: the sea ends in a line against a blue sky. Press again: `Fog: haze`, and the line is gone. No press stops the picture, and the land never blinks. With a keyboard, F does the same.
18. [ ] With `Fog: mist`, fly down to the beach and along it. The trees fade one behind another, and nothing far away stands out dark. Then go up, slowly, as high as the mountain: the mist stays below, with no floor and no edge. Much higher the sea's far end shows faintly.
19. [ ] Fly down into the sea off the beach. As the camera goes under, all turns dark green, the sand fades after some metres, and the sky and the shore show overhead. Come up again: the mist is back at once. Do it with `Fog: haze` and `Fog: none` too: each is back as it was, and nothing stops at the surface.
20. [ ] The log has `the island is shown` once, and no error and no warning.

## Levels of detail

On each system the sections above name, and in each browser. It checks the lods example, [`examples/lods`](../examples/lods/README.md). Build and bundle it as each system's section says, with `lods` among the names. On a phone one finger drags, and the step with a key is left out.

1. [ ] Start the example. A green meadow under a blue sky: two lone trees at the left, figures in red shirts that walk away and back in the middle, a strip of grass beside them, a white statue on a block with a few rocks, a long row of columns with a red roof at the right, and a wood behind. At the top left stand the frames a second, the things drawn and the triangles, at the left is a dark square, `Go`, and at the bottom are the buttons `Walk` and `Crowd` and three sliders: `Detail 1.00`, `Fade 20 %` and `Smallest size 1.0`.
2. [ ] Drag over the meadow: the view looks where the drag goes, to the right as it goes right, and up as it goes up. Press on `Go` above its middle and hold, then move to its sides, then below its middle: the camera flies on where it looks, turns to that side, and flies back.
3. [ ] Hold W, A, S and D, then each arrow. The camera flies forward, left, back and right, and never goes into the ground.
4. [ ] Press `Walk`, which turns orange: the camera goes down to a person's height. Face the two lone trees from near by and go back slowly, until they are small. Each grows simpler over some steps at a time, as a fine grain in its leaves and at its edge, and never at a moment. No hole opens in it, it is never gone, and nothing flickers, while going and while standing still. Press `Walk` again.
5. [ ] Go back to them and draw `Detail` to its left end. Both are pictures now. Fly around them: that of the left tree turns to the camera all the way, and stays as wide. The right one's is two cards that cross and do not turn. Neither is ever a thin line.
6. [ ] With `Detail` there look at the statue, the rocks and the figures near by. They are plainly simpler, and still the same things. The figures' elbows and knees bend as they walk, and no part of them comes apart. Draw `Detail` to the right, slowly: all grows finer, fading.
7. [ ] Put `Detail` in its middle and go along the columns close by, then away from them. The stone and the roof may change at different places. No gap opens between them.
8. [ ] Fly above the strip of grass and look along it. Draw `Smallest size` slowly to the right: the far edge of the grass comes nearer and grows thin there, with no hard line. Go forward and back: tufts come and go by the same grain, and none blinks. Draw it back to the left end: the strip is whole.
9. [ ] Draw `Fade` to the left end and go back from the trees: each level now comes at once. Standing still, none flickers to and fro. Draw it to the right end, 50 %: the grain lasts longer. Put it back to about 20 %.
10. [ ] Press `Crowd`. Within a second trees, rocks and tufts stand all around, 2000 on a phone and on the web and 10,000 on a desktop. Fly over them, quickly too: nothing flickers, and nothing vanishes at the window's edges. Note the frames a second and the triangles, here and with `Detail` at 0.50. Press it again: they are gone.
11. [ ] The log has `the meadow is shown` once, and no error and no warning.

## Shadows

On each system the sections above name, and in each browser. It checks the shadows example, [`examples/shadows`](../examples/shadows/README.md). Build and bundle it as each system's section says, with `shadows` among the names. On a phone one finger drags, a tap is the click, and the step with keys is left out. Not seen yet: Safari, Firefox and an iPhone.

1. [ ] Start the example. A paved yard under a blue sky: a statue, a large ball and steps at the left, figures in red shirts that walk in rings, a wire net before a wall, a fence of pickets at the right, trees and houses far down the way. All of them have soft shadows, to the right and away. On a grey plate behind the ball a part of a pattern glows blue-green, where the statue's shadow lies. At the top are the buttons `Yard`, `Street`, `Room`, `Sun on`, `Phone` and `Hide`, a slider, `Sun at 35`, the frames a second and, under them, how many shadow maps are drawn and kept, at the left a dark square, `Go`, and at the bottom nine settings, all blue.
2. [ ] Drag over the yard: the view looks where the drag goes, to the right as it goes right, and up as it goes up. Press on `Go` above its middle and hold, then move to its sides, then below its middle: the camera flies on where it looks, turns to that side, and flies back.
3. [ ] Go close to a figure's feet, to the ball and to the foot of a pole. Each shadow begins where the thing stands, with no light between. No stripes lie on the ground, the statue or the figures.
4. [ ] Draw the sun's slider slowly to the left end, then to the right. The shadows grow very long, then short. No stripes come, not on the steps and the slabs at the right either. Edges may crawl a little while it is drawn, and stand still after. Put it back to about 35.
5. [ ] Watch the plate as a figure or a shadow goes over it: the pattern glows in the shadow alone. Press `Sun on`, which turns to `Sun off`: every shadow is gone, the yard is in even, dim light, and the whole pattern glows. Press it again.
6. [ ] Fly up and look down the way, then go forward. Trees and houses have shadows far off. No line across the ground shows where the shadows grow coarser, no edge crawls as the camera goes, and none jumps.
7. [ ] Press `Street`. It is night, and lamps stand on both sides in a row. The statue, the crates, the posts and the figures near by have shadows from the lamps, and the lamps far down the street give light without. Press `First lamp on`: the lamp at the left goes dark with its bulb, and its light and shadows are gone at once. Press it again: both are back. Stand still: of the 8 maps in a frame some are kept, and the figures' shadows walk with them all the same.
8. [ ] Fly down the middle of the street. The shadows of the lamps ahead fade in, and none flickers. Press `Lamps` twice, to 1: one lamp alone still casts, and the others give light all the same. Press it three times more, to 8.
9. [ ] Press `Room`. The sun comes by the two windows alone, each window's cross in its light on the floor, and nowhere through the walls or the ceiling, but for a hair-thin line where two walls meet. The lamp over the table lights it, with the shadows of the ball, the box and the table. Press `Lamp on`: only the sun is left. Press it again.
10. [ ] Go out through a wall. From outside it is not drawn, and the room's floor is in its shadow still.
11. [ ] Back in the `Yard`, press each setting at the bottom until it is at its first value again. Each says what it is set to, and is orange where it is not at the first. `Edge samples: 1` has hard edges, `Cascades: 0` no shadows, `Distance: 20` none past 20 metres, `Smallest: 60 px` none under the pebbles. No press leaves the yard without its shadows for a moment, but for `Cascades: 0`.
12. [ ] Press `Phone`. Six settings are orange, `Edge samples`, `Distance`, `Cascades`, `Sun's map`, `Level` and `Lamps`. The shadows are coarser with hard edges, and end at 50 metres. Note the frames a second in each of the three places, with `Phone` and without.
13. [ ] With keys: W, A, S, D and the arrows go, Q and E turn the sun, Tab takes the next place, L switches the light, P is `Phone`, H hides the settings at the bottom and shows them, and 1 to 9 press them.
14. [ ] The log has `the yard is shown` once, and no error and no warning.
