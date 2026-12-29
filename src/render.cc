// render.cc — SDL resource management and drawing.
#include "render.h"

#include <SDL2/SDL_log.h>

#include <sstream>

#include "world.h"

namespace tile
{

namespace
{
void setColor(SDL_Renderer *renderer, SDL_Color color, std::uint8_t alpha = 255)
{
  SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, alpha);
}
} // namespace

Renderer::~Renderer()
{
  shutdown();
}

bool Renderer::init(const std::string &sheetPath, const std::string &fontPath,
                    int fontSize, int sheetTileSize)
{
  sheetTileSize_ = sheetTileSize > 0 ? sheetTileSize : 32;

  if (SDL_Init(SDL_INIT_VIDEO) != 0)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init failed: %s", SDL_GetError());
    return false;
  }
  sdlInitialized_ = true;

  if ((IMG_Init(IMG_INIT_PNG) & IMG_INIT_PNG) == 0)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_image init failed: %s", IMG_GetError());
    return false;
  }

  if (TTF_Init() != 0)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_ttf init failed: %s", TTF_GetError());
    return false;
  }

  // Window: half of the current display, resizable (as in the original).
  SDL_DisplayMode displayMode{};
  int windowWidth = 960;
  int windowHeight = 540;
  if (SDL_GetCurrentDisplayMode(0, &displayMode) == 0 && displayMode.w > 0 && displayMode.h > 0)
  {
    windowWidth = displayMode.w / 2;
    windowHeight = displayMode.h / 2;
  }
  window_ = {SDL_CreateWindow("tile-project", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              windowWidth, windowHeight, SDL_WINDOW_RESIZABLE),
             WindowDeleter{}};
  if (!window_)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not create window: %s", SDL_GetError());
    return false;
  }

  // Prefer accelerated + vsync; fall back to whatever is available.
  renderer_ = {SDL_CreateRenderer(window_.get(), -1,
                                  SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC),
               RendererDeleter{}};
  if (!renderer_)
  {
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "Accelerated renderer with vsync unavailable (%s); falling back",
                SDL_GetError());
    renderer_ = {SDL_CreateRenderer(window_.get(), -1, 0), RendererDeleter{}};
  }
  if (!renderer_)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not create renderer: %s", SDL_GetError());
    return false;
  }
  SDL_SetRenderDrawBlendMode(renderer_.get(), SDL_BLENDMODE_BLEND);

  // Sprite sheet → texture + named sprite grid.
  std::unique_ptr<SDL_Surface, SurfaceDeleter> sheet(IMG_Load(sheetPath.c_str()));
  if (!sheet)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not load sprite sheet '%s': %s",
                 sheetPath.c_str(), IMG_GetError());
    return false;
  }
  sheetTexture_ = {SDL_CreateTextureFromSurface(renderer_.get(), sheet.get()), TextureDeleter{}};
  if (!sheetTexture_)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not create sheet texture: %s", SDL_GetError());
    return false;
  }
  for (int y = 0; y + sheetTileSize_ <= sheet->h; y += sheetTileSize_)
    for (int x = 0; x + sheetTileSize_ <= sheet->w; x += sheetTileSize_)
    {
      Sprite sprite{x, y, "Sprite " + std::to_string(x) + "x" + std::to_string(y)};
      spriteIndex_[sprite.name] = static_cast<SpriteIndex>(sprites_.size());
      sprites_.push_back(std::move(sprite));
    }
  SDL_Log("Loaded %zu sprites from %dx%d sheet (%dpx cells)", sprites_.size(),
          sheet->w, sheet->h, sheetTileSize_);

  font_ = {TTF_OpenFont(fontPath.c_str(), fontSize), FontDeleter{}};
  if (!font_)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not open font '%s': %s",
                 fontPath.c_str(), TTF_GetError());
    return false;
  }
  return true;
}

void Renderer::shutdown()
{
  textCache_.clear(); // textures belong to the renderer; drop before quitting SDL
  font_.reset();
  sheetTexture_.reset();
  renderer_.reset();
  window_.reset();
  if (sdlInitialized_)
  {
    TTF_Quit();
    IMG_Quit();
    SDL_Quit();
    sdlInitialized_ = false;
  }
}

void Renderer::windowSize(int &width, int &height) const
{
  width = 0;
  height = 0;
  if (renderer_)
    SDL_GetRendererOutputSize(renderer_.get(), &width, &height);
}

void Renderer::beginFrame()
{
  setColor(renderer_.get(), SDL_Color{0, 0, 0, 255});
  SDL_RenderClear(renderer_.get());
}

int Renderer::drawSprite(SpriteIndex sprite, int destX, int destY, int tileSize) const
{
  if (sprite < 0 || static_cast<std::size_t>(sprite) >= sprites_.size())
    return -1;
  const Sprite &s = sprites_[static_cast<std::size_t>(sprite)];
  const SDL_Rect src{s.sheetX, s.sheetY, sheetTileSize_, sheetTileSize_};
  const SDL_Rect dst{destX, destY, tileSize, tileSize};
  return SDL_RenderCopy(renderer_.get(), sheetTexture_.get(), &src, &dst);
}

int Renderer::drawAnimated(const SpriteFrameList &frames, DirectionMask direction,
                           std::uint32_t phase, int destX, int destY, int tileSize,
                           double nowMs) const
{
  const auto &slot = frames[dirSlot(direction)];
  const auto *use = &slot;
  if (use->empty())
    use = &frames[dirSlot(DIR_DOWN)]; // most configs only define "down"
  if (use->empty())
    return -1;
  SpriteIndex sprite;
  if (use->size() == 1)
    sprite = (*use)[0];
  else
    // Stateless animation: frame comes from the global clock plus the
    // entity's phase offset. No per-tile timers to mutate or leak.
    sprite = (*use)[static_cast<std::size_t>((nowMs + phase) / 1000.0) % use->size()];
  return drawSprite(sprite, destX, destY, tileSize);
}

void Renderer::drawWorld(const World &world, const Camera &camera, int tileSize, double nowMs)
{
  int winW = 0;
  int winH = 0;
  windowSize(winW, winH);
  const Rect view = camera.viewTiles(winW, winH, tileSize);

  // Pass 1: terrain and objects.
  for (int y = view.y1; y < view.y2; ++y)
    for (int x = view.x1; x < view.x2; ++x)
    {
      const TerrainCell *cell = world.terrainAt(camera.z, x, y);
      if (!cell)
        continue; // ungenerated tile: leave it black
      const int screenX = (x - view.x1) * tileSize;
      const int screenY = (y - view.y1) * tileSize;

      const TerrainType &terrain = world.config().terrain(static_cast<std::size_t>(cell->terrain));
      drawAnimated(terrain.frames, DIR_DOWN, cell->animPhase, screenX, screenY, tileSize, nowMs);

      if (const auto *objects = world.objectsAt(camera.z, x, y))
        for (const ObjectInstance &object : *objects)
        {
          const ObjectType &type = world.config().object(static_cast<std::size_t>(object.type));
          drawAnimated(type.frames, DIR_DOWN, object.animPhase, screenX, screenY, tileSize, nowMs);
        }
    }

  // Pass 2: mobs, on top of everything. A gliding mob is drawn offset
  // toward the tile it came from; had mobs been drawn inside pass 1, a mob
  // moving left or up would be overdrawn by the destination tile, painted
  // later in row-major order.
  for (int y = view.y1; y < view.y2; ++y)
    for (int x = view.x1; x < view.x2; ++x)
    {
      const auto *mobIndices = world.mobsAt(camera.z, x, y);
      if (!mobIndices)
        continue;
      const int screenX = (x - view.x1) * tileSize;
      const int screenY = (y - view.y1) * tileSize;
      for (const std::size_t index : *mobIndices)
      {
        const Mob &mob = world.mob(index);
        const MobType &mobType = world.config().mob(static_cast<std::size_t>(mob.type));
        const int dx = screenX + static_cast<int>(mob.slideX * tileSize);
        const int dy = screenY + static_cast<int>(mob.slideY * tileSize);
        drawAnimated(mobType.frames, mob.direction, mob.animPhase, dx, dy, tileSize, nowMs);
      }
    }
}

void Renderer::drawPlayer(int tileSize)
{
  int winW = 0;
  int winH = 0;
  windowSize(winW, winH);
  // Center on the same grid fraction the camera view uses, so the marker
  // sits exactly on the camera/player tile.
  const int gridW = winW / tileSize;
  const int gridH = winH / tileSize;
  const SDL_Rect player{(gridW / 2) * tileSize, (gridH / 2) * tileSize, tileSize, tileSize};
  setColor(renderer_.get(), SDL_Color{0, 0, 0, 255});
  SDL_RenderFillRect(renderer_.get(), &player);
}

void Renderer::drawViewportFrame(int tileSize)
{
  int winW = 0;
  int winH = 0;
  windowSize(winW, winH);
  setColor(renderer_.get(), SDL_Color{0, 0, 0, 255});
  const SDL_Rect left{0, 0, tileSize, winH};
  const SDL_Rect right{winW - tileSize, 0, tileSize, winH};
  const SDL_Rect top{0, 0, winW, tileSize};
  const SDL_Rect bottom{0, winH - 2 * tileSize, winW, 2 * tileSize};
  SDL_RenderFillRect(renderer_.get(), &left);
  SDL_RenderFillRect(renderer_.get(), &right);
  SDL_RenderFillRect(renderer_.get(), &top);
  SDL_RenderFillRect(renderer_.get(), &bottom);
}

SDL_Texture *Renderer::cachedText(const std::string &text)
{
  const auto it = textCache_.find(text);
  if (it != textCache_.end())
    return it->second.get();
  const SDL_Color white{255, 255, 255, 255};
  std::unique_ptr<SDL_Surface, SurfaceDeleter> surface(
      TTF_RenderText_Solid(font_.get(), text.c_str(), white));
  if (!surface)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "TTF_RenderText_Solid: %s", TTF_GetError());
    return nullptr;
  }
  std::unique_ptr<SDL_Texture, TextureDeleter> texture(
      SDL_CreateTextureFromSurface(renderer_.get(), surface.get()));
  if (!texture)
    return nullptr;
  SDL_Texture *raw = texture.get();
  textCache_.emplace(text, std::move(texture));
  return raw;
}

void Renderer::drawUI(const std::vector<UIWindow> &windows)
{
  if (windows.empty() || !font_)
    return;

  int lineHeight = 0;
  {
    int w = 0;
    TTF_SizeUTF8(font_.get(), "test", &w, &lineHeight);
  }

  for (const UIWindow &win : windows)
  {
    // Drop shadow, border, bezel, inner background — same palette and
    // layering as the original renderFillUIWindow.
    const SDL_Rect shadow{win.x, win.y, win.w, win.h + 5};
    setColor(renderer_.get(), SDL_Color{0, 0, 0, 255}, 128);
    SDL_RenderFillRect(renderer_.get(), &shadow);

    const SDL_Rect border{win.x, win.y, win.w, win.h};
    setColor(renderer_.get(), SDL_Color{255, 255, 255, 255});
    SDL_RenderFillRect(renderer_.get(), &border);

    const SDL_Rect bezel{win.x + 2, win.y + 2, win.w - 4, win.h - 4};
    setColor(renderer_.get(), SDL_Color{0, 0, 255, 255}, 128);
    SDL_RenderFillRect(renderer_.get(), &bezel);

    const SDL_Rect inner{win.x + 4, win.y + 4, win.w - 8, win.h - 8};
    setColor(renderer_.get(), SDL_Color{0, 0, 255, 255});
    SDL_RenderFillRect(renderer_.get(), &inner);

    if (!win.title.empty())
    {
      if (SDL_Texture *titleTexture = cachedText(win.title))
      {
        int titleW = 0;
        int titleH = 0;
        SDL_QueryTexture(titleTexture, nullptr, nullptr, &titleW, &titleH);
        const SDL_Rect titleRect{win.x + 5, win.y + 5, titleW, titleH};
        SDL_RenderCopy(renderer_.get(), titleTexture, nullptr, &titleRect);
      }
    }

    for (std::size_t i = 0; i < win.lines.size(); ++i)
    {
      SDL_Texture *lineTexture = cachedText(win.lines[i]);
      if (!lineTexture)
        continue;
      int lineW = 0;
      int lineH = 0;
      SDL_QueryTexture(lineTexture, nullptr, nullptr, &lineW, &lineH);
      const SDL_Rect lineRect{win.x + 10, win.y + 22 + static_cast<int>(i) * lineHeight,
                              lineW, lineH};
      SDL_RenderCopy(renderer_.get(), lineTexture, nullptr, &lineRect);
    }
  }
}

void Renderer::present()
{
  SDL_RenderPresent(renderer_.get());
}

std::vector<std::string> Renderer::wrapText(const std::string &text, int maxWidth) const
{
  std::vector<std::string> lines;
  if (!font_ || maxWidth <= 0)
  {
    lines.push_back(text);
    return lines;
  }
  auto widthOf = [this](const std::string &s)
  {
    int w = 0;
    int h = 0;
    TTF_SizeUTF8(font_.get(), s.c_str(), &w, &h);
    return w;
  };
  std::istringstream words(text);
  std::string current;
  std::string word;
  while (words >> word)
  {
    const std::string candidate = current.empty() ? word : current + " " + word;
    if (current.empty() || widthOf(candidate) <= maxWidth)
      current = candidate;
    else
    {
      lines.push_back(current);
      current = word;
    }
  }
  if (!current.empty())
    lines.push_back(current);
  return lines;
}

bool Renderer::smokePixelCheck(int &nonBlackPixels, int &width, int &height)
{
  nonBlackPixels = 0;
  windowSize(width, height);
  if (width <= 0 || height <= 0)
    return false;
  std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4);
  if (SDL_RenderReadPixels(renderer_.get(), nullptr, SDL_PIXELFORMAT_RGBA32,
                           pixels.data(), width * 4) != 0)
  {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "RenderReadPixels failed: %s", SDL_GetError());
    return false;
  }
  for (std::size_t i = 0; i + 2 < pixels.size(); i += 4)
    if (pixels[i] != 0 || pixels[i + 1] != 0 || pixels[i + 2] != 0)
      ++nonBlackPixels;
  return true;
}

} // namespace tile
