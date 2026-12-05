# steamcheck

`github.com/dvoyni/cog/plugins/storefrontsteam/cmd/steamcheck` checks
[storefrontsteam](../..) against a real Steam, by hand, on Steam's test app 480,
Spacewar. It opens a window through gogpu, prints the language and the player's
name, and on a button each unlocks an achievement, sets a stat, shows and
hides Steam's keyboard, shows a store page, and opens a web page. The keyboard
and the web page go through platform, whose on-screen keyboard and URL opener
it overrides with storefrontsteam's. It checks what no test without Steam can:
the overlay and its achievement popup, the keyboard, the store page, the web
page, the relaunch, and real uploads.

It is a command of its own, so that storefrontsteam imports neither gogpu nor
render. Its plugin is in [`plugin`](plugin).

| Button | Key | What it does |
|---|---|---|
| North (Y on Xbox, Triangle on PlayStation) | U | unlocks achievement `ACH_WIN_ONE_GAME` |
| West (X on Xbox, Square on PlayStation) | S | sets stat `NumGames`, to 1, then 2, and so on |
| Right shoulder | K | shows Steam's keyboard |
| Left shoulder | Escape | hides Steam's keyboard |
| Right trigger | P | shows Portal 2's store page, app 620: Spacewar has none |
| Left trigger | O | opens Steam's page on its overlay, `https://partner.steamgames.com/doc/features/overlay` |

Steam's library is looked for beside the executable, and `steam_appid.txt` in
the folder the command runs in, so the steps build it into a folder of its own
with both and run it from there. Building on Linux and macOS takes
`CGO_ENABLED=0` and `-tags nofakecgo`: gogpu's goffi and purego each carry a
cgo shim, and without the tag the link fails with a duplicate `_cgo_init`.

## Steps

Run them on Windows, Linux and macOS, in a terminal, from the repository's root,
with Go installed. Steam's own lines, starting `[S_API`, may come first in what
it prints, and are not the command's. Each key pressed on the keyboard also
prints `typed` with its letter, such as `typed 'u'`, beside the line a step
names: that is the window's text input, not more than the step says.

### Building

1. Build the command into a folder of its own, copy Steam's library beside it,
   and write `480` into `steam_appid.txt` there.

   On Windows, in PowerShell:

   ```powershell
   New-Item -ItemType Directory -Force $HOME\steamcheck
   go build -o $HOME\steamcheck\steamcheck.exe ./plugins/storefrontsteam/cmd/steamcheck
   Copy-Item plugins\storefrontsteam\redist\steam_api64.dll $HOME\steamcheck
   Set-Content $HOME\steamcheck\steam_appid.txt 480
   cd $HOME\steamcheck
   ```

   On Linux:

   ```sh
   mkdir -p ~/steamcheck
   CGO_ENABLED=0 go build -tags nofakecgo -o ~/steamcheck/steamcheck ./plugins/storefrontsteam/cmd/steamcheck
   cp plugins/storefrontsteam/redist/libsteam_api.so ~/steamcheck
   echo 480 > ~/steamcheck/steam_appid.txt
   cd ~/steamcheck
   ```

   On macOS:

   ```sh
   mkdir -p ~/steamcheck
   CGO_ENABLED=0 go build -tags nofakecgo -o ~/steamcheck/steamcheck ./plugins/storefrontsteam/cmd/steamcheck
   cp plugins/storefrontsteam/redist/libsteam_api.dylib ~/steamcheck
   echo 480 > ~/steamcheck/steam_appid.txt
   cd ~/steamcheck
   ```

   Each command prints nothing, and the folder holds the program, the library
   and `steam_appid.txt`. The steps after it run in that folder; on Windows the
   program is `.\steamcheck.exe` where they say `./steamcheck`.

### Without Steam

2. Quit Steam, from its menu, not only its window. Run `./steamcheck`. A window
   titled `steamcheck` opens, filled with dark blue. It prints
   `language: ""` and `player name: ""`, then one line per button of the table
   above, such as `KeyGamepadNorth or KeyU unlocks achievement
   ACH_WIN_ONE_GAME`. Within a second it prints one warning, `storefront: the
   backend's update failed err=storefrontsteam: running without Steam:`
   followed by Steam's reason, such as `SteamAPI_InitFlat failed`, and that
   warning never again.
3. Press U. It prints `unlocking achievement ACH_WIN_ONE_GAME`, and nothing
   more: no error and no other warning.
4. Close the window. The command ends within a second.

### The overlay and real uploads

5. Start Steam and sign in. Run `./steamcheck -resetstats`, which clears the
   account's stats and achievements of Spacewar as Steam opens. The window
   opens and prints `language:` with the language Steam runs the game in as a
   tag, `"en"` for English, and `player name:` with your Steam name. It prints
   no warning. Steam's friends list shows you playing Spacewar, and within a few
   seconds Steam's overlay shows its notice in a corner of the window, telling
   you how to open the overlay, `Shift+Tab` unless you changed it.
6. Only if no notice appeared on Linux or macOS: Steam may put its overlay only
   into a program it starts. Close the window, and run it again with Steam's
   overlay preloaded. On Linux:

   ```sh
   LD_PRELOAD=~/.steam/steam/ubuntu12_64/gameoverlayrenderer.so ./steamcheck -resetstats
   ```

   On macOS:

   ```sh
   DYLD_INSERT_LIBRARIES="$HOME/Library/Application Support/Steam/Steam.AppBundle/Steam/Contents/MacOS/gameoverlayrenderer.dylib" ./steamcheck -resetstats
   ```

   The notice of step 5 appears. Record which of the two runs showed it.
7. Press Shift+Tab, or what the notice named. The overlay opens over the window.
   Press it again: the overlay closes, and the window is dark blue again.
8. Press U, or the north button of a gamepad. It prints `unlocking achievement
   ACH_WIN_ONE_GAME`, and within five seconds Steam's popup shows an
   achievement unlocked over the window.
9. Press U again. It prints the same line, and nothing more: no popup, no error
   and no warning.
10. Press S three times, or the west button. It prints `setting stat NumGames to
    1`, `2` and `3`, and no error of a stat refused and no warning of an upload
    failed.
11. Close the window. The command ends within a second. Spacewar's achievements,
    in Steam or on your Steam profile, show `ACH_WIN_ONE_GAME`'s achievement
    unlocked.

### The last upload

12. Run `./steamcheck -resetstats` again. Spacewar's achievements show the
    achievement locked again.
13. Press S, which uploads at once. Then, within five seconds, press U and close
    the window straight away. It prints `setting stat NumGames to 1` and
    `unlocking achievement ACH_WIN_ONE_GAME`, and ends within a second. The popup
    may not show, but Spacewar's achievements show the achievement unlocked: it
    went up in the last upload, as the window closed.

### The keyboard

14. Switch Steam to Big Picture mode, from its View menu, and run
    `./steamcheck`. Press K, or the right shoulder button. It prints `keyboard
    shown`, and Steam's keyboard opens over the window, below the strip at its
    top. Outside Big Picture mode and a Steam Deck it prints `no keyboard
    shown: Steam shows one on a Steam Deck and in Big Picture mode` instead,
    which is right there.
15. Type a few letters on Steam's keyboard, U and S among them. Each prints
    `typed` with the letter, such as `typed 'u'`, and neither unlocks nor sets
    anything.
16. Press Escape, or the left shoulder button. It prints `keyboard hidden`, and
    Steam's keyboard closes if it was still open. U unlocks again, printing
    `unlocking achievement ACH_WIN_ONE_GAME`.
17. Close the window, and leave Big Picture mode.

### The store page and a web page

18. With Steam running, run `./steamcheck` and wait for the overlay's notice of
    step 5, preloading it as step 6 did if that run needed it. Press P, or the
    right trigger. It prints `store page shown`, and Steam's overlay opens over
    the window on Portal 2's store page. Press Shift+Tab to close it. Press O,
    or the left trigger. It prints `web page opened`, and Steam's overlay opens
    over the window on Steam's page about its overlay. Press Shift+Tab to close
    it.
19. Close the window. In Steam's settings, under In Game, turn off the Steam
    overlay while in-game. Run `./steamcheck` and press P. It prints `store
    page shown`, and Steam's own window comes forward on Portal 2's store page,
    since the game asked the system to open its `steam://` link. Press O. It
    prints `web page opened`, and the system's browser opens on Steam's page
    about its overlay. Close the window, and turn the overlay back on.
20. Quit Steam, from its menu. Run `./steamcheck` and press P. It prints `store
    page shown`, and Steam starts on Portal 2's store page. Press O. It prints
    `web page opened`, and the system's browser opens on the same page as in
    step 19. Close the window.

### The relaunch

21. With Steam running, move `steam_appid.txt` out of the folder, and run
    `./steamcheck`. It ends at once, prints nothing of its own and opens no
    window, and its exit status is 0: `echo $?` prints `0`, or
    `$LASTEXITCODE` in PowerShell. Steam starts Spacewar itself, or offers to
    install it first. Quit Spacewar, and move `steam_appid.txt` back.
