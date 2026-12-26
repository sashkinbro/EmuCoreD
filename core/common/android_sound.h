// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "audio_reserve.h"
#include "sound_rate.h"
#include "sound_stream.h"

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <aaudio/AAudio.h>
#include <algorithm>
#include <cstring>
#include <dlfcn.h>
#include <optional>
#include <unistd.h>
#include <vector>

namespace emucored {

// What the game is asked for, at its own rate, whatever the rate of the stream is.
class SoundSource {
public:
    SoundSource(const SoundFormat& format, SoundPort::Sink& sink) : format_(format), sink_(sink) {}
    void setRate(int rate) {
        if (rate != format_.rate) rate_.emplace(format_.rate, rate, format_.channels);
    }
    void make(int16_t* samples, int32_t frames) {
        if (rate_)
            rate_->make(samples, frames, [this](int16_t* to, int32_t count) { sink_.onSound(to, count); });
        else
            sink_.onSound(samples, frames);
    }
    void lost() { sink_.onLost(); }

private:
    const SoundFormat format_;
    SoundPort::Sink& sink_;
    std::optional<SoundRate> rate_;
};

class AAudioPort final : public SoundPort {
public:
    static std::unique_ptr<SoundPort> open(bool fast, const SoundFormat& format, Sink& sink) {
        auto port = std::unique_ptr<AAudioPort>(new AAudioPort(format, sink));
        AAudioStreamBuilder* builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return nullptr;
        AAudioStreamBuilder_setDirection(builder, format.input ? AAUDIO_DIRECTION_INPUT : AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        const bool anyRate = fast && !format.input; // the quick way takes only the rate of the device
        if (!anyRate) AAudioStreamBuilder_setSampleRate(builder, format.rate);
        AAudioStreamBuilder_setChannelCount(builder, format.channels);
        AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setPerformanceMode(builder, fast ? AAUDIO_PERFORMANCE_MODE_LOW_LATENCY : AAUDIO_PERFORMANCE_MODE_NONE);
        if (auto* setUsage = reinterpret_cast<void (*)(AAudioStreamBuilder*, int32_t)>(dlsym(RTLD_DEFAULT, "AAudioStreamBuilder_setUsage")); setUsage && !format.input)
            setUsage(builder, 14 /* AAUDIO_USAGE_GAME, from Android 9 */);
        AAudioStreamBuilder_setDataCallback(builder, onData, port.get());
        AAudioStreamBuilder_setErrorCallback(builder, onError, port.get());
        const aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &port->stream_);
        AAudioStreamBuilder_delete(builder);
        if (result != AAUDIO_OK || !port->stream_) {
            port->stream_ = nullptr;
            return nullptr;
        }
        AAudioStream* stream = port->stream_;
        const int32_t rate = AAudioStream_getSampleRate(stream);
        if ((anyRate ? rate < 8000 : rate != format.rate) || AAudioStream_getChannelCount(stream) != format.channels || AAudioStream_getFormat(stream) != AAUDIO_FORMAT_PCM_I16)
            return nullptr;
        if (!format.input) {
            const int32_t capacity = AAudioStream_getBufferCapacityInFrames(stream);
            port->source_.setRate(rate);
            const int32_t first = std::min(capacity, format.bufferMs * rate / 1000), limit = std::min(capacity, std::max(first, rate / 25));
            AAudioStream_setBufferSizeInFrames(stream, std::min(capacity, port->buffer_.open(AAudioStream_getFramesPerBurst(stream), limit, 0, first)));
        }
        port->input_ = format.input;
        return port;
    }
    ~AAudioPort() override {
        if (!stream_) return;
        stop();
        AAudioStream_close(stream_);
    }
    bool start() override { return AAudioStream_requestStart(stream_) == AAUDIO_OK; }
    void stop() override {
        const aaudio_stream_state_t state = AAudioStream_getState(stream_);
        if (state != AAUDIO_STREAM_STATE_STARTING && state != AAUDIO_STREAM_STATE_STARTED) return;
        if (AAudioStream_requestStop(stream_) != AAUDIO_OK) return;
        aaudio_stream_state_t next = AAUDIO_STREAM_STATE_STOPPING;
        AAudioStream_waitForStateChange(stream_, AAUDIO_STREAM_STATE_STOPPING, &next, 100'000'000);
        usleep(10'000); // before Android 11 a last callback may still be on its way
    }

private:
    AAudioPort(const SoundFormat& format, Sink& sink) : source_(format, sink) {}
    static aaudio_data_callback_result_t onData(AAudioStream* stream, void* user, void* samples, int32_t frames) {
        auto* port = static_cast<AAudioPort*>(user);
        port->source_.make(static_cast<int16_t*>(samples), frames);
        if (!port->input_ && ++port->calls_ % 64 == 0)
            if (const int32_t size = port->buffer_.grow(AAudioStream_getXRunCount(stream)))
                AAudioStream_setBufferSizeInFrames(stream, size);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    static void onError(AAudioStream*, void* user, aaudio_result_t) { static_cast<AAudioPort*>(user)->source_.lost(); }

    SoundSource source_;
    AAudioStream* stream_ = nullptr;
    BurstBuffer buffer_;
    uint32_t calls_ = 0;
    bool input_ = false;
};

// The interface from before Android 8. Output only.
class OpenSlPort final : public SoundPort {
public:
    static std::unique_ptr<SoundPort> open(const SoundFormat& format, Sink& sink) {
        if (format.input) return nullptr;
        auto port = std::unique_ptr<OpenSlPort>(new OpenSlPort(format, sink));
        return port->create(format) ? std::move(port) : nullptr;
    }
    ~OpenSlPort() override {
        for (SLObjectItf object : {player_, mix_, engine_})
            if (object) (*object)->Destroy(object);
    }
    bool start() override {
        (*queue_)->Clear(queue_);
        for (auto& block : blocks_) {
            std::fill(block.begin(), block.end(), int16_t{0});
            if ((*queue_)->Enqueue(queue_, block.data(), static_cast<SLuint32>(block.size() * sizeof(int16_t))) != SL_RESULT_SUCCESS) return false;
        }
        next_ = 0;
        return (*play_)->SetPlayState(play_, SL_PLAYSTATE_PLAYING) == SL_RESULT_SUCCESS;
    }
    void stop() override {
        (*play_)->SetPlayState(play_, SL_PLAYSTATE_STOPPED);
        (*queue_)->Clear(queue_);
    }

private:
    static constexpr int kBlocks = 3;
    static constexpr int kRate = 48000; // it knows only a few rates
    OpenSlPort(const SoundFormat& format, Sink& sink) : source_(format, sink), frames_(std::max(kRate / 100, format.bufferMs * kRate / 1000 / kBlocks)) {
        source_.setRate(kRate);
        for (auto& block : blocks_) block.resize(static_cast<size_t>(frames_) * format.channels);
    }
    bool create(const SoundFormat& format) {
        SLEngineItf engine = nullptr;
        if (slCreateEngine(&engine_, 0, nullptr, 0, nullptr, nullptr) != SL_RESULT_SUCCESS || (*engine_)->Realize(engine_, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS ||
            (*engine_)->GetInterface(engine_, SL_IID_ENGINE, &engine) != SL_RESULT_SUCCESS || (*engine)->CreateOutputMix(engine, &mix_, 0, nullptr, nullptr) != SL_RESULT_SUCCESS ||
            (*mix_)->Realize(mix_, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS)
            return false;
        SLDataLocator_AndroidSimpleBufferQueue from{SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, kBlocks};
        SLDataFormat_PCM pcm{SL_DATAFORMAT_PCM, static_cast<SLuint32>(format.channels), static_cast<SLuint32>(kRate) * 1000, SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16,
                             format.channels == 1 ? SL_SPEAKER_FRONT_CENTER : SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT, SL_BYTEORDER_LITTLEENDIAN};
        SLDataSource source{&from, &pcm};
        SLDataLocator_OutputMix to{SL_DATALOCATOR_OUTPUTMIX, mix_};
        SLDataSink target{&to, nullptr};
        const SLInterfaceID ids[] = {SL_IID_ANDROIDSIMPLEBUFFERQUEUE};
        const SLboolean needed[] = {SL_BOOLEAN_TRUE};
        return (*engine)->CreateAudioPlayer(engine, &player_, &source, &target, 1, ids, needed) == SL_RESULT_SUCCESS && (*player_)->Realize(player_, SL_BOOLEAN_FALSE) == SL_RESULT_SUCCESS &&
               (*player_)->GetInterface(player_, SL_IID_PLAY, &play_) == SL_RESULT_SUCCESS && (*player_)->GetInterface(player_, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &queue_) == SL_RESULT_SUCCESS &&
               (*queue_)->RegisterCallback(queue_, onBlock, this) == SL_RESULT_SUCCESS;
    }
    static void onBlock(SLAndroidSimpleBufferQueueItf queue, void* user) {
        auto* port = static_cast<OpenSlPort*>(user);
        auto& block = port->blocks_[port->next_];
        port->next_ = (port->next_ + 1) % kBlocks;
        port->source_.make(block.data(), port->frames_);
        (*queue)->Enqueue(queue, block.data(), static_cast<SLuint32>(block.size() * sizeof(int16_t)));
    }

    SoundSource source_;
    const int32_t frames_;
    std::vector<int16_t> blocks_[kBlocks];
    int next_ = 0;
    SLObjectItf engine_ = nullptr, mix_ = nullptr, player_ = nullptr;
    SLPlayItf play_ = nullptr;
    SLAndroidSimpleBufferQueueItf queue_ = nullptr;
};

inline std::unique_ptr<SoundPort> openAndroidSound(SoundWay way, const SoundFormat& format, SoundPort::Sink& sink) {
    switch (way) {
    case SoundWay::Fast: return AAudioPort::open(true, format, sink);
    case SoundWay::Plain: return AAudioPort::open(false, format, sink);
    case SoundWay::Old: return OpenSlPort::open(format, sink);
    case SoundWay::None: break;
    }
    return nullptr;
}

} // namespace emucored
