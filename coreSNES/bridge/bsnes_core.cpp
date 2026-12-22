// SPDX-License-Identifier: GPL-3.0-or-later
// Retain the pinned upstream frontend-independent ABI, with an explicit loaded
// acknowledgement: retro_load_game alone does not report a failed core load.
#include "target-libretro/libretro.cpp"
#include <vector>

extern "C" void emucored_bsnes_write_save(const char* path, const void* data, size_t size);

// Upstream truncates a save and then writes it byte by byte: a kill in between loses it.
// Collect the whole file and hand it over for an atomic write when the emulator closes it.
struct SaveFile : vfs::file {
    explicit SaveFile(string location) : path(location) {}
    ~SaveFile() { if (!bytes.empty()) emucored_bsnes_write_save(path.data(), bytes.data(), bytes.size()); }
    auto size() const -> uintmax override { return bytes.size(); }
    auto offset() const -> uintmax override { return position; }
    auto seek(intmax offset, index mode) -> void override {
        position = mode == index::absolute ? uintmax(offset) : position + offset;
    }
    auto read() -> uint8_t override { return position < bytes.size() ? bytes[position++] : 0; }
    auto write(uint8_t data) -> void override {
        if (position >= bytes.size()) bytes.resize(position + 1);
        bytes[position++] = data;
    }
    string path;
    std::vector<uint8_t> bytes;
    uintmax position = 0;
};

struct EmuCoreProgram : Program {
    auto open(uint id, string name, vfs::file::mode mode, bool required) -> shared_pointer<vfs::file> override {
        if (id == ::SuperFamicom::ID::SuperFamicom && (name == "save.ram" || name == "time.rtc" || name.endsWith(".data.ram"))) {
            string save_path;
            auto suffix = Location::suffix(base_name);
            auto base = Location::base(base_name.transform("\\", "/"));
            const string ext = name == "save.ram" ? string(".srm") :
                name == "time.rtc" ? string(".rtc") : string(".", name);
            const char *save = nullptr;
            if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &save) && save)
                save_path = { string(save).transform("\\", "/"), "/", base.trimRight(suffix, 1L), ext };
            else
                save_path = { base_name.trimRight(suffix, 1L), ext };
            if (mode == vfs::file::mode::write) return shared_pointer<vfs::file>{new SaveFile(save_path)};
            return vfs::fs::file::open(save_path, mode);
        }
        return Program::open(id, name, mode, required);
    }
};

extern "C" void emucored_bsnes_init() {
    audio_buffer_index = 0;
    audio_buffer_max = AUDIOBUFSIZE;
    emulator = new SuperFamicom::Interface;
    program = new EmuCoreProgram;
}
extern "C" void emucored_bsnes_deinit() {
    audio_buffer_index = 0;
    audio_buffer_max = AUDIOBUFSIZE;
    if (program) {
        delete program; // Program::~Program() already deletes emulator
        program = nullptr;
        emulator = nullptr;
    } else {
        delete emulator;
        emulator = nullptr;
    }
    Emulator::platform = nullptr;
}
extern "C" void emucored_bsnes_sync_audio_buffer() {
    audio_buffer_index = 0;
    audio_buffer_max = (emulator && emulator->loaded() && retro_get_region() == RETRO_REGION_NTSC)
        ? (SAMPLERATE / 60) * 2
        : AUDIOBUFSIZE;
}
extern "C" bool emucored_bsnes_loaded() { return emulator && emulator->loaded(); }
extern "C" void emucored_bsnes_save_sram() {
    if (emulator && emulator->loaded() && program) {
        program->save();
    }
}
// The mode in use after a game is loaded: a few games need the accurate one whatever is selected.
extern "C" bool emucored_bsnes_fast_mode(const char* name) {
    return emulator && emulator->configuration(name) == "true";
}
extern "C" bool emucored_bsnes_valid_cheat(const char* code) {
    string decoded(code); return decodeSNES(decoded);
}
extern "C" bool emucored_bsnes_load_game(const char* path) {
    retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) return false;
    emulator->configure("Audio/Frequency", SAMPLERATE);
    program->filterRender = &Filter::None::render;
    program->filterSize = &Filter::None::size;
    program->updateVideoPalette();
    flush_variables();
    program->superFamicom.location = string(path);
    // GET_SAVE_DIRECTORY already points at this game's stable identity hash.
    // The physical source may be renamed every time SAF/cache is refreshed.
    program->base_name = "game.sfc";
    program->load();
    if (!emulator->loaded()) return false;
    emulator->connect(SuperFamicom::ID::Port::Controller1, SuperFamicom::ID::Device::Gamepad);
    emulator->connect(SuperFamicom::ID::Port::Controller2, SuperFamicom::ID::Device::Gamepad);
    return true;
}
