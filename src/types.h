// types.h — shared data types: grid points, directions, sprites, the
// config-driven type descriptors (terrain/biome/object/mob), UI windows
// and the camera.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include "util.h"

namespace tile
{

// ---------------------------------------------------------------------------
// Grid points
// ---------------------------------------------------------------------------

struct Point
{
  int x = 0;
  int y = 0;

  constexpr bool operator==(const Point &) const = default;
};

struct PointHash
{
  std::size_t operator()(const Point &p) const noexcept
  {
    std::size_t h = std::hash<int>{}(p.x);
    h ^= std::hash<int>{}(p.y) + 0x9e3779b9 + (h << 6) + (h >> 2);
    return h;
  }
};

// ---------------------------------------------------------------------------
// Directions (bitmask, so diagonal movement is just an OR of two flags)
// ---------------------------------------------------------------------------

enum DirectionFlag : std::uint8_t
{
  DIR_NONE = 0,
  DIR_UP = 1 << 0,
  DIR_DOWN = 1 << 1,
  DIR_LEFT = 1 << 2,
  DIR_RIGHT = 1 << 3,
};
using DirectionMask = std::uint8_t;

/// Maps a direction to its frame-array slot: 0=up, 1=down, 2=left, 3=right.
/// DIR_NONE falls back to "down", matching the old code's default.
constexpr int dirSlot(DirectionMask d)
{
  if (d & DIR_UP)
    return 0;
  if (d & DIR_DOWN)
    return 1;
  if (d & DIR_LEFT)
    return 2;
  if (d & DIR_RIGHT)
    return 3;
  return 1;
}

/// Unit offset for a single direction flag.
constexpr Point directionDelta(DirectionMask d)
{
  if (d & DIR_UP)
    return {0, -1};
  if (d & DIR_DOWN)
    return {0, 1};
  if (d & DIR_LEFT)
    return {-1, 0};
  if (d & DIR_RIGHT)
    return {1, 0};
  return {0, 0};
}

// ---------------------------------------------------------------------------
// Sprites
// ---------------------------------------------------------------------------

/// One cell of the sprite sheet. `name` is the identifier used in
/// tilemap.config.json (e.g. "Sprite 32x96").
struct Sprite
{
  int sheetX = 0;
  int sheetY = 0;
  std::string name;
};

/// Index into the renderer's sprite list. -1 means "no sprite".
using SpriteIndex = int;
constexpr SpriteIndex NO_SPRITE = -1;

/// Resolved animation frames per direction slot: [up, down, left, right].
using SpriteFrameList = std::array<std::vector<SpriteIndex>, 4>;

/// Raw sprite names as written in the config file, captured during parsing
/// and resolved to sprite indices once the sheet is loaded.
struct SpriteSpec
{
  std::array<std::vector<std::string>, 4> raw;

  bool empty() const
  {
    for (const auto &slot : raw)
      if (!slot.empty())
        return false;
    return true;
  }
};

// ---------------------------------------------------------------------------
// Config-driven type descriptors
// ---------------------------------------------------------------------------

struct TerrainType
{
  std::string name;
  bool impassable = false;
  /// Clustering terrains spread onto neighbouring tiles during generation.
  bool clusters = false;
  /// Selection weight inside its biome.
  double multiplier = 1.0;
  /// Scales the chance that a tile of this terrain carries an object.
  double objectFrequencyMultiplier = 1.0;
  SpriteSpec spec;
  SpriteFrameList frames;
  /// Candidate objects for tiles of this terrain, with weights.
  std::vector<std::pair<std::string, double>> objects;
};

struct ObjectType
{
  std::string name;
  bool impassable = false;
  SpriteSpec spec;
  SpriteFrameList frames;
  std::unordered_set<std::string> biomes;
};

struct MobType
{
  std::string name;
  SpriteSpec spec;
  SpriteFrameList frames;
  std::unordered_set<std::string> biomes;
};

struct BiomeType
{
  std::string name;
  int minDepth = 0;
  int maxDepth = 0;
  /// Selection weight at each depth the biome spans.
  double multiplier = 1.0;
  /// Terrains this biome is made of, with weights.
  std::vector<std::pair<std::string, double>> terrains;
};

// ---------------------------------------------------------------------------
// UI
// ---------------------------------------------------------------------------

/// A simple window: border, title and pre-wrapped text lines.
struct UIWindow
{
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  std::string title;
  std::vector<std::string> lines;
};

// ---------------------------------------------------------------------------
// Camera
// ---------------------------------------------------------------------------

/// The view is centered on the camera position, which doubles as the
/// player's position (the old code kept a separate Player struct whose
/// fields were never actually rendered).
struct Camera
{
  int x = 0; ///< tile coordinate of the view center
  int y = 0;
  int z = 0; ///< current depth level

  /// Viewport in tile coordinates for a window of (winW × winH) pixels.
  /// No extra margin: the camera tile must land exactly under the player
  /// marker, which drawPlayer centers on the same grid fraction.
  Rect viewTiles(int winW, int winH, int tileSize) const
  {
    const int gridW = winW / tileSize;
    const int gridH = winH / tileSize;
    return Rect::around(x, y, gridW / 2, gridH / 2);
  }
};

} // namespace tile
