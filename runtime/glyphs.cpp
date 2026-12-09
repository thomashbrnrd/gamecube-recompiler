#include "glyphs.hpp"

#include <dolphin/gx.h>  // GXTexObj, used by aurora/texture.hpp
#include <aurora/texture.hpp>
#include <SDL3/SDL.h>
#include <xxhash.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

enum Face { kA, kB, kX, kY, kFaces };

}  // namespace

// Per game: the texture holding the button icons (identified by the same hashes as Aurora's replacement
// file names) and the 24x24 cell of each face button.
struct Glyphs::Atlas {
  const char* game_id;
  uint64_t texture_hash, tlut_hash;
  uint32_t width, height, format;
  uint32_t cell;
  uint32_t cells[kFaces][2];  // column, row
};

namespace {

constexpr Glyphs::Atlas kAtlases[] = {
    // Path of Radiance (EU): 768x216 C8 icon atlas; A, B, Y, X on the second row.
    {"GFEP01", 0x2c4541849bdc99d9ull, 0x7d2db2e06e5d7d35ull, 768, 216, GX_TF_C8, 24, {{7, 1}, {8, 1}, {11, 1}, {10, 1}}},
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

// Our own drawing of a PlayStation-style face button in a size x size cell: a dark round button with its
// coloured symbol, 4x4 supersampled.
void draw_button(Face face, uint8_t* atlas, uint32_t stride, uint32_t size) {
  static const uint8_t kColors[kFaces][3] = {{124, 166, 224}, {226, 88, 96}, {226, 140, 200}, {70, 196, 164}};
  const float s = float(size) / 24, c = float(size) / 2, stroke = 1.15f * s;
  for (uint32_t y = 0; y < size; ++y) {
    for (uint32_t x = 0; x < size; ++x) {
      float body = 0, rim = 0, mark = 0;
      for (int sy = 0; sy < 4; ++sy) {
        for (int sx = 0; sx < 4; ++sx) {
          const float px = float(x) + (float(sx) + 0.5f) / 4, py = float(y) + (float(sy) + 0.5f) / 4;
          const float r = std::hypot(px - c, py - c);
          if (r > 11.f * s) continue;
          body += 1;
          if (r > 9.9f * s) rim += 1;
          float d = 1e9f;
          switch (face) {
            case kA:  // cross
              d = std::min(segment_distance(px, py, c - 4.6f * s, c - 4.6f * s, c + 4.6f * s, c + 4.6f * s),
                           segment_distance(px, py, c + 4.6f * s, c - 4.6f * s, c - 4.6f * s, c + 4.6f * s));
              break;
            case kB:  // circle
              d = std::fabs(r - 5.f * s);
              break;
            case kX: {  // square
              const float h = 4.6f * s;
              d = std::min({segment_distance(px, py, c - h, c - h, c + h, c - h),
                            segment_distance(px, py, c + h, c - h, c + h, c + h),
                            segment_distance(px, py, c + h, c + h, c - h, c + h),
                            segment_distance(px, py, c - h, c + h, c - h, c - h)});
              break;
            }
            case kY: {  // triangle
              const float ax = c, ay = c - 5.6f * s, bx = c + 5.4f * s, by = c + 4.f * s, cx = c - 5.4f * s;
              d = std::min({segment_distance(px, py, ax, ay, bx, by), segment_distance(px, py, bx, by, cx, by),
                            segment_distance(px, py, cx, by, ax, ay)});
              break;
            }
            default:
              break;
          }
          if (d < stroke) mark += 1;
        }
      }
      uint8_t* p = atlas + (size_t(y) * stride + x) * 4;
      const float a = body / 16, m = body > 0 ? mark / body : 0, e = body > 0 ? rim / body : 0;
      for (int ch = 0; ch < 3; ++ch) {
        const float base = 34 + 60 * e;  // dark face, lighter edge
        p[ch] = uint8_t(base + (kColors[face][ch] - base) * m);
      }
      p[3] = uint8_t(255 * a);
    }
  }
}

bool playstation_connected() {
  int count = 0;
  SDL_JoystickID* pads = SDL_GetGamepads(&count);
  bool found = false;
  for (int i = 0; i < count && !found; ++i) {
    const SDL_GamepadType type = SDL_GetGamepadTypeForID(pads[i]);
    found = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
  }
  SDL_free(pads);
  return found;
}

}  // namespace

Glyphs::Glyphs(const std::string& game_id) {
  for (const Atlas& a : kAtlases)
    if (game_id == a.game_id) atlas_ = &a;
}

void Glyphs::texture_bound(const uint8_t* data, uint32_t width, uint32_t height, uint32_t format,
                           const uint8_t* tlut, uint32_t tlut_format) {
  if (!atlas_ || decoded_ || width != atlas_->width || height != atlas_->height || format != atlas_->format) return;
  if (XXH64(data, size_t(width) * height, 0) != atlas_->texture_hash) return;
  playstation_ = decode_c8(data, width, height, tlut, tlut_format);
  for (int face = 0; face < kFaces; ++face) {
    const uint32_t x = atlas_->cells[face][0] * atlas_->cell, y = atlas_->cells[face][1] * atlas_->cell;
    draw_button(Face(face), &playstation_[(size_t(y) * width + x) * 4], width, atlas_->cell);
  }
  decoded_ = true;
  frames_ = 0;  // decide at the next frame
}

void Glyphs::update() {
  if (!decoded_ || frames_++ % 30) return;  // controller changes are rare: look twice a second
  // PPC_GLYPHS=playstation or =original overrides detection (tests, personal preference).
  static const char* force = std::getenv("PPC_GLYPHS");
  const bool playstation = force ? std::string(force) == "playstation" : playstation_connected();
  if (playstation != playstation_shown_) apply(playstation);
}

void Glyphs::apply(bool playstation) {
  aurora::texture::TextureSourceKey key{atlas_->texture_hash, atlas_->tlut_hash, atlas_->width, atlas_->height,
                                        atlas_->format, true};
  if (playstation) {
    aurora::texture::RawTextureReplacement raw{playstation_, atlas_->width, atlas_->height, 1, GX_TF_RGBA8_PC,
                                               "PlayStation face buttons"};
    registration_ = aurora::texture::register_replacement(key, raw).id;
  } else if (registration_) {
    aurora::texture::unregister_replacement({registration_, key});
    registration_ = 0;
  }
  playstation_shown_ = playstation;
}
