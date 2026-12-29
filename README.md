# God Field native client

A from-scratch C++ reimplementation of the God Field browser client. It talks to a custom
Dogfield-compatible server over its HTTP/SSE API and draws the game with a custom Vulkan
renderer (SDL3 + FreeType/HarfBuzz/fontconfig + libwebp + librsvg).

Linux only for now. The desktop browser layout is used: the 1080x720 game frame is
letterboxed and centered on the page-green background, exactly like the website.

## Build

Arch packages:

```sh
sudo pacman -S --needed cmake ninja sdl3 vulkan-headers vulkan-icd-loader glslc \
  freetype2 harfbuzz fontconfig libwebp libcurl cairo librsvg nlohmann-json
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build
```

Then run `./build/godfield`. Assets are read from `assets/` next to the source tree
(or `--assets DIR`, or `$GODFIELD_ASSETS`).

## Servers

The official godfield.net server is built in and works for Training against bots (anonymous
Firebase sign-in, Firestore document polling and Cloud Function calls). Only Training is used
there on purpose; other modes are not wired up yet. Add custom Dogfield servers in the Server
dialog on the Home/Settings screen, or edit the XDG config file:

`$XDG_CONFIG_HOME/godfield-native/config.json` (usually
`~/.config/godfield-native/config.json`):

```json
{
  "servers": [
    {"id": "my-server", "name": "My server", "url": "http://127.0.0.1:8787"}
  ],
  "selectedServer": "my-server",
  "userName": "Prophet",
  "volume": 50
}
```

Accounts are created anonymously through `POST /api/auth`; the bearer token is kept per
server in `$XDG_DATA_HOME/godfield-native/identities.json` (mode 0600). Nothing about a
private server is compiled into the binary.

Command line: `--server URL` forces a server for this run (`official` or a URL), `--name NAME`,
`--lang CODE`, `--auto-enter`, `--start-training` (connect, create a training room and start a
battle against bots), `--training-players N`, `--autoplay` (plays training turns automatically,
useful for tests), `--screenshot FILE --frames N` for capture tests.

## What works

- Local custom server: anonymous auth, `/mods.json` (data-only mods: added cards, modes,
  rules, locales), user counts, rooms and SSE watches with `reopen` handling.
- Official server: anonymous Firebase auth with refresh tokens, Cloud Function actions and
  Firestore polling; Training against bots only.
- Home, mode menu, training room (trainee count and Apocalypse pickers), settings,
  language selection, server list, volume control, interface-mod toggles.
- Training battles against server bots: dealing, event playback with the original timing,
  card selection and combinations, targeting, commands, miracles, exchanges, offer
  prompts, damage/stat/curse/guardian effects with sounds, defeat/victory and reset.
- Bible / reference overlay: elements and curses explanations, item catalogs grouped like
  the original with hover previews, gift/appearance rates and notes.
- Home, mode menu, training room, settings, language picker, server selector, Bible,
  volume control, interface-mod toggles and all 10 bundled game languages.
- Data-only mods: cards, card patches, hidden cards, added modes, rules, texts and colors
  from `/mods.json` and the room `setup`; client-code mods (`client.tsx`) are not run.

## Not yet

- Official server modes other than Training.
- Private rooms, lobbies, duel matchmaking, chat, records.
- Some rarer animations/effects (darkness/fog clip transitions, exact CSS easing) and
  roster curse/guardian tooltips.
- Touch/phone layouts.

## Assets

Art, audio and translations under `assets/` were copied from the Dogfield project for
compatibility testing; they belong to their original authors.
