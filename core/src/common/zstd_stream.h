// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <streambuf>
#include <vector>

struct ZSTD_CCtx_s;
struct ZSTD_DCtx_s;

namespace Common::Compression {

/// Compresses whatever is written to it on helper threads and passes the result on piece by piece,
/// so neither the plain data nor the compressed file is ever in memory as a whole.
class ZstdWriter final : public std::streambuf {
public:
    /// Returns false when the data could not be stored.
    using Sink = std::function<bool(std::span<const char>)>;

    explicit ZstdWriter(Sink sink);
    ~ZstdWriter() override;

    /// Ends the compressed frame. False if anything failed since the start.
    [[nodiscard]] bool Finish();

protected:
    int_type overflow(int_type character) override;

private:
    bool Compress(bool finish);

    std::unique_ptr<ZSTD_CCtx_s, std::size_t (*)(ZSTD_CCtx_s*)> context;
    Sink sink;
    std::vector<char> plain;
    std::vector<char> packed;
    bool ok;
};

/// The opposite of ZstdWriter. Damaged or missing data reads as the end of the stream.
class ZstdReader final : public std::streambuf {
public:
    /// Fills as much of the span as there is data for and returns how much that was.
    using Source = std::function<std::size_t(std::span<char>)>;

    explicit ZstdReader(Source source);
    ~ZstdReader() override;

    /// Reads everything once and tells whether it is whole and undamaged.
    [[nodiscard]] static bool Verify(Source source);

protected:
    int_type underflow() override;

private:
    std::unique_ptr<ZSTD_DCtx_s, std::size_t (*)(ZSTD_DCtx_s*)> context;
    Source source;
    std::vector<char> packed;
    std::vector<char> plain;
    std::size_t packed_position = 0;
    std::size_t packed_size = 0;
    bool frame_ended = false;
};

} // namespace Common::Compression
