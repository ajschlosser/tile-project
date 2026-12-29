// world.cc — world storage, chunk generation and mob simulation.
#include "world.h"

#include <algorithm>

namespace tile
{

namespace
{

/// Moves `value` toward `target` by at most `step`.
double approach(double value, double target, double step)
{
  if (value < target)
    return std::min(value + step, target);
  if (value > target)
    return std::max(value - step, target);
  return target;
}

} // namespace

World::World(const Config &config, Rng &rng, int maxDepth)
    : config_(config), rng_(rng), maxDepth_(std::max(0, maxDepth))
{
  terrain_.resize(static_cast<std::size_t>(maxDepth_));
  objects_.resize(static_cast<std::size_t>(maxDepth_));
  mobCells_.resize(static_cast<std::size_t>(maxDepth_));
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------

bool World::hasTerrain(int z, int x, int y) const
{
  if (z < 0 || z >= maxDepth_)
    return false;
  return terrain_[static_cast<std::size_t>(z)].contains({x, y});
}

const TerrainCell *World::terrainAt(int z, int x, int y) const
{
  if (z < 0 || z >= maxDepth_)
    return nullptr;
  const auto &layer = terrain_[static_cast<std::size_t>(z)];
  const auto it = layer.find({x, y});
  return it == layer.end() ? nullptr : &it->second;
}

const std::vector<ObjectInstance> *World::objectsAt(int z, int x, int y) const
{
  if (z < 0 || z >= maxDepth_)
    return nullptr;
  const auto &layer = objects_[static_cast<std::size_t>(z)];
  const auto it = layer.find({x, y});
  return it == layer.end() ? nullptr : &it->second;
}

const std::vector<std::size_t> *World::mobsAt(int z, int x, int y) const
{
  if (z < 0 || z >= maxDepth_)
    return nullptr;
  const auto &layer = mobCells_[static_cast<std::size_t>(z)];
  const auto it = layer.find({x, y});
  return it == layer.end() ? nullptr : &it->second;
}

bool World::isPassable(int z, int x, int y) const
{
  const TerrainCell *cell = terrainAt(z, x, y);
  if (!cell)
    return false;
  if (config_.terrain(static_cast<std::size_t>(cell->terrain)).impassable)
    return false;
  if (const auto *objects = objectsAt(z, x, y))
    for (const ObjectInstance &object : *objects)
      if (config_.object(static_cast<std::size_t>(object.type)).impassable)
        return false;
  return true;
}

std::size_t World::terrainCount(int z) const
{
  if (z < 0 || z >= maxDepth_)
    return 0;
  return terrain_[static_cast<std::size_t>(z)].size();
}

std::size_t World::objectCount(int z) const
{
  if (z < 0 || z >= maxDepth_)
    return 0;
  std::size_t total = 0;
  for (const auto &[point, objects] : objects_[static_cast<std::size_t>(z)])
    total += objects.size();
  return total;
}

std::size_t World::mobCount(int z) const
{
  if (z < 0 || z >= maxDepth_)
    return 0;
  std::size_t total = 0;
  for (const auto &[point, indices] : mobCells_[static_cast<std::size_t>(z)])
    total += indices.size();
  return total;
}

// ---------------------------------------------------------------------------
// Generation helpers
// ---------------------------------------------------------------------------

int World::pickBrushBiome(int z, const Rect &region) const
{
  const auto depthIt = config_.biomesByDepth.find(z);
  if (depthIt == config_.biomesByDepth.end() || depthIt->second.empty())
    return -1;

  // Local composition around the region center (21x21 window).
  const Point center{(region.x1 + region.x2) / 2, (region.y1 + region.y2) / 2};
  constexpr int kRadius = 10;
  std::unordered_map<std::string, int> counts;
  int sampled = 0;
  for (int y = center.y - kRadius; y <= center.y + kRadius; ++y)
    for (int x = center.x - kRadius; x <= center.x + kRadius; ++x)
    {
      const TerrainCell *cell = terrainAt(z, x, y);
      if (!cell)
        continue;
      ++counts[config_.biome(static_cast<std::size_t>(cell->biome)).name];
      ++sampled;
    }

  // Suppression: a biome that already dominates the neighbourhood gets
  // progressively less weight. Without this, cluster spreading plus
  // majority adoption feeds on itself and turns the whole map into a
  // single-biome monoculture (all-water or all-forest worlds where the
  // player cannot move or a single mob spawns).
  constexpr double kShareCap = 0.35;
  auto suppressedWeight = [&](const std::string &name, double weight)
  {
    if (sampled == 0)
      return weight;
    const auto it = counts.find(name);
    const double share =
        static_cast<double>(it == counts.end() ? 0 : it->second) / static_cast<double>(sampled);
    if (share >= kShareCap)
      return weight * 0.05;
    return weight * (1.0 - 0.7 * (share / kShareCap));
  };

  std::vector<std::pair<std::string, double>> weighted;
  weighted.reserve(depthIt->second.size());
  for (const auto &[name, weight] : depthIt->second)
    weighted.emplace_back(name, suppressedWeight(name, weight));
  const std::string *name = rng_.weighted(weighted);
  if (!name)
    return -1;

  // Half the time, prefer the neighbourhood majority biome — but only
  // while it has not already taken over the neighbourhood.
  if (rng_.chancePercent(50) && sampled > 0)
  {
    std::string majority;
    int best = 0;
    for (const auto &[biomeName, count] : counts)
      if (count > best)
      {
        best = count;
        majority = biomeName;
      }
    if (!majority.empty() &&
        static_cast<double>(best) / static_cast<double>(sampled) < kShareCap)
    {
      const int index = config_.biomeIndexByName(majority);
      if (index >= 0)
        return index;
    }
  }
  return config_.biomeIndexByName(*name);
}

std::string World::neighborhoodBiome(int z, int cx, int cy, int radius) const
{
  std::unordered_map<std::string, int> counts;
  for (int y = cy - radius; y <= cy + radius; ++y)
    for (int x = cx - radius; x <= cx + radius; ++x)
    {
      const TerrainCell *cell = terrainAt(z, x, y);
      if (cell)
        ++counts[config_.biome(static_cast<std::size_t>(cell->biome)).name];
    }
  std::string best;
  int bestCount = 0;
  for (const auto &[name, count] : counts)
    if (count > bestCount)
    {
      bestCount = count;
      best = name;
    }
  return best;
}

std::pair<int, int> World::chooseTerrain(int z, int x, int y, int brushBiome) const
{
  // Cluster spreading: if the most common terrain in the 3x3 neighbourhood
  // is a clustering terrain, copy that tile's biome/terrain pair.
  std::unordered_map<int, std::pair<int, int>> votes; // terrain → {biome, count}
  for (int dy = -1; dy <= 1; ++dy)
    for (int dx = -1; dx <= 1; ++dx)
    {
      const TerrainCell *cell = terrainAt(z, x + dx, y + dy);
      if (!cell)
        continue;
      auto &vote = votes[cell->terrain];
      if (vote.second == 0)
        vote.first = cell->biome;
      ++vote.second;
    }
  int bestTerrain = -1;
  int bestCount = 0;
  int bestBiome = brushBiome;
  for (const auto &[terrainIndex, vote] : votes)
    if (vote.second > bestCount)
    {
      bestCount = vote.second;
      bestTerrain = terrainIndex;
      bestBiome = vote.first;
    }
  if (bestTerrain >= 0 && config_.terrain(static_cast<std::size_t>(bestTerrain)).clusters &&
      rng_.chancePercent(75))
    return {bestBiome, bestTerrain};

  // Otherwise roll a terrain from the brush biome.
  return {brushBiome, terrainFromBiome(brushBiome)};
}

int World::terrainFromBiome(int biomeIndex) const
{
  const BiomeType &biome = config_.biome(static_cast<std::size_t>(biomeIndex));
  const int fallback = rng_.range(0, static_cast<int>(config_.terrains.size()));
  if (biome.terrains.empty())
    return fallback;
  const std::string *name = rng_.weighted(biome.terrains);
  const int index = config_.terrainIndexByName(name ? *name : std::string());
  // Unknown terrain names (flagged as warnings at load time) fall back.
  return index >= 0 ? index : fallback;
}

void World::placeTerrain(int z, int x, int y, int biomeIndex, int terrainIndex,
                         std::vector<Point> &fresh)
{
  terrain_[static_cast<std::size_t>(z)][{x, y}] = TerrainCell{
      terrainIndex, biomeIndex, static_cast<std::uint32_t>(rng_.range(0, 3000))};
  fresh.push_back({x, y});
}

void World::smoothBiomes(int z, std::vector<Point> &fresh)
{
  rng_.shuffle(fresh);
  for (const Point &p : fresh)
  {
    auto it = terrain_[static_cast<std::size_t>(z)].find(p);
    if (it == terrain_[static_cast<std::size_t>(z)].end())
      continue;
    const std::string majority = neighborhoodBiome(z, p.x, p.y, 2);
    if (majority.empty())
      continue;
    const int majorityIndex = config_.biomeIndexByName(majority);
    if (majorityIndex < 0 || majorityIndex == it->second.biome)
      continue;
    // Occasionally keep the tile's own biome so edges stay organic.
    if (!rng_.chancePercent(70))
      continue;
    it->second.biome = majorityIndex;
    it->second.terrain = terrainFromBiome(majorityIndex);
  }
}

void World::placeObjects(int z, const std::vector<Point> &fresh)
{
  for (const Point &p : fresh)
  {
    const TerrainCell *cell = terrainAt(z, p.x, p.y);
    if (!cell)
      continue;
    const TerrainType &terrain = config_.terrain(static_cast<std::size_t>(cell->terrain));
    if (terrain.objects.empty())
      continue;
    // Faithful to the original formula: chance = clamp(0.95 * multiplier
    // - 0.9, 0, 1). Multiplier 1 → 5%, multiplier ≥ 2 → every tile.
    const double probability =
        std::clamp(0.95 * terrain.objectFrequencyMultiplier - 0.9, 0.0, 1.0);
    if (!rng_.chanceDouble(probability))
      continue;
    const std::string *objectName = rng_.weighted(terrain.objects);
    if (!objectName)
      continue;
    const int typeIndex = config_.objectIndexByName(*objectName);
    if (typeIndex < 0)
      continue; // unknown object (warned at load time)
    const ObjectType &object = config_.object(static_cast<std::size_t>(typeIndex));
    if (!object.biomes.count(config_.biome(static_cast<std::size_t>(cell->biome)).name))
      continue; // this object does not live in this biome
    // Objects are solitary: generation visits each tile once, so at most
    // one object is ever placed per tile.
    objects_[static_cast<std::size_t>(z)][p].push_back(
        ObjectInstance{typeIndex, static_cast<std::uint32_t>(rng_.range(0, 3000))});
  }
}

void World::placeMobs(int z, const std::vector<Point> &fresh)
{
  for (const Point &p : fresh)
  {
    if (!isPassable(z, p.x, p.y))
      continue;
    if (!rng_.chancePerMil(24)) // ~2.4% of tiles host a mob, as before
      continue;
    const TerrainCell *cell = terrainAt(z, p.x, p.y);
    if (!cell)
      continue;
    const std::string biomeName = config_.biome(static_cast<std::size_t>(cell->biome)).name;
    std::vector<std::pair<int, double>> candidates;
    for (std::size_t i = 0; i < config_.mobs.size(); ++i)
      if (config_.mob(i).biomes.count(biomeName))
        candidates.emplace_back(static_cast<int>(i), 1.0);
    if (candidates.empty())
      continue;
    const int *typeIndex = rng_.weighted(candidates);
    if (!typeIndex)
      continue;
    Mob mob;
    mob.id = rng_.uuidV4();
    mob.type = *typeIndex;
    mob.x = p.x;
    mob.y = p.y;
    mob.z = z;
    mob.direction = randomDirection();
    mob.moveIntervalMs = 1000.0 + rng_.range(0, 1500);
    mob.animPhase = static_cast<std::uint32_t>(rng_.range(0, 3000));
    const std::size_t index = mobList_.size();
    mobList_.push_back(std::move(mob));
    mobCells_[static_cast<std::size_t>(z)][p].push_back(index);
  }
}

DirectionMask World::randomDirection() const
{
  static constexpr DirectionMask choices[] = {DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT};
  return choices[rng_.range(0, 4)];
}

// ---------------------------------------------------------------------------
// Chunk generation
// ---------------------------------------------------------------------------

void World::generateChunk(const Rect &chunk)
{
  for (int z = 0; z < maxDepth_; ++z)
  {
    // Skip depth levels that have no biomes configured.
    if (config_.biomesByDepth.find(z) == config_.biomesByDepth.end())
      continue;

    std::vector<Point> fresh;

    // Pass 1: terrain, region by region, with cluster spreading.
    for (const Rect &region : chunk.subRects(25, 25))
    {
      const int brush = pickBrushBiome(z, region);
      if (brush < 0)
        continue;
      for (int y = region.y1; y < region.y2; ++y)
        for (int x = region.x1; x < region.x2; ++x)
        {
          if (hasTerrain(z, x, y))
            continue; // already generated by an earlier chunk
          const auto [biomeIndex, terrainIndex] = chooseTerrain(z, x, y, brush);
          placeTerrain(z, x, y, biomeIndex, terrainIndex, fresh);
        }
    }
    if (fresh.empty())
      continue;

    // Pass 2: biome coherence smoothing over the freshly placed tiles.
    smoothBiomes(z, fresh);

    // Pass 3: objects — after smoothing, so the biome checks are accurate.
    // (The old code placed objects before its coherence passes, leaving
    // objects stranded in biomes they had been smoothed out of.)
    placeObjects(z, fresh);

    // Pass 4: mobs.
    placeMobs(z, fresh);
  }
}

// ---------------------------------------------------------------------------
// Mob simulation
// ---------------------------------------------------------------------------

bool World::stepMob(std::size_t mobIndex, int z)
{
  Mob &mob = mobList_[mobIndex];

  // 60% chance to keep the current heading, 40% to pick a new one.
  DirectionMask direction = mob.direction;
  if (!rng_.chancePercent(60))
    direction = randomDirection();

  const Point delta = directionDelta(direction);
  const int nx = mob.x + delta.x;
  const int ny = mob.y + delta.y;
  if (!isPassable(z, nx, ny))
    return false; // bumped into something; try again next tick

  // Leave the old cell.
  auto &oldCell = mobCells_[static_cast<std::size_t>(z)][{mob.x, mob.y}];
  for (auto it = oldCell.begin(); it != oldCell.end(); ++it)
    if (*it == mobIndex)
    {
      oldCell.erase(it);
      break;
    }
  if (oldCell.empty())
    mobCells_[static_cast<std::size_t>(z)].erase({mob.x, mob.y});

  mob.x = nx;
  mob.y = ny;
  mob.direction = direction;
  // Start the slide one tile behind the new position; it decays to zero
  // over the move interval, so the sprite glides.
  mob.slideX = -static_cast<double>(delta.x);
  mob.slideY = -static_cast<double>(delta.y);
  mobCells_[static_cast<std::size_t>(z)][{nx, ny}].push_back(mobIndex);
  return true;
}

void World::updateMobs(double dtMs, int z, const Rect &view)
{
  if (z < 0 || z >= maxDepth_)
    return;
  // Drive the simulation from the mob list, not from the cell grid: a mob
  // that steps into a cell visited later in the same row-major frame scan
  // would otherwise accumulate dtMs twice, making its speed depend on the
  // direction it walks. Mob indices are stable (the flat list never
  // shrinks during simulation).
  for (std::size_t index = 0; index < mobList_.size(); ++index)
  {
    Mob &mob = mobList_[index];
    if (mob.z != z || !view.contains(mob.x, mob.y))
      continue; // mobs outside the view stay frozen, as in the original
    mob.moveAccumMs += dtMs;
    while (mob.moveAccumMs >= mob.moveIntervalMs)
    {
      mob.moveAccumMs -= mob.moveIntervalMs;
      stepMob(index, z);
    }
    // Decay the slide offset toward zero across one move interval.
    const double step = dtMs / mob.moveIntervalMs;
    mob.slideX = approach(mob.slideX, 0.0, step);
    mob.slideY = approach(mob.slideY, 0.0, step);
  }
}

} // namespace tile
