// util.h — small shared helpers: geometry, randomness, timing.
//
// Header-only on purpose: everything here is tiny and used across modules.
#pragma once

#include <algorithm>
#include <cstdint>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace tile
{

/// Axis-aligned integer rectangle. Half-open: contains x in [x1, x2),
/// y in [y1, y2). Used for chunks, viewport regions and brush areas.
struct Rect
{
  int x1 = 0;
  int y1 = 0;
  int x2 = 0;
  int y2 = 0;

  constexpr int width() const { return x2 - x1; }
  constexpr int height() const { return y2 - y1; }
  constexpr bool contains(int x, int y) const { return x >= x1 && x < x2 && y >= y1 && y < y2; }



  /// Rectangle of the given half-extents centered on (cx, cy).
  static constexpr Rect around(int cx, int cy, int halfWidth, int halfHeight)
  {
    return {cx - halfWidth, cy - halfHeight, cx + halfWidth, cy + halfHeight};
  }

  /// Splits the rectangle into tiles of (cellW × cellH). The last row/column
  /// may be smaller. Cell sizes are clamped to at least 1 so the step can
  /// never be zero (the old implementation divided by a hardcoded 25 and
  /// could loop forever on rectangles smaller than that).
  std::vector<Rect> subRects(int cellW, int cellH) const
  {
    if (cellW < 1)
      cellW = 1;
    if (cellH < 1)
      cellH = 1;
    std::vector<Rect> out;
    for (int y = y1; y < y2; y += cellH)
      for (int x = x1; x < x2; x += cellW)
        out.emplace_back(x, y, std::min(x + cellW, x2), std::min(y + cellH, y2));
    return out;
  }
};

/// Single owner of all game randomness.
///
/// The old code called std::rand() from detached threads, which is not
/// thread-safe and made runs irreproducible in fun and surprising ways.
/// One Rng instance, used only from the main thread, keeps things sane.
class Rng
{
public:
  Rng() : engine_(std::random_device{}()) {}
  explicit Rng(std::uint64_t seed) : engine_(seed) {}

  /// Uniform integer in [lo, hi). Degenerate ranges (lo >= hi) return lo
  /// instead of violating the distribution's precondition.
  int range(int lo, int hi)
  {
    if (lo >= hi)
      return lo;
    return std::uniform_int_distribution<int>(lo, hi - 1)(engine_);
  }

  /// True with the given probability out of 100.
  bool chancePercent(int percent) { return range(0, 100) < percent; }

  /// True with the given probability out of 1000.
  bool chancePerMil(int perMil) { return range(0, 1000) < perMil; }

  /// True with the given probability in [0.0, 1.0].
  bool chanceDouble(double probability)
  {
    if (probability <= 0.0)
      return false;
    if (probability >= 1.0)
      return true;
    return std::uniform_real_distribution<double>(0.0, 1.0)(engine_) < probability;
  }

  /// Picks one item with probability proportional to its weight.
  /// Returns nullptr for an empty list. Non-positive weights are treated
  /// as zero; if every weight is zero the choice is uniform.
  template <typename T>
  const T *weighted(const std::vector<std::pair<T, double>> &items)
  {
    if (items.empty())
      return nullptr;
    std::vector<double> weights;
    weights.reserve(items.size());
    double total = 0.0;
    for (const auto &[value, weight] : items)
    {
      weights.push_back(weight > 0.0 ? weight : 0.0);
      total += weights.back();
    }
    if (total <= 0.0)
      return &items[static_cast<std::size_t>(range(0, static_cast<int>(items.size())))].first;
    std::discrete_distribution<std::size_t> dist(weights.begin(), weights.end());
    return &items[dist(engine_)].first;
  }

  template <typename Container>
  void shuffle(Container &container)
  {
    std::shuffle(std::begin(container), std::end(container), engine_);
  }

  /// RFC-4122-shaped version 4 UUID (the old generator's format, preserved
  /// so saved mob ids stay recognizable).
  std::string uuidV4()
  {
    std::uniform_int_distribution<int> nibble(0, 15);
    std::uniform_int_distribution<int> variant(8, 11);
    std::ostringstream out;
    out << std::hex;
    auto hexDigits = [&](int count)
    {
      for (int i = 0; i < count; ++i)
        out << nibble(engine_);
    };
    hexDigits(8);
    out << '-';
    hexDigits(4);
    out << '-';
    out << '4';
    hexDigits(3);
    out << '-';
    out << variant(engine_);
    hexDigits(3);
    out << '-';
    hexDigits(12);
    return out.str();
  }

private:
  std::mt19937_64 engine_;
};

} // namespace tile
