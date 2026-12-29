// game.cc — initialization, main loop, input dispatch and smoke testing.
#include "game.h"

#include <SDL2/SDL_log.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace tile
{

// ---------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------

int Game::parseOptions(int argc, char **argv, Options &options, bool &proceed)
{
  proceed = true;
  for (int i = 1; i < argc; ++i)
  {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h")
    {
      std::printf(
          "tile-project\n"
          "\n"
          "usage: game [options]\n"
          "\n"
          "options:\n"
          "  --help, -h     show this help\n"
          "  --smoke [s]    headless self-check: run for ~s seconds (default 3),\n"
          "                 walk around with scripted moves, verify the frame is\n"
          "                 not black, then exit. Non-zero exit means failure.\n");
      proceed = false;
      return 0;
    }
    if (arg == "--smoke")
    {
      options.smoke = true;
      if (i + 1 < argc)
      {
        const double seconds = std::atof(argv[++i]);
        options.smokeSeconds = seconds > 0.0 ? seconds : 3.0;
      }
      continue;
    }
    std::fprintf(stderr, "unknown option: %s (try --help)\n", arg.c_str());
    proceed = false;
    return 1;
  }
  return 0;
}

// ---------------------------------------------------------------------------
// Initialization
// ---------------------------------------------------------------------------

bool Game::init(const Options &options)
{
  // The config decides the sprite-sheet cell size, so it must be parsed
  // before the sheet can be loaded.
  try
  {
    config_ = Config::load(options.configPath);
  }
  catch (const ConfigError &e)
  {
    std::fprintf(stderr, "config error: %s\n", e.what());
    return false;
  }

  if (!renderer_.init(options.sheetPath, options.fontPath, 16, config_.spriteSize))
    return false;

  for (const auto &warning : config_.warnings())
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "config: %s", warning.c_str());

  try
  {
    config_.resolveSprites(renderer_.spriteIndex());
  }
  catch (const ConfigError &e)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "config error: %s", e.what());
    return false;
  }

  tileSize_ = config_.tileSize;
  world_ = std::make_unique<World>(config_, rng_, kMaxDepth);

  SDL_Log("Generating starting world (%d x %d tiles, %d levels)...",
          config_.gameSize * 2, config_.gameSize * 2, kMaxDepth);
  world_->generateChunk(Rect::around(0, 0, config_.gameSize, config_.gameSize));
  for (int z = 0; z < kMaxDepth; ++z)
    SDL_Log("Level %d: %zu terrain tiles, %zu objects, %zu mobs", z,
            world_->terrainCount(z), world_->objectCount(z), world_->mobCount(z));

  // Spawn safeguard: never start trapped. If the origin is surrounded by
  // impassable tiles (lake, dense forest), spiral outward to the nearest
  // passable tile. The old code always spawned at (0, 0) and could strand
  // the player with no legal move.
  bool spawnFound = false;
  for (int radius = 0; radius <= 40 && !spawnFound; ++radius)
    for (int y = -radius; y <= radius && !spawnFound; ++y)
      for (int x = -radius; x <= radius && !spawnFound; ++x)
      {
        if (std::abs(x) != radius && std::abs(y) != radius)
          continue; // only the ring at this radius
        if (world_->isPassable(0, x, y))
        {
          camera_.x = x;
          camera_.y = y;
          spawnFound = true;
        }
      }
  if (spawnFound && (camera_.x != 0 || camera_.y != 0))
    SDL_Log("Spawn moved to nearest passable tile (%d, %d)", camera_.x, camera_.y);
  else if (!spawnFound)
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "No passable spawn tile found within 40 tiles; starting at (0, 0) "
                "possibly trapped");

  SDL_Log("World ready.");

  createWelcomeWindow();
  return true;
}

void Game::createWelcomeWindow()
{
  UIWindow window;
  window.x = 30;
  window.y = 30;
  window.w = 360;
  window.h = 190;
  window.title = "tile-project";
  const std::string body =
      "Arrow keys move (hold to repeat). Ctrl+Esc quits. "
      "Q sinks a level, W rises. O and P zoom. Space logs info. "
      "Esc closes this window.";
  window.lines = renderer_.wrapText(body, window.w - 24);
  uiWindows_.push_back(std::move(window));
}

// ---------------------------------------------------------------------------
// Input dispatch
// ---------------------------------------------------------------------------

void Game::handleKeyDown(const SDL_Event &event)
{
  // Ignore OS key auto-repeat; every action below is edge-triggered.
  if (event.key.repeat)
    return;

  switch (event.key.keysym.sym)
  {
  case SDLK_ESCAPE:
    if (!uiWindows_.empty())
      uiWindows_.pop_back();
    break;
  case SDLK_SPACE:
    logDebugInfo();
    break;
  case SDLK_w:
    if (camera_.z > 0)
    {
      --camera_.z;
      SDL_Log("Level %d", camera_.z);
    }
    break;
  case SDLK_q:
    if (camera_.z < world_->maxDepth() - 1)
    {
      ++camera_.z;
      SDL_Log("Level %d", camera_.z);
    }
    break;
  case SDLK_p: // zoom out
    tileSize_ = std::max(8, tileSize_ / 2);
    break;
  case SDLK_o: // zoom in
    tileSize_ = std::min(256, tileSize_ * 2);
    break;
  default:
    break;
  }
}

void Game::logDebugInfo() const
{
  SDL_Log("Camera: (%d, %d) level %d | tile size %dpx",
          camera_.x, camera_.y, camera_.z, tileSize_);
  const TerrainCell *cell = world_->terrainAt(camera_.z, camera_.x, camera_.y);
  if (!cell)
  {
    SDL_Log("No terrain under the camera.");
    return;
  }
  const TerrainType &terrain = config_.terrain(static_cast<std::size_t>(cell->terrain));
  const BiomeType &biome = config_.biome(static_cast<std::size_t>(cell->biome));
  SDL_Log("Terrain: %s | Biome: %s | frames: %zu | impassable: %d",
          terrain.name.c_str(), biome.name.c_str(),
          terrain.frames[dirSlot(DIR_DOWN)].size(), terrain.impassable ? 1 : 0);
}

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------

void Game::update(double dtMs)
{
  const DirectionMask direction = input_.movementRepeat(dtMs);
  if (direction != DIR_NONE)
    moveCamera(direction);

  int winW = 0;
  int winH = 0;
  renderer_.windowSize(winW, winH);
  const Rect view = camera_.viewTiles(winW, winH, tileSize_);
  world_->updateMobs(dtMs, camera_.z, view);
}

void Game::moveCamera(DirectionMask direction)
{
  int nx = camera_.x;
  int ny = camera_.y;
  if (direction & DIR_LEFT)
    --nx;
  if (direction & DIR_RIGHT)
    ++nx;
  if (direction & DIR_UP)
    --ny;
  if (direction & DIR_DOWN)
    ++ny;
  if (!world_->isPassable(camera_.z, nx, ny))
    return; // impassable terrain blocks the step
  camera_.x = nx;
  camera_.y = ny;
  ensureGeneratedAroundCamera(direction);
}

void Game::ensureGeneratedAroundCamera(DirectionMask direction)
{
  int winW = 0;
  int winH = 0;
  renderer_.windowSize(winW, winH);
  const int gridW = winW / tileSize_;
  const int gridH = winH / tileSize_;
  const Rect view = Rect::around(camera_.x, camera_.y, gridW / 2, gridH / 2);

  // The view-edge tile in the direction of travel.
  int edgeX = camera_.x;
  int edgeY = camera_.y;
  if (direction & DIR_RIGHT)
    edgeX = view.x2 - 1;
  else if (direction & DIR_LEFT)
    edgeX = view.x1;
  if (direction & DIR_DOWN)
    edgeY = view.y2 - 1;
  else if (direction & DIR_UP)
    edgeY = view.y1;

  if (!world_->hasTerrain(camera_.z, edgeX, edgeY))
  {
    // The chunk must cover the whole current view, not just gameSize:
    // zoomed out, the view can be wider than a gameSize chunk, and
    // under-covering it leaves permanent black bands at the edges and
    // re-triggers generation on every step.
    const int halfW = std::max(config_.gameSize, gridW / 2 + 4);
    const int halfH = std::max(config_.gameSize, gridH / 2 + 4);
    SDL_Log("Entering ungenerated area — generating chunk around (%d, %d)", camera_.x, camera_.y);
    world_->generateChunk(Rect::around(camera_.x, camera_.y, halfW, halfH));
    SDL_Log("Chunk done: %zu terrain, %zu objects, %zu mobs at depth %d",
            world_->terrainCount(camera_.z), world_->objectCount(camera_.z),
            world_->mobCount(camera_.z), camera_.z);
  }
}

// ---------------------------------------------------------------------------
// Render
// ---------------------------------------------------------------------------

void Game::render(double nowMs)
{
  renderer_.beginFrame();
  renderer_.drawWorld(*world_, camera_, tileSize_, nowMs);
  renderer_.drawPlayer(tileSize_);
  renderer_.drawViewportFrame(tileSize_);
  renderer_.drawUI(uiWindows_);
  renderer_.present();
}

// ---------------------------------------------------------------------------
// Main loop
// ---------------------------------------------------------------------------

int Game::run(int argc, char **argv)
{
  Options options;
  bool proceed = false;
  const int parseResult = parseOptions(argc, argv, options, proceed);
  if (!proceed)
    return parseResult;
  options_ = options;

  if (options_.smoke)
    setenv("SDL_VIDEODRIVER", "dummy", 1); // must happen before SDL_Init

  if (!init(options_))
  {
    renderer_.shutdown();
    return 1;
  }

  running_ = true;
  Uint64 previous = SDL_GetPerformanceCounter();
  const double counterPerMs = static_cast<double>(SDL_GetPerformanceFrequency()) / 1000.0;

  // Smoke-test scripting state.
  double smokeElapsedMs = 0.0;
  int scriptedMove = 0;
  bool smokePass = true;
  static const DirectionMask script[] = {
      DIR_RIGHT, DIR_RIGHT, DIR_DOWN,  DIR_DOWN, DIR_LEFT,  DIR_LEFT,
      DIR_UP,    DIR_UP,    DIR_RIGHT, DIR_DOWN, DIR_LEFT,  DIR_RIGHT};

  while (running_)
  {
    // Drain the *entire* event queue each frame (the old code polled a
    // single event per tick and let the queue grow).
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
      if (event.type == SDL_QUIT)
        running_ = false;
      else if (event.type == SDL_KEYDOWN)
        handleKeyDown(event);
    }

    const Uint64 now = SDL_GetPerformanceCounter();
    double dtMs = static_cast<double>(now - previous) / counterPerMs;
    previous = now;
    if (dtMs > 100.0)
      dtMs = 100.0; // clamp after stalls so nothing teleports

    input_.poll();
    if (input_.quitComboHeld())
      running_ = false;

    update(dtMs);
    render(static_cast<double>(SDL_GetTicks()));

    if (options_.smoke)
    {
      smokeElapsedMs += dtMs;
      if (scriptedMove < 12 && smokeElapsedMs >= 300.0 * (scriptedMove + 1))
        moveCamera(script[scriptedMove++]);

      if (smokeElapsedMs >= options_.smokeSeconds * 1000.0)
      {
        int nonBlack = 0;
        int width = 0;
        int height = 0;
        if (renderer_.smokePixelCheck(nonBlack, width, height))
        {
          SDL_Log("Smoke: %d non-black pixels in %dx%d frame", nonBlack, width, height);
          smokePass = nonBlack > 0;
          if (!smokePass)
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Smoke: rendered frame is completely black");
        }
        else
        {
          SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Smoke: pixel readback failed");
          smokePass = false;
        }
        SDL_Log("Smoke: camera ended at (%d, %d) level %d after %d scripted moves",
                camera_.x, camera_.y, camera_.z, scriptedMove);
        running_ = false;
      }
    }
  }

  renderer_.shutdown();
  return smokePass ? 0 : 1;
}

} // namespace tile
