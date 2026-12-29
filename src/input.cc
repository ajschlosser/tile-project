// input.cc — keyboard state polling and movement repeat timing.
#include "input.h"

namespace tile
{

void Input::poll()
{
  SDL_PumpEvents();
  keys_ = SDL_GetKeyboardState(nullptr);
}

bool Input::quitComboHeld() const
{
  if (!keys_)
    return false;
  return keys_[SDL_SCANCODE_ESCAPE] != 0 && keys_[SDL_SCANCODE_LCTRL] != 0;
}

DirectionMask Input::movementRepeat(double dtMs, double repeatMs)
{
  if (!keys_)
    return DIR_NONE;

  DirectionMask held = DIR_NONE;
  if (keys_[SDL_SCANCODE_LEFT])
    held |= DIR_LEFT;
  if (keys_[SDL_SCANCODE_RIGHT])
    held |= DIR_RIGHT;
  if (keys_[SDL_SCANCODE_UP])
    held |= DIR_UP;
  if (keys_[SDL_SCANCODE_DOWN])
    held |= DIR_DOWN;

  // Opposing pairs cancel, as in the original.
  if ((held & DIR_LEFT) && (held & DIR_RIGHT))
    held = static_cast<DirectionMask>(held & ~(DIR_LEFT | DIR_RIGHT));
  if ((held & DIR_UP) && (held & DIR_DOWN))
    held = static_cast<DirectionMask>(held & ~(DIR_UP | DIR_DOWN));

  if (held == DIR_NONE)
  {
    moving_ = false;
    cooldownMs_ = 0.0;
    return DIR_NONE;
  }

  // First frame of a press: step immediately.
  if (!moving_)
  {
    moving_ = true;
    cooldownMs_ = 0.0;
    return held;
  }

  // Held: step on the repeat interval.
  cooldownMs_ += dtMs;
  if (cooldownMs_ >= repeatMs)
  {
    cooldownMs_ = 0.0;
    return held;
  }
  return DIR_NONE;
}

} // namespace tile
