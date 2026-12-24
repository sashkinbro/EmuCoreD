// Copyright 2008 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Core/Boot/DolReader.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "Common/Align.h"
#include "Common/BitUtils.h"
#include "Common/IOFile.h"
#include "Common/MathUtil.h"
#include "Common/Swap.h"
#include "Core/Boot/AncastTypes.h"
#include "Core/Core.h"
#include "Core/HW/Memmap.h"
#include "Core/System.h"

DolReader::DolReader(std::vector<u8> buffer) : BootExecutableReader(std::move(buffer))
{
  m_is_valid = Initialize(m_bytes);
}

DolReader::DolReader(File::IOFile file) : BootExecutableReader(std::move(file))
{
  m_is_valid = Initialize(m_bytes);
}

DolReader::DolReader(const std::string& filename) : BootExecutableReader(filename)
{
  m_is_valid = Initialize(m_bytes);
}

DolReader::~DolReader() = default;

bool DolReader::Initialize(std::span<const u8> buffer)
{
  if (buffer.size() < sizeof(DolHeader) || buffer.size() > UINT32_MAX)
    return false;

  std::memcpy(&m_dolheader, buffer.data(), sizeof(DolHeader));

  // swap memory
  u32* p = (u32*)&m_dolheader;
  for (std::size_t i = 0; i < (sizeof(DolHeader) / sizeof(u32)); i++)
    p[i] = Common::swap32(p[i]);

  const u32 HID4_pattern = Common::swap32(0x7c13fba6);
  const u32 HID4_mask = Common::swap32(0xfc1fffff);

  for (int i = 0; i < DOL_NUM_TEXT; ++i)
  {
    if (m_dolheader.m_text_size[i] == 0)
      continue;

    // apploaders/IOS align the size and work from there.
    // we will do the same, and prepare data to be read later with aligned sizes
    // yes it can read too much, but thats how apploaders/IOS work
    // it will also cause the effect of the dol not loading once it is to be read out of bounds
    const u64 section_size = Common::AlignUp(static_cast<u64>(m_dolheader.m_text_size[i]), 32);
    if (section_size != m_dolheader.m_text_size[i])
    {
      WARN_LOG_FMT(BOOT,
                   "DolReader: Text section {} size is not aligned to 32 bytes and can cause "
                   "issues when loaded",
                   i);
    }

    if (buffer.size() < m_dolheader.m_text_offset[i] + section_size)
    {
      ERROR_LOG_FMT(BOOT,
                    "DolReader: Text section {} starts at {:x} and ends at {:x}, but the DOL file "
                    "is only {:x} bytes",
                    i, m_dolheader.m_text_offset[i], m_dolheader.m_text_offset[i] + section_size,
                    buffer.size());
      return false;
    }

    auto& section = m_sections.emplace_back();
    section.m_address = m_dolheader.m_text_address[i];
    section.m_header_section_size = m_dolheader.m_text_size[i];
    section.m_data = buffer.subspan(m_dolheader.m_text_offset[i], section_size);

    const u8* const begin = section.m_data.data();
    const u8* const end = begin + section_size;
    for (const u8* ptr = begin; ptr < end; ptr += 4)
    {
      if ((Common::BitCastPtr<u32>(ptr) & HID4_mask) != HID4_pattern)
        continue;

      m_is_wii = true;
      break;
    }
  }

  for (int i = 0; i < DOL_NUM_DATA; ++i)
  {
    if (m_dolheader.m_data_size[i] == 0)
      continue;

    const u64 section_size = Common::AlignUp(static_cast<u64>(m_dolheader.m_data_size[i]), 32);
    const u32 section_offset = m_dolheader.m_data_offset[i];
    if (section_size != m_dolheader.m_data_size[i])
    {
      WARN_LOG_FMT(BOOT,
                   "DolReader: Data section {} size is not aligned to 32 bytes and can cause "
                   "issues when loaded",
                   i);
    }

    if (buffer.size() < section_offset)
    {
      ERROR_LOG_FMT(
          BOOT, "DolReader: Data section {} starts at {:x}, but the DOL file is only {:x} bytes", i,
          section_offset, buffer.size());
      return false;
    }

    if (buffer.size() < section_offset + section_size)
    {
      // We mustn't block loading a data section that starts inside the DOL file and ends outside
      // the DOL file, because Game Boy Interface intentionally has such a section so users can add
      // configuration by appending a configuration file to the DOL file. See
      // https://www.gc-forever.com/wiki/index.php?title=Game_Boy_Interface#Other

      WARN_LOG_FMT(BOOT,
                   "DolReader: Data section {} starts at {:x} and ends at {:x}, but the DOL file "
                   "is only {:x} bytes",
                   i, section_offset, section_offset + section_size, buffer.size());

      // We want to show an OSD message, but we're too early in the boot process to do so right away
      m_show_truncation_warning = true;
    }

    const u32 max_data_size = MathUtil::SaturatingCast<u32>(buffer.size() - section_offset);

    auto& section = m_sections.emplace_back();
    section.m_address = m_dolheader.m_data_address[i];
    section.m_header_section_size = std::min(m_dolheader.m_data_size[i], max_data_size);
    section.m_data = buffer.subspan(section_offset, std::min<u64>(section_size, max_data_size));

    // Check if this dol contains an ancast image
    // The ancast image will always be in the first data section
    if (i == 0 && section.m_header_section_size > sizeof(EspressoAncastHeader) &&
        section.m_address == ESPRESSO_ANCAST_LOCATION_VIRT &&
        Common::swap32(section.m_data.data()) == ANCAST_MAGIC)
    {
      m_ancast_index = m_sections.size() - 1;
    }
  }

  return true;
}

bool DolReader::LoadIntoMemory(Core::System& system, bool only_in_mem1) const
{
  if (!m_is_valid)
    return false;

  if (m_show_truncation_warning)
  {
    Core::DisplayMessage("Unusual DOL structure: a section extends beyond the end of the file. "
                         "The file might not run correctly.",
                         8000);
  }

  if (IsAncast())
    return LoadAncastIntoMemory(system);

  auto& memory = system.GetMemory();

  // load all loadable sections
  for (auto& section : m_sections)
  {
    if (only_in_mem1 && section.m_address + section.m_data.size() >= memory.GetRamSizeReal())
      continue;

    memory.CopyToEmu(section.m_address, section.m_data.data(), section.m_data.size());
  }

  return true;
}

// On a real console this would be done in the Espresso bootrom
bool DolReader::LoadAncastIntoMemory(Core::System& system) const
{
  const LoadableSection& section = m_sections[m_ancast_index.value()];
  const u32 section_address = m_dolheader.m_data_address[0];
  const EspressoAncastHeader header =
      Common::BitCastPtr<EspressoAncastHeader>(section.m_data.data());

  // Verify header block size
  if (Common::swap32(header.header_block.header_block_size) != sizeof(AncastHeaderBlock))
  {
    ERROR_LOG_FMT(BOOT, "Ancast: Invalid header block size: 0x{:x}",
                  Common::swap32(header.header_block.header_block_size));
    return false;
  }

  // Make sure this is a PPC ancast image
  if (Common::swap32(header.signature_block.signature_type) != 0x01)
  {
    ERROR_LOG_FMT(BOOT, "Ancast: Invalid signature type: 0x{:x}",
                  Common::swap32(header.signature_block.signature_type));
    return false;
  }

  // Make sure this is a Wii-Mode ancast image
  if (Common::swap32(header.info_block.image_type) != ANCAST_IMAGE_TYPE_ESPRESSO_WII)
  {
    ERROR_LOG_FMT(BOOT, "Ancast: Invalid image type: 0x{:x}",
                  Common::swap32(header.info_block.image_type));
    return false;
  }

  // Verify the body size
  const u32 body_size = Common::swap32(header.info_block.body_size);
  if (body_size + sizeof(EspressoAncastHeader) > section.m_header_section_size)
  {
    ERROR_LOG_FMT(BOOT, "Ancast: Invalid body size: 0x{:x}", body_size);
    return false;
  }

  // Verify the body hash
  const auto digest = Common::SHA1::CalculateDigest(
      section.m_data.data() + sizeof(EspressoAncastHeader), body_size);
  if (digest != header.info_block.body_hash)
  {
    ERROR_LOG_FMT(BOOT, "Ancast: Body hash mismatch");
    return false;
  }

  // Its body opens only with the key of a Wii U, which ECD does not bring.
  ERROR_LOG_FMT(BOOT, "Ancast: images of the Wii U's Wii mode are not supported");
  return false;
}
