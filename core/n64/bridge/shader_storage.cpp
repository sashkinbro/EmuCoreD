// SPDX-License-Identifier: GPL-3.0-or-later
// Linked into the libretro core, whose sources stay untouched. GLideN64 writes the shaders of a game
// only when the game is closed, so a session the system ends loses all of them. The class is declared
// here with just what is called: symbol names do not depend on the rest of it.
class CombinerInfo {
public:
    static CombinerInfo& get();
    void _saveShadersStorage() const;
};

// Named like the libretro calls because the core exports nothing else.
extern "C" __attribute__((visibility("default"))) void retro_emucored_save_shaders() {
    CombinerInfo::get()._saveShadersStorage();
}
