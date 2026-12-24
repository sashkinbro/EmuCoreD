// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <utility>
#include <zstd.h>
#include "common/zstd_stream.h"

namespace Common::Compression {

namespace {
constexpr std::size_t PlainBuffer = 256 * 1024;
constexpr int CompressionThreads = 3;
} // namespace

ZstdWriter::ZstdWriter(Sink sink_)
    : context{ZSTD_createCCtx(), ZSTD_freeCCtx}, sink{std::move(sink_)}, plain(PlainBuffer),
      packed(ZSTD_CStreamOutSize()), ok{context != nullptr} {
    if (ok) {
        ZSTD_CCtx_setParameter(context.get(), ZSTD_c_compressionLevel, ZSTD_CLEVEL_DEFAULT);
        ZSTD_CCtx_setParameter(context.get(), ZSTD_c_checksumFlag, 1);
        // Refused by a single-threaded zstd, which then compresses right here.
        ZSTD_CCtx_setParameter(context.get(), ZSTD_c_nbWorkers, CompressionThreads);
    }
    setp(plain.data(), plain.data() + plain.size());
}

ZstdWriter::~ZstdWriter() = default;

bool ZstdWriter::Compress(bool finish) {
    ZSTD_inBuffer input{pbase(), static_cast<std::size_t>(pptr() - pbase()), 0};
    std::size_t left = 1;
    while (ok && (finish ? left != 0 : input.pos < input.size)) {
        ZSTD_outBuffer output{packed.data(), packed.size(), 0};
        left = ZSTD_compressStream2(context.get(), &output, &input,
                                    finish ? ZSTD_e_end : ZSTD_e_continue);
        ok = !ZSTD_isError(left) && (output.pos == 0 || sink({packed.data(), output.pos}));
    }
    setp(plain.data(), plain.data() + plain.size());
    return ok;
}

bool ZstdWriter::Finish() {
    return Compress(true);
}

ZstdWriter::int_type ZstdWriter::overflow(int_type character) {
    if (!Compress(false)) {
        return traits_type::eof();
    }
    if (!traits_type::eq_int_type(character, traits_type::eof())) {
        sputc(traits_type::to_char_type(character));
    }
    return traits_type::not_eof(character);
}

ZstdReader::ZstdReader(Source source_)
    : context{ZSTD_createDCtx(), ZSTD_freeDCtx}, source{std::move(source_)},
      packed(ZSTD_DStreamInSize()), plain(PlainBuffer) {}

ZstdReader::~ZstdReader() = default;

bool ZstdReader::Verify(Source source) {
    ZstdReader reader{std::move(source)};
    while (!traits_type::eq_int_type(reader.underflow(), traits_type::eof())) {
    }
    return reader.frame_ended;
}

ZstdReader::int_type ZstdReader::underflow() {
    ZSTD_outBuffer output{plain.data(), plain.size(), 0};
    while (context && output.pos == 0) {
        if (packed_position == packed_size) {
            packed_position = 0;
            packed_size = source({packed.data(), packed.size()});
        }
        // Without new input this still hands over what the decoder has kept back.
        ZSTD_inBuffer input{packed.data(), packed_size, packed_position};
        const std::size_t result = ZSTD_decompressStream(context.get(), &output, &input);
        packed_position = input.pos;
        if (ZSTD_isError(result)) {
            frame_ended = false;
            return traits_type::eof();
        }
        if (packed_size == 0 && output.pos == 0) {
            return traits_type::eof();
        }
        frame_ended = result == 0;
    }
    if (output.pos == 0) {
        return traits_type::eof();
    }
    setg(plain.data(), plain.data(), plain.data() + output.pos);
    return traits_type::to_int_type(*gptr());
}

} // namespace Common::Compression
