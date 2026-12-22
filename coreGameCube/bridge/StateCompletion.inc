// SPDX-License-Identifier: GPL-3.0-or-later
// Compiled in the upstream State translation unit, whose original GPL notice is retained.
namespace State {
bool EmuCoreDSaveCompleted(Core::System& system, const std::string& filename)
{
  // A unique destination prevents a previous successful file from masking failure.
  const std::string staging = filename + ".emucored-pending";
  File::Delete(staging);
  s_emucored_dump_ok = false;
  {
    // Only the copy of the machine needs the CPU stopped; the game goes on during compression.
    const Core::CPUThreadGuard guard(system);
    SaveAsFromCore(system, staging);
  }
  s_compress_and_dump_thread.WaitForCompletion();
  // Upstream only shows a message when the disk is full and still leaves a truncated file.
  if (!s_emucored_dump_ok)
  {
    File::Delete(staging);
    return false;
  }
  if (!File::Exists(staging) || File::GetSize(staging) <= STATE_HEADER_SIZE)
    return false;
  return File::Rename(staging, filename);
}
bool EmuCoreDLoadCompleted(Core::System& system, const std::string& filename)
{
  const Core::CPUThreadGuard guard(system);
  if (!CheckIfStateLoadIsAllowed(system))
    return false;
  return LoadAsFromCore(system, filename);
}
}
