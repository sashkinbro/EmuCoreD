// Copyright 2020-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <chrono>
#include <cstring>
#include <istream>
#include <ostream>
#include <thread>
#include <utility>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif
#include <cryptopp/hex.h>
#include <cryptopp/sha.h>
#include <fmt/ranges.h>
#include "common/archives.h"
#include "common/file_util.h"
#include "common/scope_exit.h"
#include "common/logging/log.h"
#include "common/scm_rev.h"
#include "common/swap.h"
#include "common/zstd_stream.h"
#include "core/core.h"
#include "core/loader/loader.h"
#include "core/movie.h"
#include "core/savestate.h"
#include "network/network.h"

namespace Core {

#pragma pack(push, 1)
struct CSTHeader {
    std::array<u8, 4> filetype{};    /// Unique Identifier to check the file type (always "CST"0x1B)
    u64_le program_id{};             /// ID of the ROM being executed. Also called title_id
    std::array<u8, 20> revision{};   /// Git hash of the revision this savestate was created with
    u64_le time{};                   /// The time when this save state was created
    std::array<u8, 20> build_name{}; /// The build name (Canary/Nightly) with the version number
    u32_le zero{};                   /// Should be zero, just in case.
    std::array<u8, 20> build_version{}; /// Latest build version, used as compatibility.
    u32_le zero_2{};                    /// Should be zero, just in case.

    u32_le state_format{};              /// Layout of the state, 0 before the DSP followed the firmware.

    std::array<u8, 164> reserved{}; /// Make heading 256 bytes so it has consistent size
};
static_assert(sizeof(CSTHeader) == 256, "CSTHeader should be 256 bytes");
#pragma pack(pop)

/// Raised whenever states of the previous layout cannot be read any more.
constexpr u32 CurrentStateFormat = 1;

constexpr std::array<u8, 4> header_magic_bytes{{'C', 'S', 'T', 0x1B}};

static std::array<u8, 20> CurrentStateRevision() {
    std::array<u8, 20> result{};
    const std::string revision{Common::g_scm_rev};
    const bool is_git_revision = revision.size() == 40 &&
        std::all_of(revision.begin(), revision.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        });
    if (is_git_revision) {
        std::string bytes;
        CryptoPP::StringSource source(revision, true,
            new CryptoPP::HexDecoder(new CryptoPP::StringSink(bytes)));
        std::copy(bytes.begin(), bytes.end(), result.begin());
    } else {
        // Vendored/source-archive builds can have GIT_REV=UNKNOWN. Never copy
        // 20 bytes out of an empty HexDecoder result, or reject our own buffers.
        const auto identity = fmt::format("{}|{}|{}|{}", revision, Common::g_build_fullname,
                                          Common::g_build_version, Common::g_build_date);
        CryptoPP::SHA1 hash;
        hash.CalculateDigest(result.data(), reinterpret_cast<const u8*>(identity.data()), identity.size());
    }
    return result;
}

static std::string GetSaveStatePath(u64 program_id, u64 movie_id, u32 slot) {
    if (movie_id) {
        return fmt::format("{}{:016X}.movie{:016X}.{:02d}.cst",
                           FileUtil::GetUserPath(FileUtil::UserPath::StatesDir), program_id,
                           movie_id, slot);
    } else {
        return fmt::format("{}{:016X}.{:02d}.cst",
                           FileUtil::GetUserPath(FileUtil::UserPath::StatesDir), program_id, slot);
    }
}

static bool ValidateSaveState(const CSTHeader& header, SaveStateInfo& info, u64 program_id,
                              u64 movie_id) {
    const auto path = GetSaveStatePath(program_id, movie_id, info.slot);
    if (header.filetype != header_magic_bytes) {
        LOG_WARNING(Core, "Invalid save state file {}", path);
        return false;
    }
    info.time = header.time;

    if (header.program_id != program_id) {
        LOG_WARNING(Core, "Save state file isn't for the current game {}", path);
        return false;
    }
    if (header.state_format != CurrentStateFormat) {
        LOG_WARNING(Core, "Save state file is from an older version {}", path);
        return false;
    }
    const std::string build_name =
        header.zero == 0 ? reinterpret_cast<const char*>(header.build_name.data()) : "";
    const std::string build_version =
        header.zero_2 == 0 ? reinterpret_cast<const char*>(header.build_version.data()) : "";

    if (header.revision == CurrentStateRevision()) {
        info.status = SaveStateInfo::ValidationStatus::OK;
    } else {
        info.build_name = build_name;
        info.build_version = build_version;

        info.status = Common::g_build_version == info.build_version
                          ? SaveStateInfo::ValidationStatus::RevisionMismatch
                          : SaveStateInfo::ValidationStatus::BuildMismatch;
    }
    return true;
}

std::vector<SaveStateInfo> ListSaveStates(u64 program_id, u64 movie_id) {
    std::vector<SaveStateInfo> result;
    result.reserve(SaveStateSlotCount);
    for (u32 slot = 0; slot <= SaveStateSlotCount; ++slot) {
        const auto path = GetSaveStatePath(program_id, movie_id, slot);
        if (!FileUtil::Exists(path)) {
            continue;
        }

        SaveStateInfo info;
        info.slot = slot;

        FileUtil::IOFile file(path, "rb");
        if (!file) {
            LOG_ERROR(Core, "Could not open file {}", path);
            continue;
        }
        CSTHeader header;
        if (file.GetSize() < sizeof(header)) {
            LOG_ERROR(Core, "File too small {}", path);
            continue;
        }
        if (file.ReadBytes(&header, sizeof(header)) != sizeof(header)) {
            LOG_ERROR(Core, "Could not read from file {}", path);
            continue;
        }
        if (!ValidateSaveState(header, info, program_id, movie_id)) {
            continue;
        }

        result.emplace_back(std::move(info));
    }
    return result;
}

SaveStateInfo GetSaveStateInfo(u64 program_id, u64 movie_id, u32 slot) {
    SaveStateInfo info{};
    info.slot = std::numeric_limits<u32>::max();

    const auto path = GetSaveStatePath(program_id, movie_id, slot);
    if (!FileUtil::Exists(path)) {
        return info;
    }

    FileUtil::IOFile file(path, "rb");
    if (!file) {
        LOG_ERROR(Core, "Could not open file {}", path);
        return info;
    }
    CSTHeader header;
    if (file.GetSize() < sizeof(header)) {
        LOG_ERROR(Core, "File too small {}", path);
        return info;
    }
    if (file.ReadBytes(&header, sizeof(header)) != sizeof(header)) {
        LOG_ERROR(Core, "Could not read from file {}", path);
        return info;
    }
    if (ValidateSaveState(header, info, program_id, movie_id)) {
        info.slot = slot;
    }
    return info;
}

static CSTHeader MakeHeader(u64 title_id) {
    CSTHeader header{};
    header.filetype = header_magic_bytes;
    header.program_id = title_id;
    header.state_format = CurrentStateFormat;
    header.revision = CurrentStateRevision();
    header.time = std::chrono::duration_cast<std::chrono::seconds>(
                      std::chrono::system_clock::now().time_since_epoch())
                      .count();
    const std::string build_fullname = Common::g_build_fullname;
    std::memset(header.build_name.data(), 0, sizeof(header.build_name));
    std::memcpy(header.build_name.data(), build_fullname.c_str(),
                std::min(build_fullname.length(), sizeof(header.build_name) - 1));

    const std::string build_version = Common::g_build_version;
    std::memset(header.build_version.data(), 0, sizeof(header.build_version));
    std::memcpy(header.build_version.data(), build_version.c_str(),
                std::min(build_version.length(), sizeof(header.build_version) - 1));
    return header;
}

using Common::Compression::ZstdReader;
using Common::Compression::ZstdWriter;

/// Serializes right into the compressor: the console's whole memory is never copied.
static void WriteState(const System& system, ZstdWriter::Sink sink) {
    ZstdWriter writer{std::move(sink)};
    std::ostream stream{&writer};
    {
        oarchive archive{stream};
        archive&system;
    }
    if (!writer.Finish()) {
        throw std::runtime_error("Could not write the state");
    }
}

static void ReadState(System& system, ZstdReader::Source source) {
    ZstdReader reader{std::move(source)};
    std::istream stream{&reader};
    iarchive archive{stream};
    archive&system;
}

/// The data reaches the storage itself in the background: the game does not wait for it.
static void SyncLater(const std::string& path) {
#ifndef _WIN32
    std::thread{[path] {
        const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (file >= 0) {
            fsync(file);
            close(file);
        }
    }}.detach();
#endif
}

void System::SaveState(u32 slot) const {
    if (app_loader) {
        if (!app_loader->SupportsSaveStates()) {
            throw std::runtime_error("The current app loader doesn't support save states");
        }
    }

    const u64 movie_id = movie.GetCurrentMovieID();
    const auto path = GetSaveStatePath(title_id, movie_id, slot);
    if (!FileUtil::CreateFullPath(path)) {
        throw std::runtime_error("Could not create path " + path);
    }

    // Readers must see either the previous complete slot or the new complete
    // slot. Never expose a partially written compressed stream as a saved game.
    const auto pending_path = path + ".pending";
    SCOPE_EXIT({
        if (FileUtil::Exists(pending_path)) {
            FileUtil::Delete(pending_path);
        }
    });
    FileUtil::IOFile file(pending_path, "wb");
    if (!file) {
        throw std::runtime_error("Could not open file " + path);
    }

    const CSTHeader header = MakeHeader(title_id);
    if (file.WriteBytes(&header, sizeof(header)) != sizeof(header)) {
        throw std::runtime_error("Could not write to file " + path);
    }
    WriteState(*this, [&file](std::span<const char> part) {
        return file.WriteBytes(part.data(), part.size()) == part.size();
    });
    if (!file.Flush() || !file.Close()) {
        throw std::runtime_error("Could not finish writing file " + path);
    }
    if (!FileUtil::Rename(pending_path, path)) {
        throw std::runtime_error("Could not publish save state " + path);
    }
    SyncLater(path);
}

void System::LoadState(u32 slot) {
    if (app_loader) {
        if (!app_loader->SupportsSaveStates()) {
            throw std::runtime_error("The current app loader doesn't support save states");
        }
    }
    auto room_member = Network::GetRoomMember().lock();
    if (room_member && room_member->IsConnected()) {
        throw std::runtime_error("Unable to load while connected to multiplayer");
    }

    const u64 movie_id = movie.GetCurrentMovieID();
    const auto path = GetSaveStatePath(title_id, movie_id, slot);

    FileUtil::IOFile file(path, "rb");

    // load header
    CSTHeader header;
    if (file.ReadBytes(&header, sizeof(header)) != sizeof(header)) {
        throw std::runtime_error("Could not read from file at " + path);
    }

    // validate header
    SaveStateInfo info;
    info.slot = slot;
    if (!ValidateSaveState(header, info, title_id, movie_id) ||
        info.status == SaveStateInfo::ValidationStatus::BuildMismatch) {
        throw std::runtime_error("Invalid savestate");
    }

    u64 left = file.GetSize() - sizeof(header);
    const auto source = [&file, &left](std::span<char> part) {
        const std::size_t wanted = static_cast<std::size_t>(std::min<u64>(part.size(), left));
        const std::size_t got = wanted == 0 ? 0 : file.ReadBytes(part.data(), wanted);
        left = got == wanted ? left - got : 0;
        return got <= wanted ? got : 0;
    };
    // A damaged slot must not leave the running game half replaced.
    if (!ZstdReader::Verify(source) || !file.Seek(sizeof(header), SEEK_SET)) {
        throw std::runtime_error("Damaged save state " + path);
    }
    left = file.GetSize() - sizeof(header);
    ReadState(*this, source);
}

std::vector<u8> System::SaveStateBuffer() const {
    const CSTHeader header = MakeHeader(title_id);
    const auto* bytes = reinterpret_cast<const u8*>(&header);
    std::vector<u8> result(bytes, bytes + sizeof(header));
    WriteState(*this, [&result](std::span<const char> part) {
        result.insert(result.end(), part.begin(), part.end());
        return true;
    });
    return result;
}

bool System::LoadStateBuffer(std::vector<u8> buffer) {
    CSTHeader header;

    if (buffer.size() < sizeof(header)) {
        LOG_ERROR(Core, "Save state too small");
        return false;
    }

    header = *((CSTHeader*)buffer.data());

    if (header.filetype != header_magic_bytes) {
        LOG_ERROR(Core, "Invalid save state");
        return false;
    }

    if (header.program_id != title_id) {
        LOG_ERROR(Core, "Save state isn't for the current game");
        return false;
    }
    if (header.state_format != CurrentStateFormat) {
        LOG_ERROR(Core, "Save state is from an older version");
        return false;
    }
    std::string revision = fmt::format("{:02x}", fmt::join(header.revision, ""));
    if (header.revision != CurrentStateRevision()) {
        LOG_ERROR(Core,
                  "Save state file created from a different revision (core: {}, savestate: {})",
                  Common::g_scm_rev, revision);
        return false;
    }

    const auto state = std::span<const u8>{buffer}.subspan(sizeof(CSTHeader));
    auto left = state;
    const auto source = [&left](std::span<char> part) {
        const std::size_t size = std::min(part.size(), left.size());
        std::memcpy(part.data(), left.data(), size);
        left = left.subspan(size);
        return size;
    };
    if (!ZstdReader::Verify(source)) {
        LOG_ERROR(Core, "Damaged save state");
        return false;
    }
    left = state;
    ReadState(*this, source);

    return true;
}

} // namespace Core
