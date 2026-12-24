# The storefront example

A game sold on Steam, as Valve's public test app, 480, which Steam calls Spacewar. Its buttons unlock an achievement, set a stat, open a link and open a store page. It has a text field, and shows the player's name and language. `main.c` opens with what to look for.

It runs without Steam too: `zig build run-storefront`, from cog's root. The log then has one warning, `the game runs without Steam`, and why.

Steam's own library is not here, since Valve's licence keeps it out of a public repository. The steps below add it. A game of your own takes the same steps, with its own app id, and a folder and a project's root of its own.

## Adding Steam's library

1. Sign in to [Valve's partner site](https://partner.steamgames.com/downloads/list) with a Steamworks account.
2. Download the **Steamworks SDK 1.65**, no other version: cog's plugin asks the library for 1.65's functions, and runs without Steam where one is missing. Downloading it accepts Valve's licence.
3. Unpack it. The libraries are in its folder `sdk/redistributable_bin/`.
4. Make the folder `plugin-files/` beside this README. In it, make the folder of each system you want, and copy that system's file into it:

   | The game's target | Copy, from `redistributable_bin/` | Into, here |
   |---|---|---|
   | Windows x86_64 | `win64/steam_api64.dll` | `plugin-files/windows-x86_64/lib/` |
   | Linux x86_64, the Steam Deck too | `linux64/libsteam_api.so` | `plugin-files/linux-x86_64/lib/` |
   | Linux arm64 | `linuxarm64/libsteam_api.so` | `plugin-files/linux-aarch64/lib/` |
   | macOS | `osx/libsteam_api.dylib` | `plugin-files/macos-aarch64/lib/` |

   Windows arm64 has no library, and the game runs there without Steam. The web, iOS and Android need none: the plugin does nothing there.
5. Run `git status`. `plugin-files/` should not be in it, since cog's `.gitignore` names it. In a game of your own, add the folder to your `.gitignore` first. Valve's licence lets you ship the library with your game, not publish it in a repository.

## The code

`main()` registers the folder, then Steam's plugin, both after the builtins:

```c
cog_plugin_register_builtins();
cog_decoder_register_builtins();
cog_plugin_register_files("plugin-files");
cog_storefront_steam_register(480);
```

The folder comes before the plugin, since the plugin loads the library and opens Steam inside its call. The path is relative to the folder the game is started in, its project's root. For this example that is `examples/storefront/`, where `zig build run-storefront` starts it.

## Running it with Steam

1. Start Steam and sign in.
2. Make the file `steam_appid.txt` beside this README, holding `480` alone. Git ignores it. It keeps Steam from starting its own copy of the game in place of yours. Never ship it.
3. From cog's root, run `zig build run-storefront`. A window opens, titled `cog: storefront`.
4. See that it worked:
   - the log has no `the game runs without Steam`;
   - the window shows your Steam name after `Player:`;
   - your Steam friends see you playing Spacewar.
5. Look for Steam's notice in a corner of the window, within some seconds. It says how to open the overlay. On Linux and macOS it may not come: there Steam puts its overlay only into a game it starts itself. The next part does that.

If the log has the warning, it says why. `could not be loaded`: the line before it names each path that was tried. `it is not SDK 1.65's`: the library is another version's. `Steam is not running`: start Steam.

## Bundling it

`cogtool bundle` takes the same folder with `--plugin-files`, and puts the library where the game finds it. For Linux:

1. From cog's root, build `cogtool`, the example and cog's zip, and unpack the zip:

   ```sh
   zig build
   zig build examples zip -Dtarget=x86_64-linux-gnu -Doptimize=ReleaseFast
   unzip -o -q zig-out/cog-*-linux-x86_64-release.zip -d zig-out/cog-linux
   ```

2. Bundle it, from this folder, so that the path is the one in the code:

   ```sh
   cd examples/storefront
   ../../zig-out/bin/cogtool bundle linux --name storefront --out ../../zig-out/storefront-linux \
     --cog ../../zig-out/cog-linux --plugin-files plugin-files \
     ../../zig-out/examples/storefront/storefront
   ```

   `zig-out/storefront-linux/` should hold `storefront` and, beside it, `libsteam_api.so`. Where the library is missing, `cogtool` stops and names the file and its folder.

For Windows the target is `x86_64-windows-gnu`, the platform `windows` and the program `storefront.exe`. Building the zip needs `zip` and `unzip`, which Windows may lack, so make that bundle on Linux or a Mac and copy its folder over. For macOS they are `aarch64-macos`, `macos` and `storefront`, with `--id com.example.storefront --version 0.1.0` added, and the library goes into `storefront.app/Contents/Frameworks`.

## Starting it from Steam

Steam's overlay goes into what Steam starts, so the bundle takes Spacewar's place:

1. Open `steam://install/480` in a browser, and install Spacewar.
2. In Steam's library, open Spacewar's Properties, then General, then Launch Options, and write the bundle's full path there:
   - Windows: `"C:\path\to\storefront.exe" %command%`
   - Linux: `/path/to/storefront # %command%`
   - macOS: `/path/to/storefront.app/Contents/MacOS/storefront %command%`
3. Press Play. The example's window opens, and Steam's notice shows in a corner of it.
4. Clear the Launch Options once done.

What to press then, and what should appear, is in the [Steam section of cog's checklist](../../docs/checklist.md#steam).
