// SPDX-License-Identifier: GPL-3.0-or-later
// Volume functions of the console's sound library that the pinned core does not have. A game that calls one of them
// would play the sound without a volume, that is, in silence.
#include "Cafe/OS/common/OSCommon.h"
#include "Cafe/OS/libs/snd_core/ax.h"
#include "Cafe/OS/libs/snd_core/ax_internal.h"

namespace snd_core
{
	// Values stay in the console's byte order, as AXSetVoiceDeviceMix wants them: every channel with its four buses.
	template<int TChannels>
	using DeviceMix = std::array<std::array<AXCHMIX_DEPR, AX_BUS_COUNT>, TChannels>;

	sint32 AXSetVoiceMix(AXVPB* vpb, AXCHMIX_DEPR* mix)
	{
		if (!mix)
			return -3;
		const bool stereo = AXGetDeviceMode(AX_DEV_TV) == AX_MODE_STEREO;
		const uint32 buses = stereo ? 4 : 3, channels = stereo ? 2 : 4;
		DeviceMix<AX_TV_CHANNEL_COUNT> deviceMix{};
		for (uint32 bus = 0; bus < buses; bus++)
			for (uint32 channel = 0; channel < channels; channel++)
				deviceMix[channel][bus] = mix[bus * channels + channel];
		return AXSetVoiceDeviceMix(vpb, AX_DEV_TV, 0, deviceMix[0].data());
	}

	sint32 AXSetVoiceDRCMix(AXVPB* vpb, AXCHMIX_DEPR* mix)
	{
		if (!mix)
			return -3;
		DeviceMix<AX_DRC_CHANNEL_COUNT> deviceMix{};
		for (uint32 bus = 0; bus < 2; bus++)
			for (uint32 channel = 0; channel < (IsSndCore2() ? 2u : 1u); channel++)
				deviceMix[channel][bus] = mix[bus * 2 + channel];
		return AXSetVoiceDeviceMix(vpb, AX_DEV_DRC, 0, deviceMix[0].data());
	}

	sint32 AXSetMultiVoiceDeviceMix(AXVPBMULTI* mv, sint32 device, sint32 deviceIndex, uint32 bus, uint16 volume, sint16 delta)
	{
		// Where the voices of one sound go: left, right, then centre and bass, then the two at the back.
		static constexpr uint32 speaker[AX_TV_CHANNEL_COUNT] = {0, 1, 5, 4, 2, 3};
		if (!mv || bus >= AX_BUS_COUNT || mv->channelCount > (uint32)AX_TV_CHANNEL_COUNT)
			return 0;
		for (uint32 i = 0; i < mv->channelCount; i++)
		{
			DeviceMix<AX_TV_CHANNEL_COUNT> deviceMix{};
			deviceMix[speaker[i]][bus].vol = _swapEndianU16(volume);
			deviceMix[speaker[i]][bus].delta = _swapEndianS16(delta);
			if (const sint32 result = AXSetVoiceDeviceMix(mv->voice[i].GetPtr(), device, deviceIndex, deviceMix[0].data()))
				return result;
		}
		return 0;
	}
}

void EmuCoreD_RegisterSoundMixes()
{
	using namespace snd_core;
	cafeExportRegister("snd_core", AXSetVoiceMix, LogType::SoundAPI);
	cafeExportRegister("snd_core", AXSetVoiceDRCMix, LogType::SoundAPI);
	cafeExportRegister("sndcore2", AXSetVoiceMix, LogType::SoundAPI);
	cafeExportRegister("sndcore2", AXSetVoiceDRCMix, LogType::SoundAPI);
	cafeExportRegister("sndcore2", AXSetMultiVoiceDeviceMix, LogType::SoundAPI);
}
