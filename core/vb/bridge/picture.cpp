// SPDX-License-Identifier: GPL-3.0-or-later
#include "picture.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "colour/ColorSchemes.h"
#include "colour/tile_tags.h"
#include "machine/machine.h"

#include <arm_neon.h>

namespace {
constexpr int kEye = vb::kEyeWidth, kWide = vb::kWidth, kTall = vb::kHeight;

template <size_t N> int indexOf(const char *const (&names)[N], const std::string &value) {
  for (size_t i = 0; i < N; ++i)
    if (value == names[i]) return static_cast<int>(i);
  return -1;
}
// In the order of the enums and of ColorSchemes.h.
constexpr const char *kModes[] = {"game", "auto", "multicolor", "gradient", "tint"};
constexpr const char *kViews[] = {"left", "right", "side_by_side", "side_by_side_tv", "cross_eyed",
                                  "top_bottom", "top_bottom_tv", "red_cyan", "green_magenta", "amber_blue"};
constexpr const char *kPalettes[] = {"arcade", "neon", "candy", "fire_leaf", "tropical", "retro_pc", "jade", "ocean",
                                     "sunset", "ember", "frost", "toxic", "lcd_light", "lcd_dark", "super_warm", "paper"};
constexpr const char *kGradientIds[] = {"jade", "ocean", "sunset", "ember", "frost", "toxic"};
constexpr const char *kTintIds[] = {"red", "orange", "yellow", "lime", "green", "mint", "sky", "cyan", "lavender", "white", "coral"};
static_assert(std::size(kPalettes) == ColorSchemes::kMulticolorCount);
static_assert(std::size(kGradientIds) == ColorSchemes::kGradientCount);
static_assert(std::size(kTintIds) == ColorSchemes::kTintCount);
constexpr int kWhiteTint = 9;

ShadeRgb rgb(const ColorSchemes::Rgb &c) { return {c.r, c.g, c.b}; }
std::array<ShadeRgb, 5> stopsOf(int gradient) {
  std::array<ShadeRgb, 5> stops{};
  for (int i = 0; i < 5; ++i) stops[i] = rgb(ColorSchemes::kGradients[gradient][i]);
  return stops;
}
uint32_t pixel(float r, float g, float b) {
  const auto byte = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
  return 0xFF000000u | byte(r) << 16 | byte(g) << 8 | byte(b);
}
std::string lower(std::string text) {
  for (char &c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}
} // namespace

Picture::~Picture() { tile_tags_set_enabled(false); }

Picture::Game Picture::Game::of(const std::vector<uint8_t> &rom, const std::string &name) {
  Game game{TileColorPack::Crc32(rom.data(), rom.size()), static_cast<uint32_t>(rom.size()), "", name};
  constexpr size_t kCodeFromEnd = 0x205;
  if (rom.size() >= kCodeFromEnd) game.code.assign(rom.end() - kCodeFromEnd, rom.end() - kCodeFromEnd + 4);
  return game;
}

/** "Some Game (Japan) [T-En by A & B v1.0]" and "some game" are the same: small letters and digits outside brackets. */
static std::string plainTitle(const std::string &title) {
  std::string plain;
  int inside = 0;
  for (const char c : title) {
    if (c == '(' || c == '[') ++inside;
    else if (c == ')' || c == ']') inside = std::max(0, inside - 1);
    else if (!inside && std::isalnum(static_cast<unsigned char>(c))) plain += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return plain;
}

void Picture::setGame(const Game &game, const std::vector<uint8_t> &own, const BuiltIn &builtIn) {
  crc_ = game.crc;
  name_ = lower(game.name);
  if (!pack_.Deserialize(own) || pack_.Empty()) {
    pack_.Clear();
    // Lines of "CRC-32, size, file, first three characters of the game code or -, title". Exactly this ROM first. Then a
    // changed one, a translation as a rule: it keeps the code of the game or its title.
    const std::vector<uint8_t> index = builtIn("index.txt");
    std::string byCode, byTitle, file;
    for (auto at = index.begin(); at != index.end() && file.empty();) {
      const auto end = std::find(at, index.end(), '\n');
      const std::string line(at, end);
      at = end == index.end() ? end : end + 1;
      unsigned crc = 0, size = 0;
      char lineFile[64] = {}, code[8] = {};
      int titleAt = 0;
      if (std::sscanf(line.c_str(), "%x %u %63s %7s %n", &crc, &size, lineFile, code, &titleAt) < 4) continue;
      if (crc == game.crc && size == game.size) file = lineFile;
      if (byCode.empty() && std::string(code).size() == 3 && game.code.compare(0, 3, code) == 0) byCode = lineFile;
      const std::string title = titleAt ? plainTitle(line.substr(static_cast<size_t>(titleAt))) : "";
      if (byTitle.empty() && !title.empty() && title == plainTitle(game.name)) byTitle = lineFile;
    }
    if (file.empty()) file = byCode.empty() ? byTitle : byCode;
    if (file.empty() || !pack_.Deserialize(builtIn(file))) pack_.Clear();
  }
  apply();
}

bool Picture::setOption(const std::string &key, const std::string &value) {
  const auto choose = [&](const auto &names, auto &field) {
    const int index = indexOf(names, value);
    if (index < 0) return false;
    field = static_cast<std::decay_t<decltype(field)>>(index);
    return true;
  };
  bool known = false;
  if (key == "colour_mode") known = choose(kModes, mode_);
  else if (key == "colour_palette") known = choose(kPalettes, palette_);
  else if (key == "colour_gradient") known = choose(kGradientIds, gradient_);
  else if (key == "colour_tint") known = choose(kTintIds, tint_);
  else if (key == "view_mode") known = choose(kViews, view_);
  else if (key == "colour_packs" && (value == "true" || value == "false")) {
    packs_ = value == "true";
    known = true;
  }
  if (known) apply();
  return known;
}

double Picture::aspect() const {
  return view_ == View::SideBySideTv || view_ == View::TopBottomTv ? static_cast<double>(kEye) / kTall : 0;
}

void Picture::apply() {
  int multicolor = -1, gradient = -1;
  switch (mode_) {
  case Mode::Game: {
    multicolor = ColorSchemes::kAutoColors;
    const ColorSchemes::Suggestion *found = nullptr;
    for (const auto &s : ColorSchemes::kSuggestions)
      if (s.crc == crc_) found = &s;
    if (!found)
      for (const auto &s : ColorSchemes::kSuggestions)
        if (!found && name_.find(s.nameContains) != std::string::npos) found = &s;
    if (found) {
      multicolor = found->multicolor;
      gradient = found->gradient;
    }
    break;
  }
  case Mode::Auto: multicolor = ColorSchemes::kAutoColors; break;
  case Mode::Multicolor: multicolor = palette_; break;
  case Mode::Gradient: gradient = gradient_; break;
  case Mode::Tint: break;
  }
  shades_ = multicolor >= 0;
  const bool automatic = multicolor == ColorSchemes::kAutoColors;
  const bool usePack = shades_ && packs_ && !pack_.Empty();
  renderer_.SetAutoColors(automatic);
  renderer_.SetPack(usePack ? &pack_ : nullptr);
  renderer_.SetPackShown(true);
  const bool glasses = view_ >= View::RedCyan;
  if (shades_) {
    std::array<ShadeRgb, 4> palette{};
    const int fromGradient = automatic ? -1 : ColorSchemes::GradientOfMulticolor(multicolor);
    if (fromGradient >= 0) {
      colorizer_.SetGradient(stopsOf(fromGradient), usePack ? pack_.ReferenceLevel() : -1);
    } else {
      for (int i = 0; i < 4; ++i)
        palette[i] = automatic ? ShadeRgb{AutoColors::kBase[i][0] / 255.0f, AutoColors::kBase[i][1] / 255.0f, AutoColors::kBase[i][2] / 255.0f}
                               : rgb(ColorSchemes::kMulticolor[multicolor].s[i]);
      colorizer_.SetPalette(palette);
    }
    background_ = colorizer_.Palette()[0];
  } else if (gradient >= 0) {
    const auto stops = stopsOf(gradient);
    buildTable(&stops, {});
  } else {
    // Coloured glasses pass a colour to one eye only: a tint would leave the other one in the dark.
    buildTable(nullptr, rgb(ColorSchemes::kTints[glasses ? kWhiteTint : tint_]));
  }
  if (glasses) buildGlasses();

  const bool tags = shades_ && renderer_.Active();
  if (tags != tile_tags_is_enabled()) tile_tags_set_enabled(tags);
  const std::vector<uint8_t> &cells = renderer_.FillCells();
  tile_tags_set_fill_cells(cells.empty() ? nullptr : cells.data());
  tile_tags_set_fill_mode(cells.empty() ? TILE_TAGS_FILLS_NONE : TILE_TAGS_FILLS_PACK);

  const bool wide = view_ == View::SideBySide || view_ == View::SideBySideTv || view_ == View::CrossEyed;
  const bool tall = view_ == View::TopBottom || view_ == View::TopBottomTv;
  width_ = wide ? kWide : kEye;
  height_ = tall ? 2 * kTall : kTall;
  out_.assign(static_cast<size_t>(width_) * height_, 0xFF000000u);
  coloured_.assign(static_cast<size_t>(kWide) * kTall, 0xFF000000u);
}

void Picture::buildTable(const std::array<ShadeRgb, 5> *stops, ShadeRgb tint) {
  for (int v = 0; v < 256; ++v) {
    const float light = v / 255.0f;
    if (!stops) {
      table_[v] = pixel(tint.r * light, tint.g * light, tint.b * light);
      continue;
    }
    const float at = light * 4;
    const int from = std::clamp(static_cast<int>(at), 0, 3);
    const ShadeRgb &a = (*stops)[from], &b = (*stops)[from + 1];
    const float part = at - from;
    table_[v] = pixel(a.r + (b.r - a.r) * part, a.g + (b.g - a.g) * part, a.b + (b.b - a.b) * part);
  }
}

namespace {
constexpr int kLightBits = 12, kFraction = 8; // linear light as 0..4095, with 8 bits more while adding up
const std::array<uint8_t, 1 << kLightBits> &screenValues() {
  static const auto table = [] {
    std::array<uint8_t, 1 << kLightBits> t{};
    for (size_t i = 0; i < t.size(); ++i) {
      const float c = static_cast<float>(i) / (t.size() - 1);
      const float s = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
      t[i] = static_cast<uint8_t>(std::lround(std::clamp(s, 0.0f, 1.0f) * 255.0f));
    }
    return t;
  }();
  return table;
}
// Dubois' least-squares matrices for coloured glasses: [eye][out R, G, B][in R, G, B], in linear light.
constexpr float kGlasses[3][2][3][3] = {
    {{{0.4561f, 0.500484f, 0.176381f}, {-0.0400822f, -0.0378246f, -0.0157589f}, {-0.0152161f, -0.0205971f, -0.00546856f}},
     {{-0.0434706f, -0.0879388f, -0.00155529f}, {0.378476f, 0.73364f, -0.0184503f}, {-0.0721527f, -0.112961f, 1.2264f}}},
    {{{-0.062f, -0.158f, -0.039f}, {0.284f, 0.668f, 0.143f}, {-0.015f, -0.027f, 0.021f}},
     {{0.529f, 0.705f, 0.024f}, {-0.016f, -0.015f, -0.065f}, {0.009f, 0.075f, 0.937f}}},
    {{{1.062f, -0.205f, 0.299f}, {-0.026f, 0.908f, 0.068f}, {-0.038f, -0.173f, 0.022f}},
     {{-0.016f, -0.123f, -0.017f}, {0.006f, 0.062f, -0.017f}, {0.094f, 0.185f, 0.911f}}}};
} // namespace

void Picture::buildGlasses() {
  const auto &matrix = kGlasses[static_cast<int>(view_) - static_cast<int>(View::RedCyan)];
  glasses_.resize(2 * 3 * 256);
  for (int eye = 0; eye < 2; ++eye)
    for (int in = 0; in < 3; ++in)
      for (int v = 0; v < 256; ++v) {
        const float c = v / 255.0f;
        const float light = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        auto &adds = glasses_[(eye * 3 + in) * 256 + v];
        for (int out = 0; out < 3; ++out)
          adds[out] = static_cast<int32_t>(std::lround(matrix[eye][2 - out][2 - in] * light * (((1 << kLightBits) - 1) << kFraction)));
        adds[3] = 0;
      }
}

void Picture::mix() {
  const auto &screen = screenValues();
  const auto *left = reinterpret_cast<const uint8_t *>(coloured_.data());
  const int32x4_t top = vdupq_n_s32((1 << kLightBits) - 1);
  const auto adds = [&](int table, uint8_t value) { return vld1q_s32(glasses_[table * 256 + value].data()); };
  for (int y = 0; y < kTall; ++y) {
    const uint8_t *l = left + static_cast<size_t>(y) * kWide * 4, *r = l + kEye * 4;
    uint32_t *to = &out_[static_cast<size_t>(y) * kEye];
    uint32_t seenLeft = ~0u, seenRight = ~0u, last = 0; // most neighbours are alike
    for (int x = 0; x < kEye; ++x, l += 4, r += 4) {
      uint32_t a, b;
      std::memcpy(&a, l, 4);
      std::memcpy(&b, r, 4);
      if (a != seenLeft || b != seenRight) {
        const int32x4_t sum = vaddq_s32(vaddq_s32(vaddq_s32(adds(0, l[0]), adds(1, l[1])), adds(2, l[2])),
                                        vaddq_s32(vaddq_s32(adds(3, r[0]), adds(4, r[1])), adds(5, r[2])));
        const int32x4_t light = vminq_s32(vmaxq_s32(vrshrq_n_s32(sum, kFraction), vdupq_n_s32(0)), top);
        last = 0xFF000000u | static_cast<uint32_t>(screen[vgetq_lane_s32(light, 2)]) << 16 |
               static_cast<uint32_t>(screen[vgetq_lane_s32(light, 1)]) << 8 | screen[vgetq_lane_s32(light, 0)];
        seenLeft = a;
        seenRight = b;
      }
      to[x] = last;
    }
  }
}

void Picture::colour(const uint32_t *raw, unsigned eyes) {
  const int from = eyes & 1 ? 0 : kEye, count = eyes == 3 ? kWide : kEye;
  if (!shades_) {
    for (int y = 0; y < kTall; ++y) {
      const uint32_t *in = raw + static_cast<size_t>(y) * kWide + from;
      uint32_t *to = &coloured_[static_cast<size_t>(y) * kWide + from];
      for (int x = 0; x < count; ++x) to[x] = table_[in[x] & 0xFF];
    }
    return;
  }
  const auto *bytes = reinterpret_cast<const uint8_t *>(raw);
  if (colorizer_.IsGradient()) {
    colorizer_.Observe(bytes, kWide, kTall, kWide * 4);
    background_ = colorizer_.Palette()[0];
  }
  // A right picture can take its colours from the left one.
  const bool both = eyes == 3 || (eyes == 2 && renderer_.Active());
  if (both) colorizer_.Colorize(bytes, reinterpret_cast<uint8_t *>(coloured_.data()), static_cast<size_t>(kWide) * kTall);
  else
    for (int y = 0; y < kTall; ++y) {
      const size_t at = static_cast<size_t>(y) * kWide + from;
      colorizer_.Colorize(reinterpret_cast<const uint8_t *>(raw + at), reinterpret_cast<uint8_t *>(&coloured_[at]), kEye);
    }
  if (renderer_.Active()) {
    const uint32_t offset[2] = {0, kEye};
    renderer_.Paint(reinterpret_cast<uint8_t *>(coloured_.data()), bytes, kWide, offset, background_, eyes);
  }
}

const uint32_t *Picture::draw(const uint32_t *raw) {
  const auto copy = [&](int eye, int x, int y) {
    for (int row = 0; row < kTall; ++row)
      std::memcpy(&out_[static_cast<size_t>(y + row) * width_ + x], &coloured_[static_cast<size_t>(row) * kWide + eye * kEye], kEye * 4);
  };
  colour(raw, view_ == View::Left ? 1 : view_ == View::Right ? 2 : 3);
  switch (view_) {
  case View::Left: copy(0, 0, 0); break;
  case View::Right: copy(1, 0, 0); break;
  case View::SideBySide:
  case View::SideBySideTv: return coloured_.data();
  case View::CrossEyed: copy(1, 0, 0); copy(0, kEye, 0); break;
  case View::TopBottom:
  case View::TopBottomTv: copy(0, 0, 0); copy(1, 0, kTall); break;
  default: mix(); break;
  }
  return out_.data();
}
