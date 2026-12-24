#include "napi.h"
#include "config/EcdConfig.h"
#include "config/NetworkSettings.h"
#include "config/ActiveSettings.h"

namespace NAPI
{
	NetworkService AuthInfo::GetService() const
	{
		return serviceOverwrite.value_or(ActiveSettings::GetNetworkService());
	}
}
