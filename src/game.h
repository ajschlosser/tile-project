// game.h — owns the world, renderer, camera and input; runs the main loop.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "config.h"
#include "input.h"
#include "render.h"
#include "types.h"
#include "util.h"
#include "world.h"

namespace tile
{

class Game
{
public:
  /// Parses argv, initializes, and runs the main loop.
  /// Returns the process exit code.
  int run(int argc, char **argv);

private:
  struct Options
  {
    bool smoke = false;          ///< headless self-check run
    double smokeSeconds = 3.0;   ///< how long --smoke runs before verifying
    std::string configPath = "tilemap.config.json";
    std::string sheetPath = "assets/tilemap640x640x32.png";
    std::string fontPath = "assets/FifteenNarrow.ttf";
  };

  /// Parses argv. Returns the process exit code to use; sets `proceed`
  /// false when the game should not run (help requested or bad option).
  int parseOptions(int argc, char **argv, Options &options, bool &proceed);
  bool init(const Options &options);

  void handleKeyDown(const SDL_Event &event);
  void update(double dtMs);
  void moveCamera(DirectionMask direction);
  /// Generates a chunk around the camera when the tile ahead in the
  /// direction of travel has not been generated yet.
  void ensureGeneratedAroundCamera(DirectionMask direction);
  void render(double nowMs);
  void createWelcomeWindow();
  void logDebugInfo() const;

  Options options_;
  Config config_;
  Renderer renderer_;
  std::unique_ptr<World> world_;
  Rng rng_;
  Camera camera_;
  Input input_;
  std::vector<UIWindow> uiWindows_;
  int tileSize_ = 32;

  /// Depth levels: the surface (0) plus one underground level (1).
  /// The original hard-coded the same value.
  static constexpr int kMaxDepth = 2;

  bool running_ = false;
};

} // namespace tile
