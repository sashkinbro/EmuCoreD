// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sound_mixer.h"

#include <atomic>
#include <memory>
#include <shared_mutex>

// Sound of the TV or of the GamePad on its way to the phone. The game delivers blocks of a fixed size, the system takes
// them from the queue. Both play through one stream of the system.
class AudioOutput
{
public:
	static constexpr uint32 kBlockCount = 24; // the longest queue
	static constexpr uint32 kChannels = 2;
	static constexpr uint32 kSampleRate = 48000;

	AudioOutput(std::string_view name, uint32 samplesPerBlock);
	~AudioOutput();

	sint32 GetChannels() const { return kChannels; }
	void SetVolume(sint32 volume); // percent

	bool NeedAdditionalBlocks() const;
	bool FeedBlock(const sint16* data); // one thread at a time
	void Play();
	void Stop();
	void SetAudioDelayOverride(uint32 delay) { m_audioDelayOverride = delay; }

	static void SetAudioDelay(uint32 audioDelay) { s_audioDelay = audioDelay; }

private:
	uint32 GetAudioDelay() const { return m_audioDelayOverride > 0 ? m_audioDelayOverride : s_audioDelay.load(std::memory_order_relaxed); }
	void AdaptReserve();
	void Report();

	const std::string m_name;
	const uint32 m_samplesPerBlock;
	const std::shared_ptr<emucored::SoundMixer::Source> m_source;
	uint32 m_audioDelayOverride = 0;
	std::atomic<uint32> m_extraBlocks = 0;
	uint32 m_blocksInWindow = 0, m_calmSeconds = 0;
	uint32 m_gapsBefore = 0; // at the last look of AdaptReserve
	uint32 m_droppedBlocks = 0, m_reportBlocks = 0, m_reports = 0;

	inline static std::atomic<uint32> s_audioDelay = 2; // blocks
};

using AudioOutputPtr = std::unique_ptr<AudioOutput>;
extern std::shared_mutex g_audioMutex;
extern AudioOutputPtr g_tvAudio;
extern AudioOutputPtr g_padAudio;
extern std::atomic_int32_t g_padVolume;
