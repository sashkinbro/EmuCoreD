// SPDX-License-Identifier: GPL-3.0-or-later
#include "AudioCommon/AndroidSoundStream.h"

#include "android_sound.h"

static std::unique_ptr<emucored::SoundPort> OpenSLES(emucored::SoundWay, const emucored::SoundFormat& format, emucored::SoundPort::Sink& sink)
{
  return emucored::openAndroidSound(emucored::SoundWay::Old, format, sink);
}

AndroidSoundStream::AndroidSoundStream(bool opensles) : m_opensles(opensles)
{
}

AndroidSoundStream::~AndroidSoundStream() = default;

bool AndroidSoundStream::Init()
{
  m_stream = std::make_unique<emucored::SoundStream>(
      m_opensles ? OpenSLES : emucored::openAndroidSound,
      emucored::SoundFormat{static_cast<int>(m_mixer->GetSampleRate())},
      [](void* mixer, int16_t* samples, int32_t frames) { static_cast<Mixer*>(mixer)->Mix(samples, frames); }, m_mixer.get());
  return true;
}

void AndroidSoundStream::SetVolume(int volume)
{
  m_stream->setVolume(volume / 100.0f);
}

bool AndroidSoundStream::SetRunning(bool running)
{
  m_stream->play(running);
  return true;
}
