# God Field native client (fan project)

A from-scratch native C++ client for God Field. It connects to custom
Dogfield-compatible servers and, for Training against bots only, to the
official [godfield.net](https://godfield.net) server. It draws the game with a
custom Vulkan renderer on SDL3 and reproduces the browser client's 1080x720
letterboxed desktop layout.

> **Fan project notice:** this is an unofficial fan project. It is not
> affiliated with, associated with, sponsored or endorsed by the creators or
> rights holders of God Field (Guuji and Ami), the official app, or
> godfield.net. "God Field" and all game artwork, sounds, texts and
> translations belong to their respective authors.

Linux is the only supported platform for now. The desktop browser layout is
used on purpose: the game frame is centered and scaled down when needed rather
than filling the window. The client makes no network connections on first
launch: it stays completely offline until you select godfield.net or a custom
server in the Server menu.

## Features

- **Custom Dogfield servers:** anonymous bearer accounts, `/api/functions`
  actions, `/api/doc` reads and `/api/watch` SSE subscriptions with `reopen`
  handling. Server selector with add/remove, per-server saved identities.
- **Official server:** anonymous Firebase sign-in with token refresh, Cloud
  Function calls and Firestore document polling. Only Training against bots is
  used on the official server.
- **Mods, streamed from the server:** `/mods.json` is read for added cards,
  categories, elements, curses, guardians, modes, abilities, rules, patches,
  hidden cards and localizations; room `setup` documents are applied and
  switch card data, rules and texts per room. The ETag is tracked and mods
  refresh live when the server changes them. Each mod's `style.css` is
  streamed inside the server's web bundle (`/main.js`) and its `:root` theme
  variables are applied generically (so theme mods work without a native
  port), and mod images are fetched from the server on demand. Settings
  carries the per-player mod switches with their settings, plus the
  menu-modes toggles, and Training has its Mods button with the choice
  remembered like the web client.
- **Client mods run natively:** the compiled `client.tsx` segments of that
  same bundle are extracted and executed in an embedded SpiderMonkey
  against a native implementation of the web `mods/api` surface
  (`modTools` with actions/queries/playerData over the same server
  functions, signals/hooks with reactive effects, the jsx runtime, host
  components, timers and document subscriptions). Mod screens route to a
  native ModScreen (mode screens and `modTools.open`), Bible pages render
  in the Bible, room/bar buttons draw at their native sites, battle event
  handlers wrap the originals with their pictures, `after` view additions
  hook into native draw sites (e.g. storm's Call button), dialogs render
  through a generic native dialog (TextForm included), and sound overrides
  are honored. A mod whose segment fails to load is skipped without
  breaking the game. `wrap` replacements hook the Matching, FighterRow,
  Lobby, BattlePage, ResultAction and Shell sites (the native component
  is passed as Original and drawn in place); the generic vnode layout
  understands flex rows, wrapping rows and grids. The known interface
  mods also have polished native reimplementations as fallback when
  no bundle is available.
- **Screens:** Home, mode menu, Training room (trainee count and Apocalypse
  pickers), Settings (language, interface mods, volume, servers), the
  Bible/reference overlay, and the server dialog.
- **Real-player modes:** Royal Duel matchmaking queue with rating and
  ranking, private rooms with lobby (entries, teams, shuffle, lock,
  kick, room mods and Apocalypse picks) and room chat - on both the
  official and custom servers.
- **Replays:** finished battles can be saved to replay files, browsed,
  played back and deleted from the Replays page; external replay files
  can be opened too, including the web client's export format
  (`--replay FILE` opens one directly).
- **Battles:** event playback with the original timing and sounds, card
  selection and combinations, targeting, commands, miracles, exchange
  controls, offer prompts, curse/disease/guardian/stat/damage effects, victory
  and draw screens, and Finish Battle/reset, against server bots.
- **Bible:** elements and curses explanations, item catalogs grouped like the
  original, hover card previews, gift/appearance rates and notes.
- **Localization:** all 10 original languages bundled from the game assets
  (English, Spanish, French, Japanese, Korean, Portuguese, Russian, Turkish,
  Simplified and Traditional Chinese), plus European Portuguese (`pt-PT`)
  adapted from the Portuguese texts.
- **XDG config:** settings live in `$XDG_CONFIG_HOME/godfield-native/` and
  accounts in `$XDG_DATA_HOME/godfield-native/identities.json`. No server URL
  or IP is compiled into the client.
- **Assets:** images, audio, translations and fonts are copied from Dogfield
  into `assets/` for compatibility (see the license note on assets).

## Build (Linux)

Arch packages:

```sh
sudo pacman -S --needed cmake ninja sdl3 vulkan-headers vulkan-icd-loader glslc \
  freetype2 harfbuzz fontconfig libwebp libcurl cairo librsvg nlohmann-json
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build
```

Start the client with `./build/godfield`. Assets are found next to the source
tree in `assets/`; pass `--assets DIR` or set `$GODFIELD_ASSETS` to override.

## Run and configure

Select a server with the **Server** button on the Home screen (also reachable
from Settings > Servers). The official server is built in. Add custom servers
with the name/URL form or edit the XDG config file:

`$XDG_CONFIG_HOME/godfield-native/config.json` (usually
`~/.config/godfield-native/config.json`):

```json
{
  "servers": [
    {"id": "my-server", "name": "My server", "url": "http://127.0.0.1:8787"}
  ],
  "selectedServer": "my-server",
  "userName": "Prophet",
  "language": "en",
  "volume": 50
}
```

A minimal example is in [docs/config.example.json](docs/config.example.json).
Anonymous account tokens are stored per server in
`$XDG_DATA_HOME/godfield-native/identities.json` with mode 0600.

Command line options:

| Option | Purpose |
| --- | --- |
| `--server URL` | Force a server for this run (`official` or a URL) |
| `--name NAME` | Set the player name for this run |
| `--lang CODE` | Force a language (`en`, `ja`, `zh-hans`, ...) |
| `--auto-enter` | Submit the configured name on startup and open the menu |
| `--start-training` | Create a Training room and start a battle against bots |
| `--training-players N` | Number of trainees for `--start-training` (2 to 9) |
| `--autoplay` | Automatically play Training turns (useful for tests) |
| `--assets DIR` | Use another asset directory |
| `--screenshot FILE --frames N` | Render N frames and save the last one as PNG |

## Not yet implemented

- Tournament (cup) ready/rematch flow beyond the generic queue screen.
- Touch/phone layouts.
- Some rare animations/effects (darkness/fog clip transitions, exact CSS
  easing) and roster curse/guardian tooltips.

## References and credits

This client follows the work of the God Field fan community:

- [Dogfield](https://github.com/God-Field/Dogfield): custom server, browser
  client, game rules, protocol, UI reference and the source of the public game
  assets copied into `assets/`.
- [God Field 3DS](https://github.com/God-Field/Dogfield-3ds): native 3DS fan
  client for godfield.net and Dogfield servers.
- [God Field PS Vita](https://github.com/God-Field/Dogfield-vita): native Vita
  fan client, used as the reference for official-server support.
- [Dogfield-mods](https://github.com/God-Field/Dogfield-mods): community
  data-only mods compatible with the mod format supported here.

Details are in [docs/REFERENCES.md](docs/REFERENCES.md).

## License

No license is granted for this project at this time; all rights reserved.
The Dogfield reference implementation this client follows is not licensed
yet, so licensing terms will be revisited once that is settled. The files
under `assets/` belong to their original authors and are included only for
compatibility use.
