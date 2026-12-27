// From VBoyColor (GPL-3.0). Changed for EmuCoreD: gives the colours of the four shades instead of colouring pixels.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../video/shown.h"

// One color per Virtual Boy shade, in the core's own gamma-encoded 0-1
// space.
struct ShadeRgb
{
    float r, g, b;
};

// Per-shade colorization (the "multicolour" mode): instead of tinting the finished image by
// brightness, every pixel is colored by WHICH of the VB's 4 shades the game
// drew it with, so a game's dark/light/lightest layers each keep their own
// hue regardless of the brightness the game happens to use.
//
// Brightness then only drives fades, as one uniform dim of the whole palette
// toward the background color, taken from the brightest shade's current
// level (games fade by scaling all 3 shade brightnesses together):
//
//     color = lerp(palette[0], palette[shade], fade)
//
// so the 4 palette colors are exactly what's on screen at full brightness,
// in every game, and stay in proportion through fades. (Others
// dim each shade by its own brightness register, which needs per-shade
// scale factors tuned to a game's brightness settings.) One exception: a
// shade a game has switched fully off (brightness 0 - sometimes used to hide
// a layer) shows as background.
//
// Reads the shade index and fade level in the top byte of a shade - see shown.h.
class ShadeColorizer
{
public:
    // palette[0] = background (the VB's black), [1..3] = darkest to lightest
    // drawn shade. Rebuilds the lookup table - cheap (256 entries), but no
    // need to call it every frame.
    void SetPalette(const std::array<ShadeRgb, 4> &palette);

    // A gradient instead (5 stops, darkest
    // first): each drawn shade takes the gradient's color at the brightness
    // the game gives that shade - what Gradient mode shows at the game's full
    // brightness, so a game with a dim dark shade gets the gradient's deep
    // second stop too - and fades as one uniform dim toward the first stop,
    // like the per-shade palettes, so hues hold through fades instead of
    // sliding down the gradient. The shades' brightnesses are learnt from the
    // frames (Observe); until then they're taken as the usual 1/2, 3/4, 1.
    // referenceLevel: the game's full brightness (0-63, as the fade level in
    // the pixel tags), e.g. a color pack's; -1 = the brightest seen so far.
    void SetGradient(const std::array<ShadeRgb, 5> &stops, int referenceLevel = -1);
    bool IsGradient() const { return m_gradient; }
    // Gradient only: learns the shade brightnesses from both eyes; call once
    // for every new picture, before Color. Cheap: a sparse scan, and the table
    // is only rebuilt when something changed.
    void Observe(const VIP_Shown &shown);
    // How far a shade is toward its full color at a fade level (0-63) - the
    // factor Colorize uses.
    float Fade(int level) const;
    // The 4 colors as shown at full brightness (background, 3 shades).
    std::array<ShadeRgb, 4> Palette() const { return m_palette; }

    // The colour, B G R A, of a shade as VIP_Shown has it.
    uint32_t Color(uint32_t shade) const
    {
        // A shade switched fully off by the game (output 0) shows as
        // background, whatever the fade level says.
        uint32_t color;
        std::memcpy(&color, (shade & 0xFFFFFFu) ? m_lut[shade >> 24].data() : m_background.data(), 4);
        return color;
    }

private:
    void BuildGradient();

    // Indexed by the whole tag byte ([fade level][shade]) -> B,G,R,A bytes.
    std::array<std::array<uint8_t, 4>, 256> m_lut{};
    std::array<uint8_t, 4> m_background{};
    std::array<ShadeRgb, 4> m_palette{};
    // Gradient mode
    bool m_gradient = false;
    std::array<ShadeRgb, 5> m_stops{};
    int m_referenceLevel = -1, m_fixedReference = -1; // 1-63
    std::array<float, 4> m_shadeLuma{0.0f, 0.5f, 0.75f, 1.0f}; // each shade's brightness at the reference level, 0-1
};
