# AUDIT — restructure and modernization of tile-project

*December 2026, branch `restructure/modernize`*

This document explains what was wrong with the project as it stood, what was
done about it, and how to verify the result. It is written to be read top to
bottom by a human, not parsed by a machine.

## 1. The situation before this work

The repository contained two parallel versions of the same game, and neither
was in good shape:

- **`megamain.cc`** — a single 2,858-line file containing the entire engine:
  types, config parsing, world generation, rendering, input, UI and the main
  loop. It was the only version that actually ran, but it leaned on global
  service-locator state (`engine::controller<T>` template variables), raw
  pointers, and a scattering of threads that raced each other. It was the
  product of a deliberate "reverse refactor into single file" (see git history:
  commit `279781b`), which had been a reasonable escape hatch at the time.

- **`src/` + `include/`** — the old "decomposed" layout: fifteen translation
  units and thirty headers spread across nested directories
  (`include/engine/graphics/`, `include/map/chunk/`, …). This was the version
  the Makefile claimed to build, but it had rotted: the Makefile passed
  clang-only flags (`-stdlib=libc++`) to g++, no header dependency tracking
  existed (so touching any header recompiled everything), and the tree had not
  been touched since the monolith was created. It no longer built at all.

The complaint that motivated this work — "things had become too decomposed and
it was taking forever to build" — was accurate in both directions: the
decomposed tree was too fine-grained *and* its build was slow and broken,
while the monolith that survived was too coarse-grained and carried a pile of
latent bugs.

## 2. What was done

### 2.1 One clean implementation, moderately decomposed

Both old versions were deleted (commit `38e9364`; the original monolith remains
recoverable at commit `7a2d854`). The game was reimplemented from scratch on
top of the monolith's *behavior* — same config schema, same assets, same
controls, same world-generation ideas — organized into six translation units
plus three header-only support files, all flat in `src/`:

| File | Responsibility |
|---|---|
| `src/main.cc` | Entry point; catches fatal errors and turns them into exit codes. |
| `src/game.h/.cc` | The `Game` class: owns everything, parses options, runs the main loop, dispatches keys, decides when to generate chunks. |
| `src/config.h/.cc` | Parses and validates `tilemap.config.json` (jsoncpp), with strict errors and non-fatal warnings. |
| `src/world.h/.cc` | World storage (terrain / objects / mobs per depth level), the chunk generator, passability queries, and mob simulation. |
| `src/render.h/.cc` | All SDL resources (window, renderer, sprite-sheet texture, font) behind RAII handles, plus all drawing including the UI windows. |
| `src/input.h/.cc` | Keyboard-state polling and movement repeat timing. |
| `src/types.h` | Shared data types: grid points, direction bitmasks, sprite descriptors, the config-driven type structs, UI windows, camera. |
| `src/util.h` | Header-only helpers: `Rect`, `Rng` (single random source). |

Six source files is a deliberate middle ground: fine enough that each module
has one job and can be compiled and reasoned about independently, coarse
enough that there is no header spaghetti and a full build takes seconds.

### 2.2 The build

The Makefile was rewritten around three things:

- **pkg-config** for include and link flags (`sdl2 SDL2_image SDL2_ttf
  jsoncpp`) instead of hardcoded paths and clang-only flags, with an
  explicit `make`-time error naming the packages to install if any is
  missing;
- **header dependency tracking** (`-MMD -MP`): touching `types.h` now
  recompiles exactly the six files that include it, and a no-change build is
  a 2 ms no-op;
- **C++23** (`-std=c++23`), `-O2`, `-Wall -Wextra`, parallel-safe (`make -j`).
  The project's flags are unconditional (a user-supplied `CXXFLAGS` cannot
  silently drop `-std=c++23`); extra flags go through `EXTRA_CXXFLAGS`.
  Object and dependency files live under `build/`, and `.DELETE_ON_ERROR`
  removes the binary if a recipe fails, so a broken link can never leave a
  stale `bin/game` that looks up to date.

Measured on this machine: a clean parallel build takes ~7 seconds; world
generation for the starting chunk (130×130 tiles × 2 depth levels) takes
~0.05 seconds single-threaded. The old generator's slowness came from doing a
mutex-guarded "range report" scan per tile from worker threads; direct map
lookups on one thread are both faster and correct.

### 2.3 Review round

After the first working version was committed for review, a line-by-line
pass over the new sources (checked against the original monolith's behavior)
found thirteen issues — none fatal, all real. All were fixed:

- **Mobs could be overdrawn while gliding.** Mobs are drawn on their
  destination tile, offset toward the tile they came from. Rendering in
  row-major order meant a mob moving left or up was painted over by its
  destination tile, which comes later in the scan — so left/up-moving slimes
  looked clipped while right/down-moving ones looked smooth. Drawing is now
  two-pass: terrain and objects first, all mobs on top.
- **Mob speed depended on walk direction.** The simulation scanned view
  *cells*; a mob that stepped right or down landed on a cell visited later
  in the same frame and got that frame's delta-time added twice, making
  right/down-moving mobs slightly faster. The simulation now iterates the
  flat mob list, so every mob gets exactly one update per frame.
- **The player marker drifted off the player.** The viewport kept a two-tile
  margin from the pixel-scroll era; with instant tile steps the black center
  marker no longer sat on the camera tile. The margin is gone, and the
  marker position is computed from the same grid fraction as the view.
- **Extreme zoom-out could black out the map edges.** A `gameSize`-wide
  generated chunk does not cover a viewport wider than ~1000 px at the
  smallest tile size; the uncovered edge stayed black forever and
  re-triggered generation on every step. Chunks are now sized to cover the
  current view.
- **Config validation gaps.** An empty `terrains` array passed loading and
  then hit undefined behavior in the random-range helper during generation
  (both the helper and the loader now guard it); oversized integers were
  silently truncated (now rejected with a clear message); an absurd
  `maxDepth` would hang the loader (capped at 64); a missing `sprite` key
  produced a misleading "wrong shape" error instead of "missing"; and mobs
  were the only registry without a duplicate-name check.
- **Housekeeping.** Per-frame UI text re-rendering is now cached per string
  (textures live and die with the renderer); dead helpers (`Rect::empty`,
  `Rect::translated`, an unused clock, an unused RNG accessor, an unused
  sprite-list getter) were removed; two unused includes were dropped from
  `types.h`.

## 3. Bugs found and fixed

The old code was full of real defects. In plain language:

**Crashes and undefined behavior**

- `SimulatedObject::initSimulation()` stored the address of a *local* `Timer`
  in a map — a dangling pointer the moment the constructor returned.
- The mob rendering loop did `if (!isPassable(...)) continue;` without
  advancing its iterator — an infinite loop whenever a mob stood on an
  impassable tile.
- `renderCopyMobObject` declared `int o_x, o_y = 0;` — only `o_y` was
  initialized, so animated mobs could be drawn at garbage offsets.
- Several generation passes dereferenced `map::find()` results (and their
  four-neighbours) without checking for `end()` — undefined behavior at chunk
  borders.
- `Rect::getRects()` subdivided by a hardcoded 25 and stepped the loop by the
  quotient: any rectangle narrower than 25 produced a zero step and an
  infinite loop. `Rect::multiprocess()` dereferenced a null pointer in its
  own null check (dead code, now gone).
- The zoom keys (`O`/`P`) halved/doubled the tile size with no bound: press
  `P` enough times and the view math divides by zero. Tile size is now
  clamped to [8, 256].
- Key auto-repeat was not ignored, so holding `Q`/`W`/`O`/`P` fired their
  actions dozens of times per second. Repeat events are now dropped.

**Threads that raced**

- The generator, the renderer and the input handler each spawned threads that
  wrote into the same `std::map`s with inconsistent locking; detached threads
  outlived the frames that created them; `std::rand()` was called from
  multiple threads. Any of these could corrupt the maps or crash the game.
  The rewrite is **single-threaded**: one main loop, one random source. The
  work it does is fast enough that threading was never earning its keep.
- Holding an arrow key entered a busy `while` loop that spawned a *thread per
  iteration* — holding a key for a second could explode into thousands of
  threads. Movement is now edge-triggered on keypress with a 140 ms repeat
  interval while held.
- The event loop polled a single event per tick and passed a possibly
  uninitialized `SDL_Event` to handlers when the queue was empty. The queue is
  now drained fully every frame.

**Leaks**

- Camera scrolling read the framebuffer back into a fresh `SDL_Surface` and a
  fresh `SDL_Texture` *every frame* and never freed either. All SDL handles
  are now RAII (`std::unique_ptr` with deleters); scrolling no longer exists
  in this form (see §4).

**Wrong numbers and wrong behavior**

- The startup log reported mob counts by reading the *terrain* map size (and
  multiplied everything by 2). Counts now come from the real maps.
- `SDL_QUIT` blocked for 1.5 seconds before exiting. It now just exits.
- SDL init failures were logged and then ignored, leading to crashes several
  lines later; `init()`'s return value was discarded and `run()` returned 1
  on success. Fatal errors now propagate to a non-zero exit code.
- The UI text wrapper could loop forever and called `substr` on empty
  strings. It is replaced with a simple greedy word-wrap that cannot loop.
- `TTF_RenderText_Solid` results were used without null checks in the UI
  renderer.
- The window/view geometry was computed *before the window existed* (the log
  line "Current window grid is 0x0 tiles" was this bug), and a render-target
  texture was created at 0×0. Dimensions are now queried live from the
  renderer each frame.

**Config validation**

- The old parser read missing keys as 0 silently (e.g. a terrain without
  `multiplier` became 0, then was silently corrected to 1), and unknown
  sprite names produced empty frame lists that crashed later at draw time.
  The new parser fails loudly with the offending key and context, and emits
  warnings for soft inconsistencies (e.g. the shipped config references the
  biomes `underground` and `grassland`, which no biome defines — objects that
  reference them simply never spawn, as before, but now you are told).

**Playability defects (new, found by testing)**

- *Monoculture worlds.* The generator's brush selection adopted the
  neighbourhood-majority biome half the time, and clustering terrains spread
  onto neighbours — a feedback loop. In a 16-seed sweep of the old dynamics,
  roughly half the seeds produced degenerate worlds: an all-water map with
  zero passable tiles, or an all-oak-forest map where every tile carries an
  impassable tree and **zero mobs** can ever spawn. Brush selection now
  suppresses biomes that already dominate the local neighbourhood (a 21×21
  window, capped at 35% share), and cluster spreading fires 75% of the time
  instead of always. The same 16 seeds now produce healthy worlds every
  time: 15–43% object coverage, 52–208 mobs per level, thousands of passable
  tiles.
- *Trapped spawns.* The player always started at (0, 0); if that tile was
  ringed by water or forest, no move was ever legal. The game now spirals
  outward from the origin to the nearest passable tile and starts there.

## 4. Intentional behavior changes

These are not bugs; they are decisions, listed so nobody mistakes them for
regressions:

- **Single-threaded main loop.** Correctness over throughput; see §3.
- **Movement is an instant tile step**, not the old pixel-scroll animation.
  The old scroll re-rendered and re-read the whole framebuffer per frame to
  slide the camera (the leak above); with vsync, stepping one tile per key
  press feels crisp and is trivially correct. Holding a key repeats every
  140 ms.
- **Mob AI simplified.** Each mob keeps its heading 60% of the time and picks
  a random one otherwise, stepping only onto passable tiles; the old
  "turn-first-then-move" state machine plus direct position mutation from
  simulator lambdas was incoherent. Mobs slide between tiles (offset in tile
  units, decaying over the step interval) instead of teleporting.
- **Objects are placed after biome smoothing**, so an object's biome check
  sees the biome the tile actually ends up with. (The old code placed objects
  before its coherence passes and could leave a tree standing in a biome it
  had just been smoothed out of.)
- **Animations are stateless.** Frame index = (global clock + per-entity
  phase offset) mod frame count. No per-tile timers to mutate, leak, or
  suspend.
- **A welcome window is shown at startup** (the old code had this commented
  out). It exercises the UI path and documents the controls; `Esc` closes it.
- **The vestigial `Player` struct and tile-type registry were removed.** The
  camera position *is* the player position; nothing ever rendered a separate
  player tile type.
- **`--smoke [seconds]`** is a new headless self-check: dummy video driver,
  scripted walks, pixel readback to prove the frame is not black, then exit.
  Useful in CI or for quick verification without a display.
- **`chunkFuzz`** from the config is still parsed (for compatibility) but is
  no longer used: the new generator covers every tile deterministically
  instead of random-skipping.
- **Vsync is requested** (accelerated renderer first, software fallback), and
  frame deltas are clamped so a stall cannot teleport mobs.

## 5. How to build and run

```sh
make            # or: make -j
make run        # builds and plays
make smoke      # headless self-check
make clean
```

Dependencies (already installed on this machine): `libsdl2-dev`,
`libsdl2-image-dev`, `libsdl2-ttf-dev`, `libjsoncpp-dev`.

Controls: arrow keys move (hold to repeat), `Ctrl+Esc` quits, `Esc` closes UI
windows, `Q`/`W` change depth level, `O`/`P` zoom, `Space` logs debug info.
Run the game from the repository root — it loads `tilemap.config.json` and
`assets/` by relative path.

## 6. Verification performed

- Clean build with `-Wall -Wextra`: **zero warnings**, zero errors.
- Incremental build correctness: touching a header recompiles only its
  dependents; no-change build is a no-op.
- 16-seed generation sweep (tool in `/tmp`, not committed): every seed
  produces a diverse, playable world (metrics in §3).
- `./bin/game --smoke`: boots headless, generates the world, walks with
  scripted moves, verifies non-black pixels, exits 0.
- A headless frame was captured to PNG and inspected visually: terrain
  patches, slime mobs with directional sprites, the welcome window with
  wrapped text, viewport frame bars and the player marker all render
  correctly (the marker sits on the camera tile after the review fix).
- A separate read-only code review of the new sources was run against the
  original monolith; all thirteen findings are listed in §2.3 and were
  addressed before committing. The build and both verification tools were
  re-run afterwards with identical world-generation results.

## 7. Where the old code went

`megamain.cc`, `include/` and the old `src/` tree were deleted in commit
`38e9364` on this branch. Nothing is lost: the original monolith is intact at
`7a2d854`, and the decomposed tree at `7aa89c0`. This branch's history records
the deletion separately from the new implementation so either old version can
be restored or diffed at any time.
