#pragma once

#include <aaudio/AAudio.h>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "ds_frame_trace.h"

struct ANativeWindow;

namespace melonDS {
class NDS;
}

struct Frame;

namespace MelonDSAndroid {
class VulkanOutput;
class VulkanSurfacePresenter;
}

namespace EmuCoreDS {

class DsPresenter;

class DsEmulator {
public:
    DsEmulator();
    ~DsEmulator();

    bool Start(const std::string& rom_path, const std::string& sram_path, bool start_paused = false);
    void RequestStopAsync();
    void Stop();
    void Reset();

    void SetSurface(ANativeWindow* window);
    void SetSwapScreens(bool swap);
    void SetScreenLayout(int mode);
    uint64_t FrameCount() const { return frame_count_.load(); }
    void SetSecondarySurface(ANativeWindow* window);
    void SetKeyMask(uint32_t mask);
    void TouchScreen(uint16_t x, uint16_t y);
    void ReleaseTouch();
    void SetRenderScale(int scale);
    void SetPaused(bool paused);
    void SetRenderer(int renderer);
    void SetVolume(float volume);
    /// 1 is the console's own speed.
    void SetSpeed(float speed);
    /// While held, the microphone hears somebody blowing into it.
    void SetBlowing(bool blowing);
    bool SaveState(const std::string& path);
    bool LoadState(const std::string& path);
    bool ReplaceCheats(std::vector<std::vector<uint32_t>> codes);

    bool IsRunning() const { return running_.load(); }
    /// The game switched the console off or crashed it; nothing runs any more.
    bool IsGuestStopped() const;
    void SetUserDirectory(const std::string& path);

private:
    static aaudio_data_callback_result_t AudioCallback(AAudioStream* stream, void* user, void* buffer, int32_t count);
    void Run();
    void StartAudio();
    bool OpenAudioStreamLocked();
    void FlushAudioRing();
    void StopAudio();
    void DrainAudio();
    void ApplyDefaultBios();
    void SetHostClock();
    void ClearTemporalHistory();
    void UpdateRumble();
    void PresentFrame();
    void PresentVulkanFrame();
    void ApplyRenderScaleLocked();
    void StopLocked();
    bool PerformStateRequest(const std::string& path, bool save);
    bool WriteStateFile(const std::string& path);
    bool ReadStateFile(const std::string& path);
    void AttachVulkanSurfaceLocked();
    void DetachVulkanSurfaceLocked();
    void AttachVulkanSecondarySurfaceLocked();
    void DetachVulkanSecondarySurfaceLocked();
    void ConfigureVulkanSurfaceWithPresentLock();
    void ConfigureVulkanSecondarySurfaceWithPresentLock();

    std::unique_ptr<melonDS::NDS> nds_;
    std::unique_ptr<MelonDSAndroid::VulkanOutput> vulkan_output_;
    std::unique_ptr<MelonDSAndroid::VulkanSurfacePresenter> surface_presenter_;
    std::array<std::unique_ptr<Frame>, 3> vulkan_frames_;
    size_t vulkan_frame_cursor_ = 0;
    uint64_t vulkan_frame_id_ = 0;
    std::vector<uint32_t> vulkan_readback_;
    AAudioStream* audio_stream_ = nullptr;
    std::vector<int16_t> audio_buffer_;
    static constexpr uint32_t kAudioCapacity = 16384;
    int16_t audio_ring_[kAudioCapacity * 2]{};
    int16_t audio_last_sample_[2]{0, 0};
    std::atomic<uint32_t> audio_read_{0};
    std::atomic<uint32_t> audio_write_{0};
    std::atomic<uint32_t> audio_flush_gen_{0};
    std::atomic<uint32_t> audio_discard_until_{0};
    uint32_t audio_flush_seen_ = 0;
    /// Audio callback only: silent until the ring holds a cushion, after a start or a flush.
    bool audio_priming_ = true;
    /// Emulation thread only: no earlier attempt to open a lost audio device again.
    std::chrono::steady_clock::time_point audio_retry_at_{};
    std::atomic<float> audio_volume_{1.0f};
    std::atomic<float> speed_{1.0f};
    /// Emulation thread only: how fast the game really runs while it is sped up, for the sound.
    double measured_speed_ = 1.0;
    /// Emulation thread only: whether the app was told that the Rumble Pak shakes.
    bool rumbling_ = false;
    std::unique_ptr<DsPresenter> presenter_;
    std::unique_ptr<DsPresenter> secondary_presenter_;
    std::thread thread_;
    std::mutex lifecycle_mutex_;
    std::mutex surface_mutex_;
    std::mutex vulkan_present_mutex_;
    std::mutex audio_mutex_;
    std::mutex input_mutex_;
    ANativeWindow* window_ = nullptr;
    ANativeWindow* secondary_window_ = nullptr;
    int vulkan_surface_id_ = 0;
    int vulkan_secondary_surface_id_ = 0;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> presentation_dirty_{false};
    std::atomic<bool> swap_screens_{false};
    std::atomic<int> screen_layout_{0};
    std::atomic<int> requested_renderer_{1};
    std::atomic<int> requested_scale_{1};
    std::atomic<int> active_scale_{1};
    std::atomic<int> pending_scale_{0};
    std::atomic<uint64_t> frame_count_{0};
    DsFrameTrace frame_trace_;
    std::mutex state_call_mutex_;
    std::mutex state_mutex_;
    std::condition_variable state_cv_;
    std::atomic<int> state_pending_{0};
    bool state_finished_ = false;
    bool state_success_ = false;
    std::string state_path_;
    std::vector<std::vector<uint32_t>> pending_cheats_;
    std::string rom_path_;
    std::string sram_path_;
    std::string user_dir_;
    std::vector<uint32_t> composite_;
    std::atomic<uint32_t> pending_key_mask_{0xFFF};
    /// Keys pressed since the last frame: a press shorter than a frame still reaches the game.
    std::atomic<uint32_t> tapped_keys_{0};
    bool touch_tapped_ = false;
    bool touch_dirty_ = false;
    bool pending_touch_active_ = false;
    uint16_t pending_touch_x_ = 0;
    uint16_t pending_touch_y_ = 0;
};

DsEmulator& Emulator();

/// What the DS microphone hears.
void ReadMicrophone(int16_t* samples, int count);

/// The game moved the motor of the Rumble Pak. Emulation thread only.
void PulseRumble();
/// Tells the app that the motor started or stopped.
void ReportRumble(bool on);

} // namespace EmuCoreDS
