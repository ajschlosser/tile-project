// render.h — all SDL resources (RAII) and all drawing.
#pragma once

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "types.h"
#include "util.h"

namespace tile
{

class World; // fwd: rendering reads world state but never mutates it

/// Owns the window, renderer, sprite-sheet texture and font, and draws
/// everything. All SDL handles are RAII: the destructor (or shutdown())
/// releases them exactly once — the old code leaked a surface and a
/// texture on every frame of camera scrolling.
class Renderer
{
public:
  Renderer() = default;
  ~Renderer();

  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  /// Initializes SDL, creates the window + renderer (vsync when available,
  /// software fallback otherwise), loads the sprite sheet and the font.
  /// Returns false and logs the reason on failure.
  bool init(const std::string &sheetPath, const std::string &fontPath,
            int fontSize, int sheetTileSize);

  /// Releases SDL subsystems. Safe to call more than once.
  void shutdown();

  // -- sprite sheet -----------------------------------------------------------
  const std::unordered_map<std::string, SpriteIndex> &spriteIndex() const { return spriteIndex_; }

  // -- frame --------------------------------------------------------------------
  /// Raw SDL_Renderer handle (for tools/tests that need direct access).
  SDL_Renderer *handle() const { return renderer_.get(); }

  /// Drawable area in pixels (recomputed live; the old code cached it
  /// before the window existed and got 0x0).
  void windowSize(int &width, int &height) const;

  void beginFrame();
  void drawWorld(const World &world, const Camera &camera, int tileSize, double nowMs);
  void drawPlayer(int tileSize);
  /// Black bars framing the viewport edges, as in the original.
  void drawViewportFrame(int tileSize);
  void drawUI(const std::vector<UIWindow> &windows);
  void present();

  /// Greedy word-wrap of `text` to `maxWidth` pixels using the loaded font.
  /// (Replaces the old wrapping code, which could loop forever and read
  /// out of bounds on empty lines.)
  std::vector<std::string> wrapText(const std::string &text, int maxWidth) const;

  /// Reads back the current frame and counts non-black pixels. Used by
  /// --smoke to verify that something is actually being drawn.
  bool smokePixelCheck(int &nonBlackPixels, int &width, int &height);

private:
  int drawSprite(SpriteIndex sprite, int destX, int destY, int tileSize) const;
  int drawAnimated(const SpriteFrameList &frames, DirectionMask direction,
                   std::uint32_t phase, int destX, int destY, int tileSize,
                   double nowMs) const;
  /// Rendered-text textures keyed by content. UI text is static between
  /// window changes; re-rendering it every frame is pure churn.
  SDL_Texture *cachedText(const std::string &text);

  struct WindowDeleter
  {
    void operator()(SDL_Window *w) const noexcept
    {
      if (w)
        SDL_DestroyWindow(w);
    }
  };
  struct RendererDeleter
  {
    void operator()(SDL_Renderer *r) const noexcept
    {
      if (r)
        SDL_DestroyRenderer(r);
    }
  };
  struct TextureDeleter
  {
    void operator()(SDL_Texture *t) const noexcept
    {
      if (t)
        SDL_DestroyTexture(t);
    }
  };
  struct SurfaceDeleter
  {
    void operator()(SDL_Surface *s) const noexcept
    {
      if (s)
        SDL_FreeSurface(s);
    }
  };
  struct FontDeleter
  {
    void operator()(TTF_Font *f) const noexcept
    {
      if (f)
        TTF_CloseFont(f);
    }
  };

  std::unique_ptr<SDL_Window, WindowDeleter> window_;
  std::unique_ptr<SDL_Renderer, RendererDeleter> renderer_;
  std::unique_ptr<SDL_Texture, TextureDeleter> sheetTexture_;
  std::unique_ptr<TTF_Font, FontDeleter> font_;

  std::vector<Sprite> sprites_;
  std::unordered_map<std::string, SpriteIndex> spriteIndex_;
  std::unordered_map<std::string, std::unique_ptr<SDL_Texture, TextureDeleter>> textCache_;
  int sheetTileSize_ = 32;
  bool sdlInitialized_ = false;
};

} // namespace tile
