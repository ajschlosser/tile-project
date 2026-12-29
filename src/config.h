// config.h — parsing and validation of tilemap.config.json.
#pragma once

#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "types.h"

namespace tile
{

/// Thrown when the config file is missing, malformed, or references
/// something that cannot exist (e.g. an unknown sprite name).
class ConfigError : public std::runtime_error
{
public:
  using std::runtime_error::runtime_error;
};

/// The parsed and validated game configuration.
///
/// Everything lives in flat vectors; types reference each other by index.
/// Loading happens in two steps:
///   1. load()         — parse the file, validate structure, keep sprite
///                       *names* as raw strings.
///   2. resolveSprites() — map those names to sprite-sheet indices once the
///                       sheet has been loaded (the sheet's cell size comes
///                       from the config, so the sheet cannot be loaded
///                       first).
class Config
{
public:
  static Config load(const std::string &path);

  /// Maps raw sprite names to sheet indices. Throws ConfigError if any
  /// referenced sprite name does not exist on the sheet.
  void resolveSprites(const std::unordered_map<std::string, SpriteIndex> &spriteIndex);

  // -- scalars --------------------------------------------------------------
  int gameSize = 0;   ///< half-width of the starting chunk, in tiles
  int tileSize = 32;  ///< default on-screen tile size, in pixels
  int spriteSize = 32; ///< tile cell size inside the sprite sheet, in pixels
  /// Legacy tuning knob from the old generator (random step fuzz). Parsed
  /// for compatibility; the new generator covers every tile and ignores it.
  int chunkFuzz = 1;

  // -- registries ------------------------------------------------------------
  std::vector<TerrainType> terrains;
  std::vector<BiomeType> biomes;
  std::vector<ObjectType> objects;
  std::vector<MobType> mobs;

  /// depth → weighted biome names valid at that depth.
  std::map<int, std::vector<std::pair<std::string, double>>> biomesByDepth;

  /// Non-fatal issues found while validating cross-references (e.g. an
  /// object lists a biome that does not exist). The game logs these.
  const std::vector<std::string> &warnings() const { return warnings_; }

  // -- lookups ----------------------------------------------------------------
  const TerrainType &terrain(std::size_t index) const { return terrains.at(index); }
  const BiomeType &biome(std::size_t index) const { return biomes.at(index); }
  const ObjectType &object(std::size_t index) const { return objects.at(index); }
  const MobType &mob(std::size_t index) const { return mobs.at(index); }

  int terrainIndexByName(const std::string &name) const;
  int biomeIndexByName(const std::string &name) const;
  int objectIndexByName(const std::string &name) const;

private:
  std::unordered_map<std::string, int> terrainIndex_;
  std::unordered_map<std::string, int> biomeIndex_;
  std::unordered_map<std::string, int> objectIndex_;
  std::unordered_map<std::string, int> mobIndex_;
  std::vector<std::string> warnings_;
};

} // namespace tile
