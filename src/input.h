// input.h — keyboard state polling and movement repeat timing.
#pragma once

#include <SDL2/SDL.h>

#include "types.h"

namespace tile
{

/// Reads the keyboard once per frame and turns held arrow keys into
/// movement commands.
///
/// The old implementation busy-waited in a `while (key held)` loop and
/// spawned a thread on every iteration — holding an arrow key could
/// explode into thousands of threads and peg a CPU core. Here a move is
/// issued immediately on keypress, then again every `repeatMs` while the
/// key stays held.
class Input
{
public:
  Input() = default;

  /// Call once per frame (after events have been pumped): snapshots the
  /// keyboard state. The pointer stays valid until the next poll.
  void poll();

  /// True while Ctrl+Esc is held (the quit combination).
  bool quitComboHeld() const;

  /// Returns a movement direction when a step should happen this frame:
  /// immediately on keypress, then every `repeatMs` while held. Opposing
  /// keys (up+down, left+right) cancel each other out.
  DirectionMask movementRepeat(double dtMs, double repeatMs = 140.0);

private:
  const std::uint8_t *keys_ = nullptr;
  double cooldownMs_ = 0.0;
  bool moving_ = false;
};

} // namespace tile
