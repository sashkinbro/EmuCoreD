#include "BackendEmulated.h"

#include "Dimensions.h"
#include "Infinity.h"
#include "Skylander.h"
#include "config/EcdConfig.h"
#include "SkylanderXbox360.h"

namespace nsyshid::backend::emulated
{
	BackendEmulated::BackendEmulated()
	{
		ecdLog_logDebug(LogType::Force, "nsyshid::BackendEmulated: emulated backend initialised");
	}

	BackendEmulated::~BackendEmulated() = default;

	bool BackendEmulated::IsInitialisedOk()
	{
		return true;
	}

	void BackendEmulated::AttachVisibleDevices()
	{
		if (GetConfig().emulated_usb_devices.emulate_skylander_portal && !FindDeviceById(0x1430, 0x0150))
		{
			ecdLog_logDebug(LogType::Force, "Attaching Emulated Portal");
			// Add Skylander Portal
			auto device = std::make_shared<SkylanderPortalDevice>();
			AttachDevice(device);
		}
	#ifdef HAS_LIBUSB
		else if (auto usb_portal = FindDeviceById(0x1430, 0x1F17))
		{
			ecdLog_logDebug(LogType::Force, "Attaching Xbox 360 Portal");
			// Add Skylander Xbox 360 Portal
			auto device = std::make_shared<SkylanderXbox360PortalLibusb>(usb_portal);
			AttachDevice(device);
		}
	#endif
		if (GetConfig().emulated_usb_devices.emulate_infinity_base && !FindDeviceById(0x0E6F, 0x0129))
		{
			ecdLog_logDebug(LogType::Force, "Attaching Emulated Base");
			// Add Infinity Base
			auto device = std::make_shared<InfinityBaseDevice>();
			AttachDevice(device);
		}
		if (GetConfig().emulated_usb_devices.emulate_dimensions_toypad && !FindDeviceById(0x0E6F, 0x0241))
		{
			ecdLog_logDebug(LogType::Force, "Attaching Emulated Toypad");
			// Add Dimensions Toypad
			auto device = std::make_shared<DimensionsToypadDevice>();
			AttachDevice(device);
		}
	}
} // namespace nsyshid::backend::emulated