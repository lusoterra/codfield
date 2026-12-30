# References and credits

This is a fan project without any tie to the makers of God Field, Guuji and
Ami, the official app, or godfield.net. See the README for the fan-project
notice.

## God Field (official game)

- Website: <https://godfield.net>
- Official game content: names, artwork, sounds, music and translations by
  Guuji, Ami and their contributors.
- The official server is used by this client only for Training against bots
  (anonymous Firebase sign-in, Cloud Function actions, and Firestore document
  polling). No official server code or private data is included here.

## Dogfield (custom server and browser client)

- Repository: <https://github.com/God-Field/Dogfield>
- TypeScript reimplementation of the official browser client with a local and
  custom game server.
- This project uses Dogfield as its main reference for:
  - the custom server HTTP/SSE API (`/api/auth`, `/api/functions/<action>`,
    `/api/doc`, `/api/watch`) and its bearer accounts;
  - the `/mods.json` data-only mod format and room `setup` documents (added
    cards, categories, elements, curses, guardians, modes, rules, patches,
    hidden cards and locales);
  - game rules and validation, battle state wire format and event playback
    timing;
  - the browser UI layout, CSS and artwork, including the 1080x720 desktop
    stage and the page-green letterbox background;
  - the public game assets copied into `assets/` (images, audio, translations
    and fonts).
- The Dogfield repository itself is not part of this project and is not
  committed here.

## God Field 3DS

- Repository: <https://github.com/God-Field/Dogfield-3ds>
- Native Nintendo 3DS client for godfield.net and Dogfield servers.
- Used as a reference for the structure of a native fan client, supporting
  both the official server and Dogfield, handling data-only mods, and covering
  the same game modes and the Bible.

## God Field PS Vita

- Repository: <https://github.com/God-Field/Dogfield-vita>
- Native PS Vita client for godfield.net and Dogfield servers.
- Used as a reference for official server support: anonymous Firebase
  sign-in/token refresh, Cloud Function requests, Firestore document
  decoding and polling, and the browser headers used for sign-in. This client
  uses that support only for Training against bots.

### Official server handling and anti-bot behaviour

Both console clients authenticate exactly like the web client: one
anonymous Firebase account (`accounts:signUp` with `returnSecureToken`
and the browser header set including the `X-Browser-Validation` token
and the `X-Firebase-Client` heartbeat payload), persisted as a refresh
token and reused forever; a new account is created only when a refresh
is refused with 400/401/403. Cloud Function calls and Firestore reads
carry the bearer id token, refresh once on 401, and otherwise send no
browser headers. This client's Firebase constants and headers are
byte-identical to the Vita client's, and its account creation is the
same single anonymous sign-up — it presents exactly like a web client,
with no extra accounts made.

Those clients also implement the real-player flows this client does not
yet have: Royal Duel matchmaking (create queue room, watch it until
paired, rating/record display), private-room lobbies (entries, teams,
shuffle, start, kick) and room chat, plus tournaments. The room-watch
and battle plumbing here already matches that protocol (the same room
documents, setup handling and `submit-command` flow); what remains for
real-player support is the queue/lobby/chat screens and account
deletion parity is already done. Training against bots stays the
default on the official server until that lands.
- Both the 3DS and Vita projects state that they are fan projects without any
  tie to the makers of God Field. Their README credits and license notices
  were the model for this project's README notice.

## Dogfield mods

- Repository: <https://github.com/God-Field/Dogfield-mods>
- Community mods for Dogfield servers.
- Data mods (cards, modes, rules, texts, colors) are supported through the
  server's `/mods.json` and room `setup`, refreshed live on ETag change.
  Each mod's `style.css` is streamed in the server's `/main.js` bundle and
  its `:root` variables applied to the native palette; mod images are
  fetched from the server. Client-code mods (`client.tsx`) are extracted
  from that bundle and executed in an embedded SpiderMonkey against a
  native implementation of the web `mods/api` surface (screens, Bible
  pages, battle event handlers, room/bar buttons, `after` additions and
  `wrap` replacements at the Matching/FighterRow sites, dialogs and
  sound overrides work this way; `wrap` replacements hook the Matching,
  FighterRow, Lobby, BattlePage, ResultAction and Shell sites). The known
  interface mods also have native reimplementations as fallback when no
  bundle is available.

## Libraries and tools

- SDL3, Vulkan, glslc, FreeType, HarfBuzz, fontconfig, libwebp, libcurl,
  Cairo, librsvg, nlohmann/json, miniaudio, stb_image and stb_image_write.
- See each upstream project for the license text of the libraries used.

## Documentation

- [README](../README.md): build, run, configuration, features and remaining
  gaps.
- [config.example.json](config.example.json): example configuration with a
  placeholder local server URL.
