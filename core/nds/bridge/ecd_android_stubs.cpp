#include "types.h"

namespace EcdAndroid {

bool areRendererDebugToolsEnabled() { return false; }
bool areRendererDebugBgObjLogsEnabled() { return false; }
bool areRenderer2DDebugControlsActive() { return false; }
bool isVulkanGpu2DPerfLoggingEnabled() { return false; }
int getRenderer2DDebugForcedMode(ecd::u32) { return -1; }
bool isRenderer2DDebugBgLayerEnabled(ecd::u32, ecd::u32) { return true; }
bool isRenderer2DDebugBgPriorityEnabled(ecd::u32, ecd::u32) { return true; }
bool isRenderer2DDebugBackgroundKindEnabled(ecd::u32) { return true; }
bool areRenderer2DDebugObjectsEnabled(ecd::u32) { return true; }
bool isRenderer2DDebugObjectPriorityEnabled(ecd::u32, ecd::u32) { return true; }
bool isRenderer2DDebugObjectOrderEnabled(ecd::u32, ecd::u32) { return true; }
bool isRenderer2DDebugObjectFeatureEnabled(ecd::u32) { return true; }
bool areRenderer3DDebugControlsActive() { return false; }
bool isRenderer3DDebugFeatureEnabled(ecd::u32) { return true; }
bool isFastForwardActive() { return false; }
ecd::u32 getVulkanDiagnosticFlags() { return 0; }

}
