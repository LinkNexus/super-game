# Super Game

A Space Invaders-style shooter written in C++23, playable in the browser at
**[supergame.levynkeneng.dev](https://supergame.levynkeneng.dev)**, in 2D or as a 3D on-rails
corridor shooter.

One deterministic simulation runs unchanged in three places: a headless game server, the native
raylib client, and the browser through WebAssembly. Local and online play use the same rules,
and the server is the authority online.

## Features

- **Two worlds.** *Flat* is the classic top-down 2D field. *Rail* is a 3D corridor seen from
  behind the ship, rendered with raw WebGPU, with ship models and a starfield.
- **Coop**, 1-4 players, against waves of enemies and a boss whose attacks scale with the
  player count.
- **PvP**, 1v1 or 2v2, teams facing each other.
- **Local and online.** Two players can share one machine (split screen on Rail); online play
  goes through a WebSocket server with lobbies, per-player ready and team switching, over JSON
  or MessagePack.
- **Mobile**, with touch controls in landscape.

## Controls

| | Player 1 | Player 2 (same machine) |
|---|---|---|
| Move | Arrow keys | W A S D |
| Shoot | Space | J |

On a touch screen, on-screen controls replace the keyboard.

## Layout

| Folder | What it holds |
|---|---|
| `shared/` | The simulation: entities, the Flat and Rail worlds, Coop and PvP rules, and the wire format. No engine, no I/O. |
| `server/` | The headless game server (µWebSockets): matchmaking, lobbies, and the authoritative sim per game. |
| `client/` | The native raylib client (Flat), local or online. |
| `web/` | The browser client: `wasm/` binds the sim through Embind, `frontend/` is TypeScript + Vite with a canvas 2D renderer for Flat and a WebGPU one for Rail. |

`ROADMAP.md` tracks the work phase by phase. The project started as a course project at HTW
Berlin and continued past it as a learning project.

## Requirements

- CMake ≥ 3.25
- Ninja (`winget install Ninja-build.Ninja` on Windows)
- A C++23 compiler (MSVC / Clang on Windows, GCC/Clang on Linux)

## First-time setup

```bash
git clone git@github.com:LinkNexus/super-game.git
cd super-game
git submodule update --init vendor/raylib vendor/uWebSockets vendor/ixwebsocket vendor/mbedtls vendor/mathlib vendor/testing-cpp
git -C vendor/uWebSockets submodule update --init uSockets
git -C vendor/mbedtls submodule update --init framework
```

Do **not** use `--recurse-submodules` / `--recursive` here: `uWebSockets` and `uSockets`
bundle their own submodules for SSL, HTTP/3, and fuzz-testing (BoringSSL, lsquic, a fuzzing
corpus) that together are over 1 GB and that this project doesn't use — the server runs
plain `ws://` with no compression. The commands above fetch only `uSockets` and mbedTLS's
`framework` submodule (needed just to configure mbedTLS, even though we don't build its
tests), which is all the build needs.

## Build & run

```bash
make                    # everything, Debug
make BUILD=release      # everything, Release
```

Each module also builds on its own, into its own `build/<preset>` tree, so
switching between them never reconfigures another one's cache:

```bash
make client             # just the raylib client   (no server, no tests)
make server             # just the headless server (no raylib)
make tests              # just the two test suites (no raylib, no uWebSockets)

make server BUILD=release
make run-client         # builds, then runs against ws://localhost:9001
make run-server
```

`make help` lists the targets. Every target is a thin wrapper over a CMake
preset of the same name (`client`, `client-release`, `server`,
`server-release`, `tests`), so the equivalent without `make` is:

```bash
cmake --preset server-release
cmake --build --preset server-release
./build/server-release/bin/supergame-server
```

`cmake --list-presets` shows all of them. Which modules a preset builds is
controlled by the `BUILD_CLIENT` / `BUILD_SERVER` / `BUILD_TESTS` options, so
any other combination works too:

```bash
cmake -S . -B build/mine -G Ninja -DBUILD_CLIENT=OFF -DBUILD_TESTS=OFF
```

## Web

The browser version lives in `web/`: `web/wasm/` compiles `shared/` to WebAssembly
(Emscripten) and `web/frontend/` is a TypeScript + Vite app. Both need Emscripten and
node, which the repo's nix flake provides; the only submodules needed are `vendor/mathlib` and
`vendor/testing-cpp` (the test harness, for `make test-web`).

```bash
nix develop .#web       # then, inside that shell:
make web-dev            # build the wasm module, then the Vite dev server on :5173
make web-dist           # type-check + production bundle in web/frontend/dist
make test-web           # shared/ suite + the WebSim binding test, under node
```

The frontend imports the module from `build/web/bin` (the `web` CMake preset's output),
so the wasm must be built before `npm run dev`/`npm run build`; the make targets do that.

## Tests

```bash
make test
```

That configures and builds a headless `tests` preset (no raylib, no client, and with
`BUILD_SERVER=OFF` no uWebSockets either - so the only submodules it needs are `vendor/mathlib`
and `vendor/testing-cpp`, the test harness) and runs both
suites through CTest — the simulation in `shared/tests/` and the server's matchmaking,
rosters and broadcast loop in `server/tests/`. Neither needs a graphics stack or a listening
port, so this also works on Windows, where the server *executable* isn't buildable.

Without `make`, or to run a single suite:

```bash
cmake --preset tests && cmake --build --preset tests
ctest --preset tests                      # both suites
./build/tests/bin/supergame-shared-tests  # one suite, per-case output
./build/tests/bin/supergame-server-tests
```

`make test-debug` runs the same suites against an existing full `build/debug` tree instead
of a second build directory.

## License

MIT, see `LICENSE`.
