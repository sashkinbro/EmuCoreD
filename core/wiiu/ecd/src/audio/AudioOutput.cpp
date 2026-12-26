// SPDX-License-Identifier: GPL-3.0-or-later
#include "AudioOutput.h"
#include "android_sound.h"

std::shared_mutex g_audioMutex;
AudioOutputPtr g_tvAudio;
AudioOutputPtr g_padAudio;
std::atomic_int32_t g_padVolume = 0;

static emucored::SoundMixer& Mixer()
{
	static auto* s_mixer = new emucored::SoundMixer(emucored::openAndroidSound, {(int)AudioOutput::kSampleRate, (int)AudioOutput::kChannels}); // as long as the process
	return *s_mixer;
}

AudioOutput::AudioOutput(std::string_view name, uint32 samplesPerBlock)
	: m_name(name), m_samplesPerBlock(samplesPerBlock), m_source(Mixer().add((size_t)samplesPerBlock * kBlockCount))
{
}

AudioOutput::~AudioOutput()
{
	Mixer().remove(m_source);
}

void AudioOutput::SetVolume(sint32 volume)
{
	m_source->volume.store((float)volume / 100.0f, std::memory_order_relaxed);
}

void AudioOutput::Play()
{
	Mixer().play(*m_source, true);
}

void AudioOutput::Stop()
{
	Mixer().play(*m_source, false);
}

bool AudioOutput::NeedAdditionalBlocks() const
{
	return m_source->queue.waiting() < (size_t)(GetAudioDelay() + m_extraBlocks.load(std::memory_order_relaxed)) * m_samplesPerBlock;
}

bool AudioOutput::FeedBlock(const sint16* data)
{
	AdaptReserve();
	Report();
	if (m_source->queue.write(data, m_samplesPerBlock))
		return true;
	m_droppedBlocks++;
	return false;
}

// A game that cannot deliver its sound evenly (Minecraft while it builds its world) gets a larger reserve: another block
// (12 ms) for every second with a gap, up to kMaxExtraBlocks. Half a minute without gaps takes one back.
void AudioOutput::AdaptReserve()
{
	constexpr uint32 kMaxExtraBlocks = 4;
	if (++m_blocksInWindow < std::max<uint32>(1, kSampleRate / m_samplesPerBlock))
		return;
	m_blocksInWindow = 0;
	const uint32 extra = m_extraBlocks.load(std::memory_order_relaxed);
	const uint32 gaps = m_source->gaps.load(std::memory_order_relaxed);
	if (gaps != m_gapsBefore)
	{
		m_gapsBefore = gaps;
		m_calmSeconds = 0;
		if (extra < kMaxExtraBlocks)
			m_extraBlocks.store(extra + 1, std::memory_order_relaxed);
	}
	else if (extra != 0 && ++m_calmSeconds >= 30)
	{
		m_calmSeconds = 0;
		m_extraBlocks.store(extra - 1, std::memory_order_relaxed);
	}
}

// every 5 s of sound, only when something went wrong
void AudioOutput::Report()
{
	if (m_reports >= 200 || ++m_reportBlocks < 5 * kSampleRate / m_samplesPerBlock)
		return;
	m_reportBlocks = 0;
	const uint32 missing = m_source->missingFrames.exchange(0, std::memory_order_relaxed);
	if (missing == 0 && m_droppedBlocks == 0)
		return;
	m_reports++;
	static constexpr const char* kWays[] = {"AAudio, fast", "AAudio", "OpenSL ES", "not playing"};
	ecdLog_log(LogType::Force, "Audio: {} ({}): {} ms of silence inserted, {} blocks dropped in the last 5 s (queue target {} blocks)",
		m_name, kWays[(int)Mixer().way()], missing * 1000 / kSampleRate, m_droppedBlocks, GetAudioDelay() + m_extraBlocks.load(std::memory_order_relaxed));
	m_droppedBlocks = 0;
}
