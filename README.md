# tile-project

A small SDL2 tile-world sandbox: procedurally generated biomes, terrains,
objects and wandering mobs, with a camera you can walk around, zoom, and dive
between depth levels.

## Build

Dependencies (Debian/Ubuntu):

```sh
sudo apt install libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libjsoncpp-dev
```

Then:

```sh
make          # build (bin/game)
make run      # build and play
make smoke    # headless self-check (no display needed)
make clean
```

The build uses pkg-config for SDL2/SDL2_image/SDL2_ttf/jsoncpp flags, tracks
header dependencies, and builds cleanly with `make -j`.

## Run

Run from the repository root — the game loads `tilemap.config.json` and the
`assets/` directory by relative path:

```sh
./bin/game
```

### Controls

| Key | Action |
|---|---|
| Arrow keys | Move (hold to repeat) |
| `Ctrl` + `Esc` | Quit |
| `Esc` | Close UI windows |
| `Q` / `W` | Sink / rise one depth level |
| `O` / `P` | Zoom in / out |
| `Space` | Log debug info about the current tile |

## Layout

```
src/main.cc      entry point
src/game.*       main loop, input dispatch, chunk scheduling
src/config.*     tilemap.config.json parsing + validation
src/world.*      world storage, chunk generation, mob simulation
src/render.*     SDL resources (RAII) + all drawing
src/input.*      keyboard state + movement repeat
src/types.h      shared data types
src/util.h       Rect / Rng / clock helpers
AUDIT.md         what changed in the December 2026 restructure, and why
```

See [AUDIT.md](AUDIT.md) for the history of the project's layout churn and
the full list of bugs fixed during the restructure.
