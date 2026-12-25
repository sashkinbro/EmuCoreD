#include "CubebAPI.h"
#include <atomic>



static void state_cb(cubeb_stream* stream, void* user, cubeb_state state)
{
	if (!stream)
		return;

	/*switch (state)
	{
	case CUBEB_STATE_STARTED:
		fprintf(stderr, "stream started\n");
		break;
	case CUBEB_STATE_STOPPED:
		fprintf(stderr, "stream stopped\n");
		break;
	case CUBEB_STATE_DRAINED:
		fprintf(stderr, "stream drained\n");
		break;
	default:
		fprintf(stderr, "unknown stream state %d\n", state);
	}*/
}

// diagnostics: callbacks that found less queued audio than they had to play (heard as clicks), and blocks dropped
// because the queue was full. Logged from FeedBlock, the audio callback must not block
static std::atomic<uint32> s_underrunCallbacks{0};
static std::atomic<uint64> s_underrunBytes{0};
static std::atomic<uint32> s_droppedBlocks{0};

long CubebAPI::data_cb(cubeb_stream* stream, void* user, const void* inputbuffer, void* outputbuffer, long nframes)
{
	auto* thisptr = (CubebAPI*)user;
	//const auto size = (size_t)thisptr->m_bytesPerBlock; // (size_t)nframes* thisptr->m_channels;

	// m_bytesPerBlock = samples_per_block * channels * (bits_per_sample / 8);
	const auto size = (size_t)nframes * thisptr->m_channels * (thisptr->m_bitsPerSample/8);

	std::unique_lock lock(thisptr->m_mutex);
	const auto copied = std::min(thisptr->m_buffer.size(), size);
	if (copied != 0)
	{
		memcpy(outputbuffer, thisptr->m_buffer.data(), copied);
		thisptr->m_buffer.erase(thisptr->m_buffer.begin(), std::next(thisptr->m_buffer.begin(), copied));
	}
	lock.unlock();
	if (copied != size)
	{
		// fill rest with silence
		memset((uint8*)outputbuffer + copied, 0x00, size - copied);
		s_underrunCallbacks.fetch_add(1, std::memory_order_relaxed);
		s_underrunBytes.fetch_add(size - copied, std::memory_order_relaxed);
		if (!thisptr->m_silent)
			thisptr->m_gaps.fetch_add(1, std::memory_order_relaxed);
	}
	if (thisptr->m_bitsPerSample == 16)
		thisptr->SmoothGaps((sint16*)outputbuffer, copied / (thisptr->m_channels * sizeof(sint16)), (size_t)nframes);
	thisptr->m_silent = copied != size;

	return nframes;
}

// Where the queue ran dry the sound fades out from its last sample and later fades in again: a hard edge clicks.
void CubebAPI::SmoothGaps(sint16* samples, size_t filled, size_t total)
{
	constexpr float kStep = 1.0f / 128.0f; // 2.7 ms
	const size_t channels = std::min<size_t>(m_channels, m_lastSample.size());
	for (size_t i = 0; i < filled && m_fade < 1.0f; i++, m_fade = std::min(m_fade + kStep, 1.0f))
		for (size_t c = 0; c < channels; c++)
			samples[i * m_channels + c] = (sint16)(samples[i * m_channels + c] * m_fade);
	if (filled != 0)
	{
		for (size_t c = 0; c < channels; c++)
			m_lastSample[c] = samples[(filled - 1) * m_channels + c];
		m_tail = 1.0f;
	}
	if (filled == total)
		return;
	for (size_t i = filled; i < total && m_tail > 0.0f; i++)
	{
		m_tail = std::max(m_tail - kStep, 0.0f);
		for (size_t c = 0; c < channels; c++)
			samples[i * m_channels + c] = (sint16)(m_lastSample[c] * m_tail);
	}
	m_fade = 0.0f;
}

// A game that cannot deliver its sound evenly (Minecraft while it builds its world) gets a larger reserve: another block
// (12 ms) for every second with a gap, up to kMaxExtraBlocks. Half a minute without gaps takes one back.
void CubebAPI::AdaptReserve()
{
	constexpr uint32 kMaxExtraBlocks = 4;
	if (++m_blocksInWindow < std::max<uint32>(1, m_samplerate / std::max<uint32>(1, m_samplesPerBlock)))
		return;
	m_blocksInWindow = 0;
	const uint32 extra = m_extraBlocks.load(std::memory_order_relaxed);
	if (m_gaps.exchange(0, std::memory_order_relaxed) != 0)
	{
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

CubebAPI::CubebAPI(cubeb_devid devid, uint32 samplerate, uint32 channels, uint32 samples_per_block,
                   uint32 bits_per_sample)
	: IAudioAPI(samplerate, channels, samples_per_block, bits_per_sample)
{
	cubeb_stream_params output_params;

	output_params.format = CUBEB_SAMPLE_S16LE;
	output_params.rate = samplerate;
	output_params.channels = channels;
	output_params.prefs = CUBEB_STREAM_PREF_NONE;

	switch (channels)
	{
	case 8:
		output_params.layout = CUBEB_LAYOUT_3F4_LFE;
		break;
	case 6:
		output_params.layout = CUBEB_LAYOUT_3F2_LFE_BACK;
		break;
	case 4:
		output_params.layout = CUBEB_LAYOUT_QUAD;
		break;
	case 2:
		output_params.layout = CUBEB_LAYOUT_STEREO;
		break;
	default:
		output_params.layout = CUBEB_LAYOUT_MONO;
		break;
	}

	uint32 latency = 1;
	cubeb_get_min_latency(s_context, &output_params, &latency);

	m_buffer.reserve((size_t)m_bytesPerBlock * kBlockCount);

	if (cubeb_stream_init(s_context, &m_stream, "ECD Cubeb output",
	                      nullptr, nullptr,
	                      devid, &output_params,
	                      latency, data_cb, state_cb, this) != CUBEB_OK)
	{
		throw std::runtime_error("can't initialize cubeb device");
	}
}

CubebAPI::~CubebAPI()
{
	if (m_stream)
	{
		Stop();
		cubeb_stream_destroy(m_stream);
	}
}

bool CubebAPI::NeedAdditionalBlocks() const
{
	std::shared_lock lock(m_mutex);
	return m_buffer.size() < (GetAudioDelay() + m_extraBlocks.load(std::memory_order_relaxed)) * m_bytesPerBlock;
}

bool CubebAPI::FeedBlock(sint16* data)
{
	AdaptReserve();
	{
		// once every ~5 s of audio: underruns since the last report
		static uint32 s_blocks = 0;
		static uint32 s_reports = 0;
		if (++s_blocks >= std::max<uint32>(1, 5 * m_samplerate / std::max<uint32>(1, m_samplesPerBlock)) && s_reports < 200)
		{
			s_blocks = 0;
			const uint32 underruns = s_underrunCallbacks.exchange(0);
			const uint64 bytes = s_underrunBytes.exchange(0);
			const uint32 dropped = s_droppedBlocks.exchange(0);
			if (underruns || dropped)
			{
				s_reports++;
				const double bytesPerMs = (double)m_samplerate * m_channels * (m_bitsPerSample / 8) / 1000.0;
				ecdLog_log(LogType::Force, "Audio: {} underruns ({:.0f} ms of silence inserted), {} blocks dropped in the last 5 s (queue target {} blocks)",
					underruns, bytesPerMs > 0 ? bytes / bytesPerMs : 0.0, dropped, GetAudioDelay() + m_extraBlocks.load(std::memory_order_relaxed));
			}
		}
	}
	std::unique_lock lock(m_mutex);
	if (m_buffer.capacity() <= m_buffer.size() + m_bytesPerBlock)
	{
		ecdLog_logDebug(LogType::Force, "dropped direct sound block since too many buffers are queued");
		s_droppedBlocks.fetch_add(1, std::memory_order_relaxed);
		return false;
	}

	m_buffer.insert(m_buffer.end(), (uint8*)data, (uint8*)data + m_bytesPerBlock);
	return true;
}

bool CubebAPI::Play()
{
	if (m_is_playing)
		return true;

	if (cubeb_stream_start(m_stream) == CUBEB_OK)
	{
		m_is_playing = true;
		return true;
	}

	return false;
}

bool CubebAPI::Stop()
{
	if (!m_is_playing)
		return true;

	if (cubeb_stream_stop(m_stream) == CUBEB_OK)
	{
		m_is_playing = false;
		return true;
	}

	return false;
}

void CubebAPI::SetVolume(sint32 volume)
{
	IAudioAPI::SetVolume(volume);
	cubeb_stream_set_volume(m_stream, (float)volume / 100.0f);
}


bool CubebAPI::InitializeStatic()
{
	if (cubeb_init(&s_context, "ECD Cubeb", nullptr))
	{
		ecdLog_log(LogType::Force, "can't create cubeb audio api");
		return false;
	}
	return true;
}

void CubebAPI::Destroy()
{
	if (s_context)
		cubeb_destroy(s_context);
}

std::vector<IAudioAPI::DeviceDescriptionPtr> CubebAPI::GetDevices()
{
	std::vector<DeviceDescriptionPtr> result;
	// Add the default device to the list
	auto defaultDevice = std::make_shared<CubebDeviceDescription>(nullptr, "default", L"Default Device");
	result.emplace_back(defaultDevice);

	cubeb_device_collection devices;
	if (cubeb_enumerate_devices(s_context, CUBEB_DEVICE_TYPE_OUTPUT, &devices) != CUBEB_OK)
		return result;

	result.reserve(devices.count + 1); // The default device already occupies one element

	for (size_t i = 0; i < devices.count; ++i)
	{
		// const auto& device = devices.device[i];
		if (devices.device[i].state == CUBEB_DEVICE_STATE_ENABLED)
		{
			auto device = std::make_shared<CubebDeviceDescription>(devices.device[i].devid, devices.device[i].device_id,
																   boost::nowide::widen(
																	   devices.device[i].friendly_name));
			result.emplace_back(device);
		}
	}

	cubeb_device_collection_destroy(s_context, &devices);

	return result;
}
