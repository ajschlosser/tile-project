// world.h — the game world: terrain, biomes, objects, mobs, and the
// chunk generator that fills them in.
#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "config.h"
#include "types.h"
#include "util.h"

namespace tile
{

/// One placed terrain tile. Indices refer to Config registries.
struct TerrainCell
{
  int terrain = -1;
  int biome = -1;
  /// Per-tile animation phase offset (ms) so neighbouring animated tiles
  /// (e.g. water) do not flicker in lockstep.
  std::uint32_t animPhase = 0;
};

/// One placed world object (tree, bush, flower, ...).
struct ObjectInstance
{
  int type = -1;
  std::uint32_t animPhase = 0;
};

/// A wandering mob. Positions live in a flat list; per-cell index lists
/// reference them, so moving a mob never invalidates pointers.
struct Mob
{
  std::string id;
  int type = -1;
  int x = 0;
  int y = 0;
  int z = 0;
  DirectionMask direction = DIR_DOWN;
  double moveIntervalMs = 1500.0; ///< time between steps
  double moveAccumMs = 0.0;       ///< progress toward the next step
  /// Slide-animation offset in *tile units* (-1..1). When a mob steps one
  /// tile right, slideX starts at -1 and decays to 0 over the step interval,
  /// so the sprite glides instead of teleporting.
  double slideX = 0.0;
  double slideY = 0.0;
  std::uint32_t animPhase = 0;
};

class World
{
public:
  World(const Config &config, Rng &rng, int maxDepth);

  /// Synchronously generates every tile inside `chunk` that is not filled
  /// yet. Safe to call repeatedly; already-generated tiles are untouched.
  ///
  /// The old implementation scattered this work across detached threads
  /// writing into the same std::maps without consistent locking — a data
  /// race that could corrupt the maps or crash the game. Generation here
  /// is single-threaded and fast enough (direct map lookups instead of the
  /// old per-tile "range report" with a global mutex).
  void generateChunk(const Rect &chunk);

  bool hasTerrain(int z, int x, int y) const;
  const TerrainCell *terrainAt(int z, int x, int y) const;

  /// True if a player or mob could stand on the tile: terrain exists, the
  /// terrain is not impassable, and no impassable object sits on it.
  bool isPassable(int z, int x, int y) const;

  /// Objects on a tile, or nullptr. At most one object per tile.
  const std::vector<ObjectInstance> *objectsAt(int z, int x, int y) const;

  /// Indices (into mob(index)) of mobs on a tile, or nullptr.
  const std::vector<std::size_t> *mobsAt(int z, int x, int y) const;

  const Mob &mob(std::size_t index) const { return mobList_.at(index); }

  /// Advances mob simulation for mobs inside `view` (tile coordinates) at
  /// depth `z`. Mobs outside the view are frozen, as in the original.
  void updateMobs(double dtMs, int z, const Rect &view);

  int maxDepth() const { return maxDepth_; }
  const Config &config() const { return config_; }

  // -- statistics (for startup / chunk logs) ----------------------------------
  std::size_t terrainCount(int z) const;
  std::size_t objectCount(int z) const;
  std::size_t mobCount(int z) const;

private:
  /// Picks the brush biome for a generation region: a weighted-random
  /// biome, sometimes replaced by whichever biome already dominates the
  /// region's neighbourhood (this is what makes coherent patches).
  int pickBrushBiome(int z, const Rect &region) const;

  /// Most common biome name within `radius` tiles of (cx, cy), or empty.
  std::string neighborhoodBiome(int z, int cx, int cy, int radius) const;

  /// Terrain choice for a freshly placed tile: cluster-spread from a
  /// neighbouring tile when possible, else weighted-random from the brush.
  std::pair<int, int> chooseTerrain(int z, int x, int y, int brushBiome) const;

  /// Weighted-random terrain of a biome (falls back to any terrain).
  int terrainFromBiome(int biomeIndex) const;

  void placeTerrain(int z, int x, int y, int biomeIndex, int terrainIndex, std::vector<Point> &fresh);
  void smoothBiomes(int z, std::vector<Point> &fresh);
  void placeObjects(int z, const std::vector<Point> &fresh);
  void placeMobs(int z, const std::vector<Point> &fresh);

  /// One mob step: keep or change direction, then move if the target tile
  /// is passable. Returns true if the mob moved.
  bool stepMob(std::size_t mobIndex, int z);

  DirectionMask randomDirection() const;

  const Config &config_;
  Rng &rng_;
  int maxDepth_;

  using TerrainLayer = std::unordered_map<Point, TerrainCell, PointHash>;
  using ObjectLayer = std::unordered_map<Point, std::vector<ObjectInstance>, PointHash>;
  using MobCellLayer = std::unordered_map<Point, std::vector<std::size_t>, PointHash>;

  std::vector<TerrainLayer> terrain_;
  std::vector<ObjectLayer> objects_;
  std::vector<MobCellLayer> mobCells_;
  std::vector<Mob> mobList_;
};

} // namespace tile
