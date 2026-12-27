// SPDX-License-Identifier: GPL-3.0-or-later
// From the four shades both eyes see to the picture on the screen: the colours, and how the eyes are laid out.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "colour/ColorPackRenderer.h"
#include "colour/ShadeColorizer.h"
#include "colour/TileColorPack.h"

class Picture {
public:
  enum class View { Left, Right, SideBySide, SideBySideTv, CrossEyed, TopBottom, TopBottomTv, RedCyan, GreenMagenta, AmberBlue };
  enum class Mode { Game, Auto, Multicolor, Gradient, Tint };
  /** A file of the packs that come with the app; empty if there is none. */
  using BuiltIn = std::function<std::vector<uint8_t>(const std::string &)>;

  struct Game {
    uint32_t crc = 0, size = 0;
    std::string code; // the four characters in the header, for example VABJ
    std::string name; // of the file, without the extension
    static Game of(const std::vector<uint8_t> &rom, const std::string &name);
  };
  /** A new game: finds its colour pack. own: a pack the player put beside the game. */
  void setGame(const Game &game, const std::vector<uint8_t> &own, const BuiltIn &builtIn);
  ~Picture();

  /** The options colour_mode, colour_palette, colour_gradient, colour_tint, colour_packs and view_mode. */
  bool setOption(const std::string &key, const std::string &value);

  /** What vb::shown() shows now, once for every frame. The result, B G R A, stays until the next call. */
  const uint32_t *draw();
  int width() const { return width_; }
  int height() const { return height_; }
  /** Shape of the picture where the eyes are squeezed to half (3D televisions), otherwise 0: as its pixels say. */
  double aspect() const;
  bool hasPack() const { return !pack_.Empty(); }

private:
  void apply();
  void buildTable(const std::array<ShadeRgb, 5> *stops, ShadeRgb tint);
  void buildGlasses();
  uint32_t mixed(uint32_t left, uint32_t right) const;
  void mix();

  Mode mode_ = Mode::Game;
  int palette_ = 0, gradient_ = 0, tint_ = 0;
  bool packs_ = true;
  View view_ = View::Left;

  uint32_t crc_ = 0;
  std::string name_; // lower case
  TileColorPack pack_;
  ColorPackRenderer renderer_;
  ShadeColorizer colorizer_;
  ShadeRgb background_{};
  bool shades_ = false;          // coloured by shade or by tile, otherwise by brightness
  std::array<uint32_t, 256> table_{}; // brightness -> pixel
  std::vector<uint32_t> coloured_, out_; // both eyes before they are mixed or one is chosen; the result
  uint64_t drawn_ = 0;                   // the number of the picture in there, 0: none in these colours
  int width_ = 384, height_ = 224;
  // Per eye and colour channel (B, G, R): what a value adds to the B, G and R of the mixed picture, in linear light.
  std::vector<std::array<int32_t, 4>> glasses_;
};
