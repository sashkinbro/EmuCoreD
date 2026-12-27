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

Picture::~Picture() { tile_tags_set_detail(TILE_TAGS_OFF); }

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

  tile_tags_set_detail(!shades_ || !renderer_.Active() ? TILE_TAGS_OFF : usePack ? TILE_TAGS_FULL : TILE_TAGS_KINDS);
  const std::vector<uint8_t> &cells = renderer_.FillCells();
  tile_tags_set_fill_cells(cells.empty() ? nullptr : cells.data());
  tile_tags_set_fill_mode(cells.empty() ? TILE_TAGS_FILLS_NONE : TILE_TAGS_FILLS_PACK);

  const bool wide = view_ == View::SideBySide || view_ == View::SideBySideTv || view_ == View::CrossEyed;
  const bool tall = view_ == View::TopBottom || view_ == View::TopBottomTv;
  width_ = wide ? kWide : kEye;
  height_ = tall ? 2 * kTall : kTall;
  out_.assign(static_cast<size_t>(width_) * height_, 0xFF000000u);
  coloured_.assign(static_cast<size_t>(kWide) * kTall, 0xFF000000u);
  drawn_ = 0;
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

uint32_t Picture::mixed(uint32_t left, uint32_t right) const {
  static const auto &screen = screenValues();
  const auto adds = [&](int table, uint32_t value) { return vld1q_s32(glasses_[table * 256 + (value & 0xFF)].data()); };
  const int32x4_t sum = vaddq_s32(vaddq_s32(vaddq_s32(adds(0, left), adds(1, left >> 8)), adds(2, left >> 16)),
                                  vaddq_s32(vaddq_s32(adds(3, right), adds(4, right >> 8)), adds(5, right >> 16)));
  const int32x4_t light = vminq_s32(vmaxq_s32(vrshrq_n_s32(sum, kFraction), vdupq_n_s32(0)), vdupq_n_s32((1 << kLightBits) - 1));
  return 0xFF000000u | static_cast<uint32_t>(screen[vgetq_lane_s32(light, 2)]) << 16 |
         static_cast<uint32_t>(screen[vgetq_lane_s32(light, 1)]) << 8 | screen[vgetq_lane_s32(light, 0)];
}

void Picture::mix() {
  struct Known { uint32_t left = 0, right = 0, mixed = 0; };
  std::array<Known, 256> known{}; // pictures have few colours
  known[0].mixed = mixed(0, 0);
  for (int y = 0; y < kTall; ++y) {
    const uint32_t *left = &coloured_[static_cast<size_t>(y) * kWide], *right = left + kEye;
    uint32_t *to = &out_[static_cast<size_t>(y) * kEye];
    for (int x = 0; x < kEye; ++x) {
      Known &pair = known[((left[x] * 0x9E3779B1u) ^ (right[x] * 0x85EBCA6Bu)) >> 24];
      if (pair.left != left[x] || pair.right != right[x]) pair = {left[x], right[x], mixed(left[x], right[x])};
      to[x] = pair.mixed;
    }
  }
}

const uint32_t *Picture::draw() {
  const VIP_Shown &shown = vb::shown();
  const bool byTile = shades_ && renderer_.Active(), same = shown.number == drawn_;
  drawn_ = shown.number;
  if (byTile ? renderer_.StillRight(same) : same) return out_.data();

  if (shades_ && colorizer_.IsGradient()) {
    colorizer_.Observe(shown);
    background_ = colorizer_.Palette()[0];
  }
  uint32_t colours[2][96][4];
  for (int eye = 0; eye < 2; ++eye)
    for (int g = 0; g < 96; ++g)
      for (int shade = 0; shade < 4; ++shade) {
        const uint32_t light = shown.shades[eye][g][shade];
        colours[eye][g][shade] = shades_ ? colorizer_.Color(light) : table_[light & 0xFF];
      }

  const bool glasses = view_ >= View::RedCyan;
  const unsigned eyes = view_ == View::Left ? 1 : view_ == View::Right ? 2 : 3;
  // Where each eye goes in the result.
  uint32_t at[2] = {0, 0};
  if (view_ == View::SideBySide || view_ == View::SideBySideTv) at[1] = kEye;
  if (view_ == View::CrossEyed) at[0] = kEye;
  if (view_ == View::TopBottom || view_ == View::TopBottomTv) at[1] = kEye * kTall;

  if (!byTile) {
    if (glasses) {
      uint32_t both[96][16];
      for (int g = 0; g < 96; ++g)
        for (int i = 0; i < 16; ++i) {
          const uint32_t left = colours[0][g][i & 3], right = colours[1][g][i >> 2];
          const bool known = g && !std::memcmp(colours[0][g], colours[0][g - 1], 16) && !std::memcmp(colours[1][g], colours[1][g - 1], 16);
          both[g][i] = known ? both[g - 1][i] : mixed(left, right);
        }
      VIP_PaintBoth(shown.eyes[0], shown.eyes[1], both, out_.data(), kEye);
      return out_.data();
    }
    for (int eye = 0; eye < 2; ++eye)
      if (eyes >> eye & 1) VIP_Paint(shown.eyes[eye], colours[eye], &out_[at[eye]], width_);
    return out_.data();
  }

  // A pack can take the colours of one eye from the other one, so both need room.
  const bool alone = eyes != 3 && renderer_.HasPack();
  if (!glasses && !alone) {
    renderer_.Paint(reinterpret_cast<uint8_t *>(out_.data()), shown, colours, static_cast<uint32_t>(width_), at, background_, eyes);
    return out_.data();
  }
  const uint32_t beside[2] = {0, kEye};
  renderer_.Paint(reinterpret_cast<uint8_t *>(coloured_.data()), shown, colours, kWide, beside, background_, eyes);
  if (glasses) mix();
  else
    for (int row = 0; row < kTall; ++row)
      std::memcpy(&out_[static_cast<size_t>(row) * kEye], &coloured_[static_cast<size_t>(row) * kWide + beside[eyes >> 1]], kEye * 4);
  return out_.data();
}
