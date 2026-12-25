#pragma once
#include "Cafe/OS/RPL/COSModule.h"

namespace nlibcurl
{
	COSModule* GetModule();

	// Whether a quick save can be made or loaded now: a transfer under way can't be stopped for it, and one that has begun
	// would begin anew in the restored game
	bool EmuCoreD_AtRest(bool load, std::string* whoIsNot);
}