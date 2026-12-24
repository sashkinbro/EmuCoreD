// Copyright 2023 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <boost/predef.h>

#define ECD_ARCH(NAME) (ECD_ARCH_##NAME)

#define ECD_ARCH_x86_64 BOOST_ARCH_X86_64
#define ECD_ARCH_arm64                                                                           \
    (BOOST_ARCH_ARM >= BOOST_VERSION_NUMBER(8, 0, 0) && BOOST_ARCH_WORD_BITS == 64)
