// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>

#include "AudioCommon/SoundStream.h"

namespace emucored
{
class SoundStream;
}

// The mixer of the console plays through AAudio, or through OpenSL ES where that does not work or is chosen.
class AndroidSoundStream final : public SoundStream
{
public:
  explicit AndroidSoundStream(bool opensles);
  ~AndroidSoundStream() override;
  bool Init() override;
  void SetVolume(int volume) override;
  bool SetRunning(bool running) override;
  static bool IsValid() { return true; }

private:
  const bool m_opensles;
  std::unique_ptr<emucored::SoundStream> m_stream;
};
