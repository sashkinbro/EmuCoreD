// SPDX-License-Identifier: GPL-3.0-or-later
// A colour pack for any game, made of the tiles it draws and invented colours: every way a pack can colour a pixel.
#pragma once
#include <cstdint>
#include <vector>

class Drawn {
public:
  Drawn();
  ~Drawn();
  Drawn(const Drawn &) = delete;
  Drawn &operator=(const Drawn &) = delete;
  /** The tiles of the picture shown now; the colours by layer must be on. */
  void look();
  std::vector<uint8_t> pack() const;

private:
  struct Seen;
  Seen *seen_;
};
