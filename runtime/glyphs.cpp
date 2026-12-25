#include "glyphs.hpp"

#include <dolphin/gx.h>  // GXTexObj, used by aurora/texture.hpp
#include <aurora/texture.hpp>
#include <SDL3/SDL.h>
#include <xxhash.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

// What a cell of the atlas becomes on a PlayStation controller (Aurora's "Standard" mapping: A = cross,
// B = circle, X = square, Y = triangle, Z = R1, L/R = L2/R2 triggers, main stick = left stick, C stick =
// right stick, D-pad = D-pad).
enum Glyph { kCross, kCircle, kSquare, kTriangle, kLeftStick, kRightStick, kL2, kR2, kR1, kDpad, kOptions };

struct Cell {
  Glyph glyph;
  uint32_t column, row, columns;  // in atlas cells; triggers and bumpers are two cells wide
};

}  // namespace

// Per game: the texture holding the button icons (identified by the same hashes as Aurora's replacement
// file names) and the cells to redraw.
struct Glyphs::Atlas {
  const char* game_id;
  uint64_t texture_hash, tlut_hash;
  uint32_t width, height, format;
  uint32_t tlut_format;  // the menus read the palette as RGB5A3 (2); other draws reuse it as RGB565
  uint32_t cell;
  Cell cells[10];
};

namespace {

constexpr Glyphs::Atlas kAtlases[] = {
    // Path of Radiance (EU): 768x216 C8 icon atlas, controller icons on the second row.
    {"GFEP01", 0x2c4541849bdc99d9ull, 0x7d2db2e06e5d7d35ull, 768, 216, GX_TF_C8, 2, 24,
     {{kCross, 7, 1, 1}, {kCircle, 8, 1, 1}, {kRightStick, 9, 1, 1}, {kTriangle, 10, 1, 1}, {kSquare, 11, 1, 1},
      {kLeftStick, 12, 1, 1}, {kL2, 13, 1, 2}, {kR2, 15, 1, 2}, {kDpad, 17, 1, 1}, {kR1, 19, 1, 2}}},
};

// Icons that are a texture of their own (map help panel): replaced whole by a glyph of the same size.
struct WholeIcon {
  const char* game_id;
  uint64_t texture_hash, tlut_hash;  // tlut_hash 0: not a palette texture
  uint32_t width, height, format;
  Glyph glyph;
  float size = 1;  // share of the texture the glyph takes, centred
};

constexpr WholeIcon kWholeIcons[] = {
    {"GFEP01", 0x93d9c08b498485e9ull, 0, 64, 64, GX_TF_RGB5A3, kCross, 0.6f},  // A: the button inside a ring
    {"GFEP01", 0x08c664bb54e853b2ull, 0xdc087f917a51c0f2ull, 24, 24, GX_TF_C8, kCircle},     // B
    {"GFEP01", 0x8922668a727c3125ull, 0x17b955c3c7a1705d, 24, 32, GX_TF_C8, kSquare},        // X
    {"GFEP01", 0x72e4218d3a411978ull, 0x507494554d1ebcbfull, 32, 24, GX_TF_C8, kTriangle},   // Y
    {"GFEP01", 0xecaaf2400e91dfd4ull, 0xfb6ab51ea6756118ull, 48, 24, GX_TF_C8, kR1},         // Z
    {"GFEP01", 0x7fbb02a6a2e39c47ull, 0xc792f6c024586761ull, 16, 16, GX_TF_C8, kOptions},    // Start
};

uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }

// One TLUT entry to RGBA (formats IA8, RGB565, RGB5A3).
void palette_color(uint16_t v, uint32_t format, uint8_t* out) {
  auto x5 = [](uint32_t c) { return uint8_t(c << 3 | c >> 2); };
  auto x4 = [](uint32_t c) { return uint8_t(c << 4 | c); };
  if (format == 0) {
    out[0] = out[1] = out[2] = uint8_t(v);
    out[3] = uint8_t(v >> 8);
  } else if (format == 1) {
    out[0] = x5(v >> 11);
    out[1] = uint8_t((v >> 5 & 0x3F) << 2 | (v >> 5 & 0x3F) >> 4);
    out[2] = x5(v & 0x1F);
    out[3] = 255;
  } else if (v & 0x8000) {
    out[0] = x5(v >> 10 & 0x1F), out[1] = x5(v >> 5 & 0x1F), out[2] = x5(v & 0x1F), out[3] = 255;
  } else {
    out[0] = x4(v >> 8 & 0xF), out[1] = x4(v >> 4 & 0xF), out[2] = x4(v & 0xF);
    out[3] = uint8_t((v >> 12 & 7) * 255 / 7);
  }
}

// C8 textures are stored in 8x4 tiles.
std::vector<uint8_t> decode_c8(const uint8_t* data, uint32_t w, uint32_t h, const uint8_t* tlut, uint32_t fmt) {
  std::vector<uint8_t> rgba(size_t(w) * h * 4);
  for (uint32_t ty = 0; ty < h; ty += 4)
    for (uint32_t tx = 0; tx < w; tx += 8)
      for (uint32_t y = 0; y < 4; ++y)
        for (uint32_t x = 0; x < 8; ++x, ++data)
          palette_color(be16(tlut + 2 * *data), fmt, &rgba[((ty + y) * w + tx + x) * 4]);
  return rgba;
}

// Distance from p to segment ab.
float segment_distance(float px, float py, float ax, float ay, float bx, float by) {
  const float dx = bx - ax, dy = by - ay;
  const float t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
  return std::hypot(px - ax - t * dx, py - ay - t * dy);
}

// Signed distance to a rounded rectangle (centre, half size, corner radius).
float rounded_rect(float px, float py, float cx, float cy, float hw, float hh, float r) {
  const float qx = std::fabs(px - cx) - hw + r, qy = std::fabs(py - cy) - hh + r;
  return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
}

// Characters as strokes in a unit box (x right, y down).
struct Stroke {
  float x0, y0, x1, y1;
};
std::vector<Stroke> character(char c) {
  switch (c) {
    case 'L': return {{0, 0, 0, 1}, {0, 1, .75f, 1}};
    case 'R': return {{0, 1, 0, 0}, {0, 0, .6f, 0}, {.6f, 0, .85f, .15f}, {.85f, .15f, .85f, .35f},
                      {.85f, .35f, .6f, .5f}, {.6f, .5f, 0, .5f}, {.4f, .5f, .9f, 1}};
    case '1': return {{.15f, .25f, .55f, 0}, {.55f, 0, .55f, 1}};
    case '2': return {{0, .2f, .2f, 0}, {.2f, 0, .75f, 0}, {.75f, 0, .95f, .2f}, {.95f, .2f, .95f, .4f},
                      {.95f, .4f, 0, 1}, {0, 1, 1, 1}};
    default: return {};
  }
}

// Distance to text laid out from (x, y), each character w x h, spaced by gap.
float text_distance(float px, float py, const char* text, float x, float y, float w, float h, float gap) {
  float d = 1e9f;
  for (; *text; ++text, x += w + gap)
    for (const Stroke& s : character(*text))
      d = std::min(d, segment_distance(px, py, x + s.x0 * w, y + s.y0 * h, x + s.x1 * w, y + s.y1 * h));
  return d;
}

// Colour of one point of a glyph drawn in a w x h cell (24 px tall), or alpha 0 outside it.
struct Rgba {
  float r, g, b, a;
};
Rgba glyph_point(Glyph glyph, float px, float py, float w, float h) {
  static constexpr Rgba kClear{0, 0, 0, 0}, kFace{34, 34, 38, 1}, kRim{94, 94, 104, 1}, kInk{236, 236, 242, 1};
  static constexpr Rgba kSymbol[4] = {{124, 166, 224, 1}, {226, 88, 96, 1}, {226, 140, 200, 1}, {70, 196, 164, 1}};
  // Round glyphs are centred in the cell, sized by its shorter side; shoulder bars use the full width.
  const float s = std::min(w, h) / 24, stroke = 1.15f * s;
  px -= (w - std::min(w, h)) / 2 * (w > h && w < 2 * h ? 1 : 0);
  py -= (h - std::min(w, h)) / 2;
  const float c = std::min(w, h) / 2;
  const float r = std::hypot(px - c, py - c);
  switch (glyph) {
    case kCross: case kCircle: case kSquare: case kTriangle: {
      if (r > 11 * s) return kClear;
      float d;
      if (glyph == kCross) {
        d = std::min(segment_distance(px, py, c - 4.6f * s, c - 4.6f * s, c + 4.6f * s, c + 4.6f * s),
                     segment_distance(px, py, c + 4.6f * s, c - 4.6f * s, c - 4.6f * s, c + 4.6f * s));
      } else if (glyph == kCircle) {
        d = std::fabs(r - 5 * s);
      } else if (glyph == kSquare) {
        d = std::fabs(rounded_rect(px, py, c, c, 4.6f * s, 4.6f * s, 0));
      } else {
        const float ax = c, ay = c - 5.6f * s, bx = c + 5.4f * s, by = c + 4 * s, cx = c - 5.4f * s;
        d = std::min({segment_distance(px, py, ax, ay, bx, by), segment_distance(px, py, bx, by, cx, by),
                      segment_distance(px, py, cx, by, ax, ay)});
      }
      if (d < stroke) return kSymbol[glyph - kCross];
      return r > 9.9f * s ? kRim : kFace;
    }
    case kLeftStick: case kRightStick: {  // a thumbstick seen from above, marked L or R
      if (r > 11 * s) return kClear;
      if (r > 9.9f * s) return kRim;
      if (std::fabs(r - 7.6f * s) < 0.7f * s) return kRim;
      const char* letter = glyph == kLeftStick ? "L" : "R";
      if (text_distance(px, py, letter, c - 2.6f * s, c - 3.6f * s, 5.2f * s, 7.2f * s, 0) < stroke) return kInk;
      return kFace;
    }
    case kL2: case kR2: case kR1: {  // shoulder button: a rounded bar with its name
      const float d = rounded_rect(px, py, w / 2, c, w / 2 - 2 * s, 7.5f * s, 6 * s);
      if (d > 0) return kClear;
      const char* name = glyph == kL2 ? "L2" : glyph == kR2 ? "R2" : "R1";
      if (text_distance(px, py, name, w / 2 - 7 * s, c - 4.2f * s, 6 * s, 8.4f * s, 2 * s) < stroke) return kInk;
      return d > -1.1f * s ? kRim : kFace;
    }
    case kOptions: {  // a small pill with three lines
      const float d = rounded_rect(px, py, c, c, 7 * s, 10 * s, 3 * s);
      if (d > 0) return kClear;
      for (float y : {-4.f, 0.f, 4.f})
        if (segment_distance(px, py, c - 3.2f * s, c + y * s, c + 3.2f * s, c + y * s) < stroke) return kInk;
      return d > -1.1f * s ? kRim : kFace;
    }
    case kDpad: {  // four separate arrow pads
      float d = 1e9f;
      d = std::min(d, rounded_rect(px, py, c, c - 6 * s, 3.2f * s, 4.2f * s, 1.2f * s));
      d = std::min(d, rounded_rect(px, py, c, c + 6 * s, 3.2f * s, 4.2f * s, 1.2f * s));
      d = std::min(d, rounded_rect(px, py, c - 6 * s, c, 4.2f * s, 3.2f * s, 1.2f * s));
      d = std::min(d, rounded_rect(px, py, c + 6 * s, c, 4.2f * s, 3.2f * s, 1.2f * s));
      if (d > 0.9f * s) return kClear;
      return d > 0 ? kFace : Rgba{200, 200, 208, 1};
    }
  }
  return kClear;
}

// Our own drawing of a glyph into an atlas cell, 4x4 supersampled.
void draw_glyph(Glyph glyph, uint8_t* atlas, uint32_t stride, uint32_t w, uint32_t h) {
  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      Rgba sum{0, 0, 0, 0};
      for (int sy = 0; sy < 4; ++sy) {
        for (int sx = 0; sx < 4; ++sx) {
          const Rgba c = glyph_point(glyph, float(x) + (float(sx) + 0.5f) / 4, float(y) + (float(sy) + 0.5f) / 4,
                                     float(w), float(h));
          sum = {sum.r + c.r * c.a, sum.g + c.g * c.a, sum.b + c.b * c.a, sum.a + c.a};
        }
      }
      uint8_t* p = atlas + (size_t(y) * stride + x) * 4;
      if (sum.a == 0) {
        p[0] = p[1] = p[2] = p[3] = 0;
        continue;
      }
      p[0] = uint8_t(sum.r / sum.a), p[1] = uint8_t(sum.g / sum.a), p[2] = uint8_t(sum.b / sum.a);
      p[3] = uint8_t(255 * sum.a / 16);
    }
  }
}

}  // namespace

bool is_playstation(SDL_GamepadType type) {
  return type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
}

namespace {

bool playstation_connected() {
  int count = 0;
  SDL_JoystickID* pads = SDL_GetGamepads(&count);
  bool found = false;
  for (int i = 0; i < count && !found; ++i) {
    found = is_playstation(SDL_GetGamepadTypeForID(pads[i]));
  }
  SDL_free(pads);
  return found;
}

}  // namespace

Glyphs::Glyphs(const std::string& game_id) {
  for (const Atlas& a : kAtlases)
    if (game_id == a.game_id) atlas_ = &a;
  for (const WholeIcon& icon : kWholeIcons) {
    if (game_id != icon.game_id) continue;
    Replacement r{{icon.texture_hash, icon.tlut_hash, icon.width, icon.height, icon.format, icon.tlut_hash != 0},
                  std::vector<uint8_t>(size_t(icon.width) * icon.height * 4)};
    const uint32_t w = uint32_t(icon.width * icon.size), h = uint32_t(icon.height * icon.size);
    const uint32_t x = (icon.width - w) / 2, y = (icon.height - h) / 2;
    draw_glyph(icon.glyph, &r.rgba[(size_t(y) * icon.width + x) * 4], icon.width, w, h);
    replacements_.push_back(std::move(r));
  }
}

void Glyphs::texture_bound(const uint8_t* data, uint32_t width, uint32_t height, uint32_t format,
                           const uint8_t* tlut, uint32_t tlut_format) {
  // Aurora keys replacements on texture and palette contents, not on the palette format: decode with the format
  // that has the icons' transparency.
  if (!atlas_ || decoded_ || width != atlas_->width || height != atlas_->height || format != atlas_->format ||
      tlut_format != atlas_->tlut_format)
    return;
  const size_t bytes = size_t(width) * height;
  if (XXH64(data, bytes, 0) != atlas_->texture_hash) return;
  // The game changes this atlas's palette (fades): decode with the palette the replacement is keyed on, which
  // Aurora identifies by hashing the palette entries the texture uses.
  if (!max_index_) {
    min_index_ = *std::min_element(data, data + bytes);
    max_index_ = *std::max_element(data, data + bytes);
  }
  const uint8_t* used = tlut + 2 * min_index_;
  if (XXH64(used, size_t(max_index_ + 1 - min_index_) * 2, 0) != atlas_->tlut_hash) return;
  Replacement r{{atlas_->texture_hash, atlas_->tlut_hash, width, height, atlas_->format, true},
                decode_c8(data, width, height, tlut, tlut_format)};
  for (const Cell& cell : atlas_->cells) {
    const uint32_t x = cell.column * atlas_->cell, y = cell.row * atlas_->cell;
    draw_glyph(cell.glyph, &r.rgba[(size_t(y) * width + x) * 4], width, cell.columns * atlas_->cell, atlas_->cell);
  }
  decoded_ = true;
  replacements_.push_back(std::move(r));
  if (playstation_shown_) show(replacements_.back());  // PlayStation glyphs already on: add the atlas now
}

void Glyphs::update() {
  if (frames_++ % 30) return;  // controller changes are rare: look twice a second
  const bool playstation = mode_ == Mode::kAuto ? playstation_connected() : mode_ == Mode::kPlayStation;
  if (playstation == playstation_shown_) return;
  for (Replacement& r : replacements_) {
    if (playstation) {
      show(r);
    } else if (r.registration) {
      aurora::texture::unregister_replacement({r.registration, r.key});
      r.registration = 0;
    }
  }
  playstation_shown_ = playstation;
}

void Glyphs::show(Replacement& r) {
  aurora::texture::RawTextureReplacement raw{r.rgba, r.key.width, r.key.height, 1, GX_TF_RGBA8_PC,
                                             "PlayStation button glyphs"};
  r.registration = aurora::texture::register_replacement(r.key, raw).id;
}
