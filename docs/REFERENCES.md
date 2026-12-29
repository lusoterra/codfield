# References and credits

This is a fan project without any tie to the makers of God Field, Guuji and
Ami, the official app, or godfield.net. See [LICENSE](../LICENSE) for the
license and the fan-project notice.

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
- Both the 3DS and Vita projects state that they are fan projects without any
  tie to the makers of God Field. Their README credits and license notices
  were the model for this project's [LICENSE](../LICENSE) and README notice.

## Dogfield mods

- Repository: <https://github.com/God-Field/Dogfield-mods>
- Community data-only mods for Dogfield servers.
- Data mods (cards, modes, rules, texts, colors) are supported through the
  server's `/mods.json` and room `setup`. Client-code mods (`client.tsx`) are
  not executed by this native client.

## Libraries and tools

- SDL3, Vulkan, glslc, FreeType, HarfBuzz, fontconfig, libwebp, libcurl,
  Cairo, librsvg, nlohmann/json, miniaudio, stb_image and stb_image_write.
- License notes for the bundled and linked components are in
  [LICENSE](../LICENSE); see each upstream project for the full license text.

## Documentation

- [README](../README.md): build, run, configuration, features and remaining
  gaps.
- [config.example.json](config.example.json): example configuration with a
  placeholder local server URL.
