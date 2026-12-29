// config.cc — tilemap.config.json parsing and validation.
#include "config.h"

#include <json/json.h>

#include <fstream>
#include <limits>
#include <sstream>

namespace tile
{

namespace
{

[[noreturn]] void fail(const std::string &message)
{
  throw ConfigError(message);
}

std::string requireString(const Json::Value &node, const char *key, const std::string &context)
{
  if (!node.isMember(key))
    fail(context + ": missing required key '" + key + "'");
  if (!node[key].isString())
    fail(context + ": '" + key + "' must be a string");
  return node[key].asString();
}

const Json::Value &requireArray(const Json::Value &node, const char *key, const std::string &context)
{
  if (!node.isMember(key))
    fail(context + ": missing required key '" + key + "'");
  if (!node[key].isArray())
    fail(context + ": '" + key + "' must be an array");
  return node[key];
}

int requireInt(const Json::Value &node, const char *key, const std::string &context)
{
  if (!node.isMember(key))
    fail(context + ": missing required key '" + key + "'");
  if (!node[key].isIntegral())
    fail(context + ": '" + key + "' must be an integer");
  const Json::Int64 value = node[key].asInt64();
  if (value < static_cast<Json::Int64>(std::numeric_limits<int>::min()) ||
      value > static_cast<Json::Int64>(std::numeric_limits<int>::max()))
    fail(context + ": '" + key + "' is outside the supported integer range");
  return static_cast<int>(value);
}

int optInt(const Json::Value &node, const char *key, int fallback)
{
  if (!node.isMember(key) || node[key].isNull())
    return fallback;
  if (node[key].isIntegral())
    return node[key].asInt();
  fail(std::string("key '") + key + "' must be an integer");
}

double optDouble(const Json::Value &node, const char *key, double fallback)
{
  if (!node.isMember(key) || node[key].isNull())
    return fallback;
  if (node[key].isNumeric())
    return node[key].asDouble();
  fail(std::string("key '") + key + "' must be a number");
}

/// The config uses both JSON booleans and 0/1 integers for flags like
/// "impassable" and "clusters"; accept both.
bool optBool(const Json::Value &node, const char *key, bool fallback)
{
  if (!node.isMember(key) || node[key].isNull())
    return fallback;
  if (node[key].isBool())
    return node[key].asBool();
  if (node[key].isIntegral())
    return node[key].asInt() != 0;
  fail(std::string("key '") + key + "' must be a boolean");
}

/// Parses the "sprite" field of a terrain/object/mob entry. Accepted forms:
///   "Sprite 0x0"                          → single frame (faces down)
///   ["Sprite 0x96", "Sprite 32x96", ...]  → animation sequence (faces down)
///   {"directions": {"up": [...], ...}}    → per-direction frames
SpriteSpec parseSpriteSpec(const Json::Value &node, const std::string &context)
{
  SpriteSpec spec;
  if (node.isString())
  {
    spec.raw[dirSlot(DIR_DOWN)].push_back(node.asString());
    return spec;
  }
  if (node.isArray())
  {
    for (const auto &frame : node)
    {
      if (!frame.isString())
        fail(context + ": sprite array entries must be strings");
      spec.raw[dirSlot(DIR_DOWN)].push_back(frame.asString());
    }
    return spec;
  }
  if (node.isObject() && node.isMember("directions") && node["directions"].isObject())
  {
    const Json::Value &directions = node["directions"];
    const std::pair<const char *, int> directionKeys[] = {
        {"up", dirSlot(DIR_UP)}, {"down", dirSlot(DIR_DOWN)},
        {"left", dirSlot(DIR_LEFT)}, {"right", dirSlot(DIR_RIGHT)}};
    for (const auto &[key, slot] : directionKeys)
    {
      if (!directions.isMember(key))
        continue;
      if (!directions[key].isArray())
        fail(context + ": directions." + key + " must be an array of sprite names");
      for (const auto &frame : directions[key])
      {
        if (!frame.isString())
          fail(context + ": directions." + key + " entries must be strings");
        spec.raw[slot].push_back(frame.asString());
      }
    }
    return spec;
  }
  fail(context + ": 'sprite' must be a string, an array of strings, "
             "or an object with a 'directions' map");
}

/// Parses the "sprite" field of a terrain/object/mob entry, failing with a
/// clear message when the key is absent.
SpriteSpec requireSpriteSpec(const Json::Value &entry, const std::string &context)
{
  if (!entry.isMember("sprite"))
    fail(context + ": missing 'sprite'");
  return parseSpriteSpec(entry["sprite"], context);
}

/// Resolves raw sprite names to indices. Throws on unknown names.
void resolveSlot(const SpriteSpec &spec, std::vector<SpriteIndex> &out, int slot,
                 const std::unordered_map<std::string, SpriteIndex> &spriteIndex,
                 const std::string &context)
{
  for (const auto &name : spec.raw[slot])
  {
    auto it = spriteIndex.find(name);
    if (it == spriteIndex.end())
      fail(context + ": unknown sprite '" + name + "'");
    out.push_back(it->second);
  }
}

} // namespace

Config Config::load(const std::string &path)
{
  Config config;

  std::ifstream file(path);
  if (!file)
    fail("cannot open config file: " + path);

  Json::Value root;
  Json::CharReaderBuilder builder;
  std::string errors;
  if (!Json::parseFromStream(builder, file, &root, &errors))
    fail("malformed JSON in " + path + ": " + errors);

  // -- general ---------------------------------------------------------------
  config.gameSize = requireInt(root, "gameSize", "config");
  config.tileSize = optInt(root, "tileSize", 32);
  config.spriteSize = optInt(root, "spriteSize", 32);
  if (config.gameSize <= 0)
    fail("config: 'gameSize' must be positive");
  if (config.tileSize <= 0 || config.spriteSize <= 0)
    fail("config: 'tileSize' and 'spriteSize' must be positive");
  if (root.isMember("map") && root["map"].isObject() &&
      root["map"].isMember("chunks") && root["map"]["chunks"].isObject())
  {
    config.chunkFuzz = optInt(root["map"]["chunks"], "fuzz", 1);
  }

  // -- terrains --------------------------------------------------------------
  for (const auto &entry : requireArray(root, "terrains", "config"))
  {
    TerrainType terrain;
    terrain.name = requireString(entry, "name", "terrain");
    if (config.terrainIndexByName(terrain.name) >= 0)
      fail("duplicate terrain name: " + terrain.name);
    terrain.spec = requireSpriteSpec(entry, "terrain '" + terrain.name + "'");
    if (terrain.spec.empty())
      fail("terrain '" + terrain.name + "': 'sprite' defines no frames");
    terrain.impassable = optBool(entry, "impassable", false);
    terrain.clusters = optBool(entry, "clusters", false);
    terrain.multiplier = optDouble(entry, "multiplier", 1.0);
    if (terrain.multiplier <= 0.0)
      terrain.multiplier = 1.0;
    terrain.objectFrequencyMultiplier = optDouble(entry, "objectFrequencyMultiplier", 1.0);
    if (entry.isMember("objects"))
    {
      for (const auto &objectEntry : requireArray(entry, "objects", "terrain '" + terrain.name + "'"))
      {
        if (objectEntry.isString())
        {
          terrain.objects.emplace_back(objectEntry.asString(), 1.0);
        }
        else if (objectEntry.isObject())
        {
          const std::string name = requireString(objectEntry, "type", "terrain '" + terrain.name + "' objects");
          const double multiplier = optDouble(objectEntry, "multiplier", 1.0);
          terrain.objects.emplace_back(name, multiplier > 0.0 ? multiplier : 1.0);
        }
        else
        {
          fail("terrain '" + terrain.name + "': object entries must be strings or {type, multiplier} objects");
        }
      }
    }
    config.terrainIndex_[terrain.name] = static_cast<int>(config.terrains.size());
    config.terrains.push_back(std::move(terrain));
  }

  // -- biomes ------------------------------------------------------------------
  if (config.terrains.empty())
    fail("config: at least one terrain is required");
  for (const auto &entry : requireArray(root, "biomes", "config"))
  {
    BiomeType biome;
    biome.name = requireString(entry, "name", "biome");
    if (config.biomeIndexByName(biome.name) >= 0)
      fail("duplicate biome name: " + biome.name);
    biome.minDepth = requireInt(entry, "minDepth", "biome '" + biome.name + "'");
    biome.maxDepth = requireInt(entry, "maxDepth", "biome '" + biome.name + "'");
    if (biome.minDepth < 0 || biome.maxDepth < biome.minDepth)
      fail("biome '" + biome.name + "': invalid depth range");
    if (biome.maxDepth > 64)
      fail("biome '" + biome.name + "': maxDepth above 64 is implausible");
    biome.multiplier = optDouble(entry, "multiplier", 1.0);
    if (biome.multiplier <= 0.0)
      biome.multiplier = 1.0;
    for (const auto &terrainEntry : requireArray(entry, "terrains", "biome '" + biome.name + "'"))
    {
      const std::string name = requireString(terrainEntry, "name", "biome '" + biome.name + "' terrains");
      const double multiplier = optDouble(terrainEntry, "multiplier", 1.0);
      if (config.terrainIndexByName(name) < 0)
        config.warnings_.push_back("biome '" + biome.name + "' references unknown terrain '" + name + "'");
      biome.terrains.emplace_back(name, multiplier > 0.0 ? multiplier : 1.0);
    }
    if (biome.terrains.empty())
      fail("biome '" + biome.name + "': must list at least one terrain");
    for (int depth = biome.minDepth; depth <= biome.maxDepth; ++depth)
      config.biomesByDepth[depth].emplace_back(biome.name, biome.multiplier);
    config.biomeIndex_[biome.name] = static_cast<int>(config.biomes.size());
    config.biomes.push_back(std::move(biome));
  }

  // -- world objects --------------------------------------------------------------
  for (const auto &entry : requireArray(root, "objects", "config"))
  {
    ObjectType object;
    object.name = requireString(entry, "name", "object");
    if (config.objectIndexByName(object.name) >= 0)
      fail("duplicate object name: " + object.name);
    object.spec = requireSpriteSpec(entry, "object '" + object.name + "'");
    if (object.spec.empty())
      fail("object '" + object.name + "': 'sprite' defines no frames");
    object.impassable = optBool(entry, "impassable", false);
    for (const auto &biomeName : requireArray(entry, "biomes", "object '" + object.name + "'"))
    {
      if (!biomeName.isString())
        fail("object '" + object.name + "': biome entries must be strings");
      const std::string name = biomeName.asString();
      if (config.biomeIndexByName(name) < 0)
        config.warnings_.push_back("object '" + object.name + "' references unknown biome '" + name + "'");
      object.biomes.insert(name);
    }
    config.objectIndex_[object.name] = static_cast<int>(config.objects.size());
    config.objects.push_back(std::move(object));
  }

  // -- mobs ----------------------------------------------------------------------------
  for (const auto &entry : requireArray(root, "mobs", "config"))
  {
    MobType mob;
    mob.name = requireString(entry, "name", "mob");
    mob.spec = requireSpriteSpec(entry, "mob '" + mob.name + "'");
    if (mob.spec.empty())
      fail("mob '" + mob.name + "': 'sprite' defines no frames");
    if (config.mobIndex_.count(mob.name))
      fail("duplicate mob name: " + mob.name);
    config.mobIndex_[mob.name] = static_cast<int>(config.mobs.size());
    for (const auto &biomeName : requireArray(entry, "biomes", "mob '" + mob.name + "'"))
    {
      if (!biomeName.isString())
        fail("mob '" + mob.name + "': biome entries must be strings");
      const std::string name = biomeName.asString();
      if (config.biomeIndexByName(name) < 0)
        config.warnings_.push_back("mob '" + mob.name + "' references unknown biome '" + name + "'");
      mob.biomes.insert(name);
    }
    config.mobs.push_back(std::move(mob));
  }

  // -- cross-checks ----------------------------------------------------------------------
  if (config.biomesByDepth.empty())
    fail("config: no biomes define any depth levels");
  for (const auto &[depth, biomes] : config.biomesByDepth)
  {
    if (biomes.empty())
      fail("config: depth " + std::to_string(depth) + " has no biomes");
  }

  return config;
}

void Config::resolveSprites(const std::unordered_map<std::string, SpriteIndex> &spriteIndex)
{
  for (auto &terrain : terrains)
  {
    for (int slot = 0; slot < 4; ++slot)
      resolveSlot(terrain.spec, terrain.frames[slot], slot, spriteIndex,
                  "terrain '" + terrain.name + "'");
  }
  for (auto &object : objects)
  {
    for (int slot = 0; slot < 4; ++slot)
      resolveSlot(object.spec, object.frames[slot], slot, spriteIndex,
                  "object '" + object.name + "'");
  }
  for (auto &mob : mobs)
  {
    for (int slot = 0; slot < 4; ++slot)
      resolveSlot(mob.spec, mob.frames[slot], slot, spriteIndex, "mob '" + mob.name + "'");
  }
}

int Config::terrainIndexByName(const std::string &name) const
{
  auto it = terrainIndex_.find(name);
  return it == terrainIndex_.end() ? -1 : it->second;
}

int Config::biomeIndexByName(const std::string &name) const
{
  auto it = biomeIndex_.find(name);
  return it == biomeIndex_.end() ? -1 : it->second;
}

int Config::objectIndexByName(const std::string &name) const
{
  auto it = objectIndex_.find(name);
  return it == objectIndex_.end() ? -1 : it->second;
}

} // namespace tile
