# SPDX-License-Identifier: GPL-3.0-or-later
set(BRIDGE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(CORE_SRC "${CMAKE_SOURCE_DIR}/src")
include("${BRIDGE_DIR}/../../core-common/diagnostics.cmake")
# The port's own app library and its Java glue are not ours: never build them, not even with "all".
set_property(TARGET CemuAndroid PROPERTY EXCLUDE_FROM_ALL TRUE)

# Reads a source of the core into <variable>; the build is configured again when that source changes.
function(emucored_wiiu_read variable path)
    set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CORE_SRC}/${path}")
    file(READ "${CORE_SRC}/${path}" content)
    string(REPLACE "\r\n" "\n" content "${content}")
    set(${variable} "${content}" PARENT_SCOPE)
endfunction()
# Builds the changed copy instead of the original one. Includes next to the original still resolve.
function(emucored_wiiu_use target path content)
    set(generated "${CMAKE_BINARY_DIR}/emucored/${path}")
    set(old "")
    if(EXISTS "${generated}")
        file(READ "${generated}" old)
    endif()
    if(NOT old STREQUAL content)
        file(WRITE "${generated}" "${content}")
    endif()
    if(target)
        emucored_use_source(${target} "${CORE_SRC}/${path}" "${generated}")
        get_filename_component(folder "${CORE_SRC}/${path}" DIRECTORY)
        set_property(SOURCE "${generated}" TARGET_DIRECTORY ${target} APPEND PROPERTY INCLUDE_DIRECTORIES "${folder}")
    endif()
endfunction()
# Replaces the bytes of the array declared as <declaration> with zeros.
function(emucored_wiiu_blank variable declaration)
    string(FIND "${${variable}}" "${declaration}" start)
    if(start EQUAL -1)
        message(FATAL_ERROR "The array ${declaration} is no longer in the pinned core")
    endif()
    string(SUBSTRING "${${variable}}" ${start} -1 tail)
    string(FIND "${tail}" "}" length)
    string(SUBSTRING "${tail}" 0 ${length} before)
    string(REGEX REPLACE "0x[0-9A-Fa-f][0-9A-Fa-f]" "0x00" after "${before}")
    if(before STREQUAL after)
        message(FATAL_ERROR "The array ${declaration} holds no bytes")
    endif()
    string(REPLACE "${before}" "${after}" changed "${${variable}}")
    set(${variable} "${changed}" PARENT_SCOPE)
endfunction()

# --- No console keys in our library -----------------------------------------------------------------------
# The upstream sources contain console keys. We ship none: the common key, which opens discs and installed titles, is
# read from the user's own files (WiiUConsoleKey.cpp), the rest belongs to amiibo and online services, which this
# version does not offer.
emucored_wiiu_read(source Cemu/ncrypto/ncrypto.cpp)
emucored_wiiu_blank(source "uint8 commonKey[16] = {")
emucored_replace_checked(source "\n\t\tAES128_CBC_decrypt(key.b, m_encryptedTitleKey, 16, commonKey, iv);"
    "\n\t\tif (!EmuCoreD_ReadCommonKey(commonKey))\n\t\t\tcemuLog_log(LogType::Force, \"The common key is in neither otp.bin nor keys.txt\");\n\t\tAES128_CBC_decrypt(key.b, m_encryptedTitleKey, 16, commonKey, iv);")
emucored_wiiu_use(CemuComponents Cemu/ncrypto/ncrypto.cpp "#include \"Common/precompiled.h\"\n#include \"Cemu/Logging/CemuLogging.h\"\nbool EmuCoreD_ReadCommonKey(uint8* key);\n${source}")
target_sources(CemuComponents PRIVATE "${BRIDGE_DIR}/WiiUConsoleKey.cpp")
emucored_wiiu_read(source Cemu/napi/napi_idbe.cpp)
emucored_wiiu_blank(source "static uint8 idbeAesKeys[4 * 16] =")
emucored_wiiu_blank(source "static uint8 idbeAesIv[16] =")
emucored_wiiu_use(CemuComponents Cemu/napi/napi_idbe.cpp "${source}")
emucored_wiiu_read(source Cemu/napi/napi_act.cpp)
foreach(header X-Nintendo-Client-ID X-Nintendo-Client-Secret)
    if(NOT source MATCHES "\"${header}\", \"[0-9a-f]+\"")
        message(FATAL_ERROR "The header ${header} is no longer in the pinned core")
    endif()
    string(REGEX REPLACE "(\"${header}\", )\"[0-9a-f]+\"" "\\1\"\"" source "${source}")
endforeach()
emucored_wiiu_use(CemuComponents Cemu/napi/napi_act.cpp "${source}")
emucored_wiiu_read(source Cafe/OS/libs/nn_idbe/nn_idbe.cpp)
emucored_wiiu_blank(source "static uint8 idbeAesKeys[4 * 16] =")
emucored_wiiu_blank(source "static uint8 idbeAesIv[16] =")
emucored_wiiu_use(CemuCafe Cafe/OS/libs/nn_idbe/nn_idbe.cpp "${source}")
emucored_wiiu_read(source Cafe/IOSU/nn/boss/boss_service.cpp)
emucored_wiiu_blank(source "uint8 bossAesKey[16] = {")
emucored_wiiu_use(CemuCafe Cafe/IOSU/nn/boss/boss_service.cpp "${source}")
emucored_wiiu_read(source Cafe/OS/libs/nn_nfp/AmiiboCrypto.h)
foreach(name dataKey_hmacKey dataKey_xorPad tagKey_hmacKey tagKey_xorPad)
    if(name MATCHES "xorPad")
        emucored_wiiu_blank(source "uint8 ${name}[32] = {")
    else()
        emucored_wiiu_blank(source "uint8 ${name}[16] = {")
    endif()
endforeach()
emucored_wiiu_blank(source "uint8 dataKey_magicBytes[14] = {")
emucored_wiiu_blank(source "uint8 tagKey_magicBytes[16] = {")
emucored_wiiu_use("" Cafe/OS/libs/nn_nfp/AmiiboCrypto.h "${source}")
emucored_wiiu_read(source Cafe/OS/libs/nn_nfp/nn_nfp.cpp)
emucored_wiiu_use(CemuCafe Cafe/OS/libs/nn_nfp/nn_nfp.cpp "${source}")
emucored_wiiu_read(source Cafe/IOSU/ccr_nfc/iosu_ccr_nfc.cpp)
foreach(name sNfcKey sNfcKeyIV sUnfixedInfosMagicBytes sLockedSecretMagicBytes sLockedSecretHmacKey sUnfixedInfosHmacKey)
    emucored_wiiu_blank(source "constexpr uint8 ${name}[] = {")
endforeach()
emucored_wiiu_use(CemuCafe Cafe/IOSU/ccr_nfc/iosu_ccr_nfc.cpp "${source}")
# Nor the sample line in a fresh keys.txt.
emucored_wiiu_read(source Cafe/Filesystem/FST/KeyCache.cpp)
if(NOT source MATCHES "# example key")
    message(FATAL_ERROR "The sample line is no longer in the pinned core")
endif()
string(REGEX REPLACE "\t\t\tfs_keys->writeString\\(\"[0-9a-f]+ # example key[^\n]*\n" "" source "${source}")
emucored_wiiu_use(CemuCafe Cafe/Filesystem/FST/KeyCache.cpp "${source}")

# --- A paused game stands still ---------------------------------------------------------------------------
# Upstream suspends the game's threads but its clock runs on, so a game comes back to a jump in time. Here the
# clock stops with the threads and goes on from the same tick.
emucored_wiiu_read(source Cafe/HW/Espresso/PPCTimer.cpp)
emucored_replace_checked(source "\tsTimerSpinlock.lock();\n\t_mm_mfence();\n"
    "\tsTimerSpinlock.lock();\n\tif (s_emucoredFrozen) [[unlikely]]\n\t{\n\t\tconst uint64 frozen = _tickSummary;\n\t\tsTimerSpinlock.unlock();\n\t\treturn frozen;\n\t}\n\t_mm_mfence();\n")
emucored_replace_checked(source "// thread safe\nuint64 PPCTimer_getFromRDTSC()"
    "static bool s_emucoredFrozen = false; // guarded by sTimerSpinlock\n\n// thread safe\nuint64 PPCTimer_getFromRDTSC()")
emucored_wiiu_use(CemuCafe Cafe/HW/Espresso/PPCTimer.cpp "${source}
void EmuCoreD_FreezeGuestClock(bool frozen)
{
	if (frozen)
		PPCTimer_getFromRDTSC(); // take the time up to this moment
	sTimerSpinlock.lock();
	if (s_emucoredFrozen && !frozen)
		_rdtscLastMeasure = __rdtsc(); // the pause does not count
	s_emucoredFrozen = frozen;
	sTimerSpinlock.unlock();
}
")
# No screen refresh is announced to a paused game either.
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteTiming.cpp)
emucored_replace_checked(source "void LatteTiming_signalVsync()\n{\n"
    "extern std::atomic_bool g_emucoredPaused;\nvoid LatteTiming_signalVsync()\n{\n\tif (g_emucoredPaused.load(std::memory_order_relaxed))\n\t\treturn;\n")
# The console's refresh follows the one of the display, see DisplayPhase.cpp.
emucored_replace_checked(source "\t\tuint64 vsyncTime = LatteTime_CalculateTimeBetweenVSync();\n"
    "\t\tconst uint64 frequency = HighResolutionTimer::getFrequency();\n\t\tuint64 vsyncTime = EmuCoreD_RefreshPeriodNs(LatteTime_CalculateTimeBetweenVSync() * 1000000000ull / frequency) * frequency / 1000000000ull;\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteTiming.cpp "#include \"Common/precompiled.h\"\nuint64 EmuCoreD_RefreshPeriodNs(uint64 nominal);\n${source}")
target_sources(CemuCafe PRIVATE "${BRIDGE_DIR}/DisplayPhase.cpp")

# --- An idle core rests -----------------------------------------------------------------------------------
# The main core of the console has to notice audio, alarms and new threads at once, so upstream lets it spin: one of the
# phone's cores ran at 100 % although the game needed a few percent of it. Sleeping in the kernel costs frames, since
# waking up is slow and the clock drops. Here the core stops with WFE between two looks: it goes on within nanoseconds when
# another core writes the watched word, and at the latest with the next event of the system timer (about 100 us). An alarm
# due sooner than that is awaited with ISB, which stops the core for some tens of cycles at a time.
# Some games poll with waits far shorter than the console could do: Hyrule Warriors asked for 29 and 490 ns, 1.5 million
# times a second, and each one here meant an alarm and two switches of threads. A wait that times out lasts at least
# short_wait_us now; an event still ends it at once.
emucored_wiiu_read(source Cafe/OS/libs/coreinit/coreinit_Thread.cpp)
emucored_replace_checked(source "\tCounterSemaphore g_coreRunQueueThreadCount[3];\n"
    "\tCounterSemaphore g_coreRunQueueThreadCount[3];\n\talignas(256) static struct { std::atomic<uint32> count = 0; uint8 alone[252]; } s_emucoredMainCoreNews; // changes when the main core gets a thread or an earlier alarm\n")
emucored_replace_checked(source "\t\t\tg_coreRunQueueThreadCount[i].increment();\n"
    "\t\t\tg_coreRunQueueThreadCount[i].increment();\n\t\t\tif (i == 1)\n\t\t\t\ts_emucoredMainCoreNews.count.fetch_add(1);\n")
emucored_replace_checked(source "\t\t\tg_coreRunQueueThreadCount[i].increment(); // make sure to wake up cores"
    "\t\t\ts_emucoredMainCoreNews.count.fetch_add(1), g_coreRunQueueThreadCount[i].increment(); // make sure to wake up cores")
emucored_replace_checked(source "\tvoid __OSWakeIdleMainCore()\n\t{\n"
    "\tvoid __OSWakeIdleMainCore()\n\t{\n\t\ts_emucoredMainCoreNews.count.fetch_add(1);\n")
emucored_replace_checked(source "\t// idle fiber per core if no thread is runnable\n"
"\t// Rests until something changed after <seen> was read, or for about 100 us.
	static void EmuCoreD_Rest(uint32 seen)
	{
		// without the timer's event stream WFE could stop for much longer
		static const bool s_enabled = PerfLog::Tunable(\"idle_rest\", 1) != 0 && (getauxval(AT_HWCAP) & (1ul << 2 /* HWCAP_EVTSTRM */)) != 0;
		if (!s_enabled)
			return;
		uint64 start, clock, time;
		__asm__ volatile(\"mrs %0, cntvct_el0; mrs %1, cntfrq_el0\" : \"=r\"(start), \"=r\"(clock));
		const uint64 now = coreinit::OSGetTime(), alarm = OSHostAlarm_GetSoonestAlarmTick();
		if (alarm <= now)
			return;
		const uint64 timerClock = (uint64)EspressoTime::GetTimerClock();
		if (alarm - now < timerClock / 1000000 * 150)
		{
			const uint64 wait = (alarm - now) * clock / timerClock;
			do
			{
				if (s_emucoredMainCoreNews.count.load(std::memory_order_acquire) != seen)
					return;
				__asm__ volatile(\"isb; mrs %0, cntvct_el0\" : \"=r\"(time) :: \"memory\");
			} while (time - start < wait);
			return;
		}
		do
		{
			uint32 count;
			__asm__ volatile(\"ldaxr %w0, [%1]\" : \"=r\"(count) : \"r\"(&s_emucoredMainCoreNews.count) : \"memory\");
			if (count != seen)
			{
				__asm__ volatile(\"clrex\" ::: \"memory\");
				return;
			}
			__asm__ volatile(\"wfe; mrs %0, cntvct_el0\" : \"=r\"(time) :: \"memory\"); // also ends for events that mean nothing here
		} while (time - start < clock / 10000);
	}

	// idle fiber per core if no thread is runnable\n")
emucored_replace_checked(source "\t\twhile (true)\n\t\t{\n\t\t\tif (!g_coreRunQueueThreadCount[coreIndex].isZero()) // avoid hammering"
    "\t\twhile (true)\n\t\t{\n\t\t\tconst uint32 news = s_emucoredMainCoreNews.count.load();\n\t\t\tif (!g_coreRunQueueThreadCount[coreIndex].isZero()) // avoid hammering")
emucored_replace_checked(source "\t\t\t\t\t\ts_mainCoreIdleSleeping.store(false, std::memory_order_relaxed);\n\t\t\t\t\t}\n"
    "\t\t\t\t\t\ts_mainCoreIdleSleeping.store(false, std::memory_order_relaxed);\n\t\t\t\t\t}\n\t\t\t\t\telse\n\t\t\t\t\t\tEmuCoreD_Rest(news);\n")
emucored_replace_checked(source "\tvoid OSSleepTicks(uint64 ticks)\n\t{\n"
    "\tvoid OSSleepTicks(uint64 ticks)\n\t{\n\t\tif (ticks != 0)\n\t\t\tticks = std::max<uint64>(ticks, EspressoTime::ConvertNsToTimerTicks(EmuCoreD_ShortestWaitNs()));\n")
emucored_replace_checked(source "\t// idle fiber per core if no thread is runnable\n"
    "\tuint64 EmuCoreD_ShortestWaitNs()\n\t{\n\t\tstatic const uint64 s_ns = PerfLog::Tunable(\"short_wait_us\", 10) * 1000;\n\t\treturn s_ns;\n\t}\n\n\t// idle fiber per core if no thread is runnable\n")
emucored_replace_checked(source "\tthread_local uint32 t_assignedCoreIndexTLS;\n\tthread_local Fiber* t_schedulerFiberTLS;\n"
    "#define t_assignedCoreIndexTLS EmuCoreD_Thread().coreIndex\n#define t_schedulerFiberTLS EmuCoreD_Thread().schedulerFiber\n")
emucored_wiiu_use(CemuCafe Cafe/OS/libs/coreinit/coreinit_Thread.cpp "#include <sys/auxv.h>\n#include \"${BRIDGE_DIR}/ThreadData.h\"\nnamespace coreinit { uint64 EmuCoreD_ShortestWaitNs(); }\n${source}")
emucored_wiiu_read(source Cafe/OS/libs/coreinit/coreinit_Synchronization.cpp)
emucored_replace_checked(source "\t\t\tWaitEventWithTimeoutData data;\n"
    "\t\t\ttimeout = std::max<uint64>(timeout, EmuCoreD_ShortestWaitNs());\n\n\t\t\tWaitEventWithTimeoutData data;\n")
emucored_wiiu_use(CemuCafe Cafe/OS/libs/coreinit/coreinit_Synchronization.cpp "#include \"Common/precompiled.h\"\nnamespace coreinit { uint64 EmuCoreD_ShortestWaitNs(); }\n${source}")

# --- Data of a host thread, see ThreadData.h --------------------------------------------------------------
emucored_wiiu_read(source Cafe/HW/Espresso/Interpreter/PPCInterpreterMain.cpp)
emucored_replace_checked(source "thread_local PPCInterpreter_t* ppcInterpreterCurrentInstance;\n"
    "#include \"${BRIDGE_DIR}/ThreadData.h\"\n#define ppcInterpreterCurrentInstance EmuCoreD_Thread().interpreter\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Espresso/Interpreter/PPCInterpreterMain.cpp "${source}")
emucored_wiiu_read(source Cafe/OS/libs/coreinit/coreinit_Scheduler.cpp)
emucored_replace_checked(source "thread_local sint32 s_schedulerLockCount = 0;\n"
    "#include \"${BRIDGE_DIR}/ThreadData.h\"\n#define s_schedulerLockCount EmuCoreD_Thread().schedulerLocks\n")
emucored_wiiu_use(CemuCafe Cafe/OS/libs/coreinit/coreinit_Scheduler.cpp "${source}")
emucored_wiiu_read(source util/Fiber/FiberFContext.cpp)
emucored_replace_checked(source "thread_local Fiber* sCurrentFiber = nullptr;\n"
    "#include \"${BRIDGE_DIR}/ThreadData.h\"\n#define sCurrentFiber EmuCoreD_Thread().fiber\n")
emucored_wiiu_use(CemuUtil util/Fiber/FiberFContext.cpp "${source}")

# --- The windows may change during play -------------------------------------------------------------------
# Upstream looks for a new TV window only after the old one was reported lost, gives up for good when a swapchain
# cannot be made, and builds the GamePad's swapchain on the caller's thread while the GPU thread uses it. Here the GPU
# thread takes over new windows by itself, also while the game is paused, and lets go of the old one first: Android
# does not let two surfaces use one window.
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.cpp)
emucored_replace_checked(source "\tVkSurfaceKHR surface = CreateAndroidSurface(instance, window);\n"
    "\tVkSurfaceKHR surface = CreateAndroidSurface(instance, window);\n\tif (&windowInfo == &WindowSystem::GetWindowInfo().canvas_main)\n\t\tg_emucoredTvWindow = window;\n")
emucored_replace_checked(source "VkSurfaceKHR VulkanRenderer::CreateFramebufferSurface("
    "std::atomic<void*> g_emucoredTvWindow = nullptr; // the window that shows the TV picture now\nstd::atomic_bool g_emucoredPadChanged = false; // set by the bridge, cleared once the GPU thread has followed\nextern std::atomic_bool g_emucoredPaused;\nstd::atomic_bool g_emucoredRedraw = false; // set by the bridge: a paused game draws nothing, so its last picture has to be shown again\n\nVkSurfaceKHR VulkanRenderer::CreateFramebufferSurface(")
emucored_replace_checked(source "\tif (chainInfo.surfaceWasLost)\n\t\tstateChanged = true;\n"
    "\tif (mainWindow && g_emucoredTvWindow.load() != WindowSystem::GetWindowInfo().canvas_main.surface.load())\n\t\tchainInfo.surfaceWasLost = true;\n\tif (chainInfo.surfaceWasLost)\n\t\tstateChanged = true;\n")
emucored_replace_checked(source "\tif(!skipCreate)\n\t{\n\t\tchainInfo.Create();\n\t}"
    "\tif(!skipCreate)\n\t{\n\t\twhile (true)\n\t\t{\n\t\t\tauto& window = WindowSystem::GetWindowInfo().canvas_main.surface;\n\t\t\tvoid* const tried = window.load();\n\t\t\ttry\n\t\t\t{\n\t\t\t\tchainInfo.Create();\n\t\t\t\tbreak;\n\t\t\t}\n\t\t\tcatch (const std::exception&)\n\t\t\t{\n\t\t\t\tif (!mainWindow)\n\t\t\t\t\tthrow;\n\t\t\t\t// the window went away in between: wait for the next one\n\t\t\t\tchainInfo.Cleanup();\n\t\t\t\tchainInfo.surfaceWasLost = true;\n\t\t\t\twindow.wait(tried);\n\t\t\t}\n\t\t}\n\t}")
set(follow_pad "\tif (g_emucoredPadChanged.load())\n\t{\n\t\tSubmitCommandBuffer();\n\t\tWaitDeviceIdle();\n\t\tm_padSwapchainInfo.reset();\n\t\tif (WindowSystem::GetWindowInfo().canvas_pad.surface.load() != nullptr)\n\t\t{\n\t\t\tint padWidth, padHeight;\n\t\t\tWindowSystem::GetPadWindowPhysSize(padWidth, padHeight);\n\t\t\ttry\n\t\t\t{\n\t\t\t\tInitializeSurface({padWidth, padHeight}, false);\n\t\t\t}\n\t\t\tcatch (const std::exception& ex)\n\t\t\t{\n\t\t\t\tcemuLog_log(LogType::Force, \"GamePad window: {}\", ex.what());\n\t\t\t\tm_padSwapchainInfo.reset();\n\t\t\t}\n\t\t}\n\t\tg_emucoredPadChanged = false;\n\t}\n")
emucored_replace_checked(source "void VulkanRenderer::NotifyLatteCommandProcessorIdle()\n{\n"
    "void EmuCoreD_ShowLastPictures();\nvoid VulkanRenderer::NotifyLatteCommandProcessorIdle()\n{\n${follow_pad}\tif (IsSwapchainInfoValid(true) && g_emucoredTvWindow.load() != WindowSystem::GetWindowInfo().canvas_main.surface.load())\n\t\tUpdateSwapchainProperties(true);\n\tif (g_emucoredPaused.load(std::memory_order_relaxed) && g_emucoredRedraw.exchange(false))\n\t\tEmuCoreD_ShowLastPictures();\n")
emucored_replace_checked(source "void VulkanRenderer::SwapBuffers(bool swapTV, bool swapDRC)\n{\n"
    "void VulkanRenderer::SwapBuffers(bool swapTV, bool swapDRC)\n{\n${follow_pad}")
emucored_replace_checked(source "\tVkResult result = vkQueuePresentKHR(m_presentQueue, &presentInfo);\n"
    "\tEmuCoreD_NotePresent();\n\tVkResult result = vkQueuePresentKHR(m_presentQueue, &presentInfo);\n")
emucored_replace_checked(source "\tVKRObjectTexture* srcVkObj = srcVk->GetImageObjUntracked();\n\tVKRObjectTexture* dstVkObj = dstVk->GetImageObjUntracked();\n"
    "\tEmuCoreD_NoteTextureUse(src->physAddress);\n\tVKRObjectTexture* srcVkObj = srcVk->GetImageObjUntracked();\n\tVKRObjectTexture* dstVkObj = dstVk->GetImageObjUntracked();\n")
emucored_replace_checked(source "\tauto* result = new LatteTextureReadbackInfoVk(m_logicalDevice, textureView);\n"
    "\tEmuCoreD_NoteTextureUse(textureView->baseTexture->physAddress);\n\tauto* result = new LatteTextureReadbackInfoVk(m_logicalDevice, textureView);\n")
# Clears wait for the render pass that draws on the picture, see PendingClears.h.
emucored_replace_checked(source "\tClearColorImage(vkTexture, sliceIndex, mipIndex, {r, g, b, a}, vkTexture->GetDefaultLayout());\n"
    "\tdraw_endRenderPass(PerfLog::RenderPassEnd::Clear);\n\tif (EmuCoreD_DeferColorClear(vkTexture, sliceIndex, mipIndex, {r, g, b, a}))\n\t\treturn;\n\tClearColorImage(vkTexture, sliceIndex, mipIndex, {r, g, b, a}, vkTexture->GetDefaultLayout());\n")
emucored_replace_checked(source "uint32 mipIndex, const VkClearColorValue& color, VkImageLayout outputLayout)\n{\n\tif(vkTexture->isDepth)\n"
    "uint32 mipIndex, const VkClearColorValue& color, VkImageLayout outputLayout)\n{\n\tEmuCoreD_FlushClearsOf(vkTexture);\n\tif(vkTexture->isDepth)\n")
emucored_replace_checked(source "\tauto imageObj = vkTexture->GetImageObj();\n\timageObj->flagForCurrentCommandBuffer();\n\n\tVkImageSubresourceLayers subresourceRange{};\n\tsubresourceRange.aspectMask = vkTexture->GetImageAspect();\n"
    "\tif (EmuCoreD_DeferDepthClear(vkTexture, sliceIndex, mipIndex, aspectMask, depthValue, stencilValue))\n\t\treturn;\n\tEmuCoreD_FlushClearsOf(vkTexture);\n\tauto imageObj = vkTexture->GetImageObj();\n\timageObj->flagForCurrentCommandBuffer();\n\n\tVkImageSubresourceLayers subresourceRange{};\n\tsubresourceRange.aspectMask = vkTexture->GetImageAspect();\n")
emucored_replace_checked(source "\t\tentry.loadOp = discardLoad ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VkDiagAttachmentOps::Get().colorLoad;\n"
    "\t\tentry.loadOp = discardLoad ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VkDiagAttachmentOps::Get().colorLoad;\n\t\tif (t_emucoredClearedColors & (1u << i))\n\t\t\tentry.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.cpp "#include \"${BRIDGE_DIR}/HiddenScreen.h\"\n#include \"${BRIDGE_DIR}/PendingClears.h\"\nextern thread_local uint8 t_emucoredClearedColors;\nvoid EmuCoreD_NotePresent();\n${source}")
# A new window would stay black while the game is paused: the last pictures are shown on it once more.
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteRenderTarget.cpp)
emucored_replace_checked(source "\tcemu_assert_debug(colorBufferSliceIndex == 0); // todo - support for non-zero slice\n\tLatteTextureView* texView = LatteTC_GetTextureSliceViewOrTryCreate(colorBufferPtr,"
    "\tfor (uint32 screen = 0; screen < 2; screen++)\n\t\tif (renderTarget & (screen == 0 ? RENDER_TARGET_TV : RENDER_TARGET_DRC))\n\t\t\ts_emucoredShown[screen] = {colorBufferPtr, colorBufferWidth, colorBufferHeight, colorBufferSliceIndex, colorBufferFormat, colorBufferPitch, colorBufferTilemode, colorBufferSwizzle};\n\tcemu_assert_debug(colorBufferSliceIndex == 0); // todo - support for non-zero slice\n\tLatteTextureView* texView = LatteTC_GetTextureSliceViewOrTryCreate(colorBufferPtr,")
emucored_replace_checked(source "void LatteRenderTarget_itHLECopyColorBufferToScanBuffer("
    "struct EmuCoreDShown\n{\n\tMPTR address = MPTR_NULL;\n\tuint32 width, height, slice, format, pitch;\n\tLatte::E_HWTILEMODE tileMode;\n\tuint32 swizzle;\n};\nstatic EmuCoreDShown s_emucoredShown[2]; // the last pictures of the TV and of the GamePad\n\nvoid LatteRenderTarget_itHLECopyColorBufferToScanBuffer(")
emucored_replace_checked(source "\tif ((renderTarget & (padWindowShowsTV ? RENDER_TARGET_TV : RENDER_TARGET_DRC)) && g_renderer->IsPadWindowActive())\n"
    "\tconst bool shownOnMain = ((renderTarget & RENDER_TARGET_TV) && !showDRC) || ((renderTarget & RENDER_TARGET_DRC) && showDRC);\n\tconst bool shownOnPad = (renderTarget & (padWindowShowsTV ? RENDER_TARGET_TV : RENDER_TARGET_DRC)) && g_renderer->IsPadWindowActive();\n\tif (shownOnMain || shownOnPad)\n\t\tEmuCoreD_NoteShown(texView->baseTexture->physAddress);\n\tif (shownOnPad)\n")
emucored_replace_checked(source "\tif (((renderTarget & RENDER_TARGET_TV) && !showDRC) || ((renderTarget & RENDER_TARGET_DRC) && showDRC))\n" "\tif (shownOnMain)\n")
emucored_replace_checked(source "\t// clear color buffer (if flag set)\n"
    "\tif ((clearMask & 1) != 0 && EmuCoreD_SkipClear(colorBufferMPTR))\n\t\tclearMask &= ~1u;\n\tif (hasDepthClear && (hasStencilClear || (depthBufferFormat != Latte::E_GX2SURFFMT::D24_S8_UNORM && depthBufferFormat != Latte::E_GX2SURFFMT::D24_S8_FLOAT && depthBufferFormat != Latte::E_GX2SURFFMT::D32_S8_FLOAT)) && EmuCoreD_SkipClear(depthBufferMPTR))\n\t\thasDepthClear = hasStencilClear = false;\n\t// clear color buffer (if flag set)\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteRenderTarget.cpp "#include \"${BRIDGE_DIR}/HiddenScreen.h\"\n${source}
void EmuCoreD_ShowLastPictures()
{
	for (uint32 screen = 0; screen < 2; screen++)
		if (const EmuCoreDShown shown = s_emucoredShown[screen]; shown.address != MPTR_NULL)
			LatteRenderTarget_itHLECopyColorBufferToScanBuffer(shown.address, shown.width, shown.height, shown.slice, shown.format, shown.pitch, shown.tileMode, shown.swizzle, screen == 0 ? RENDER_TARGET_TV : RENDER_TARGET_DRC);
	g_renderer->SwapBuffers(true, true);
}
")
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/SwapchainInfoVk.cpp)
emucored_replace_checked(source "\tauto newSurface = VulkanRenderer::CreateFramebufferSurface(m_instance, windowHandleInfo, &m_currentWindow);\n\tvkDestroySurfaceKHR(m_instance, m_surface, nullptr);\n\tm_surface = newSurface;\n"
    "\tvkDestroySurfaceKHR(m_instance, m_surface, nullptr);\n\tm_surface = VK_NULL_HANDLE;\n\tm_surface = VulkanRenderer::CreateFramebufferSurface(m_instance, windowHandleInfo, &m_currentWindow);\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/SwapchainInfoVk.cpp "${source}")

# --- The picture nobody sees is not drawn, see HiddenScreen.h ----------------------------------------------
target_sources(CemuCafe PRIVATE "${BRIDGE_DIR}/HiddenScreen.cpp" "${BRIDGE_DIR}/PendingClears.cpp")
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/VulkanSurfaceCopy.cpp)
emucored_replace_checked(source "\t// scale copy size to effective size\n\tsint32 effectiveCopyWidth = width;\n"
    "\tEmuCoreD_NoteTextureUse(sourceTexture->physAddress);\n\t// scale copy size to effective size\n\tsint32 effectiveCopyWidth = width;\n")
emucored_replace_checked(source "void VulkanRenderer::surfaceCopy_notifyTextureRelease(LatteTextureVk* hostTexture)\n{\n"
    "void VulkanRenderer::surfaceCopy_notifyTextureRelease(LatteTextureVk* hostTexture)\n{\n\tEmuCoreD_ForgetClears(hostTexture);\n")
emucored_replace_checked(source "void VulkanRenderer::surfaceCopy_cleanup()\n{\n"
    "void VulkanRenderer::surfaceCopy_cleanup()\n{\n\tEmuCoreD_ReleaseClearPasses();\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/VulkanSurfaceCopy.cpp "#include \"${BRIDGE_DIR}/HiddenScreen.h\"\n#include \"${BRIDGE_DIR}/PendingClears.h\"\n${source}")
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/VulkanRendererCore.cpp)
emucored_replace_checked(source "\t\t\tdebug_printf(\"Drawcall with no color buffer or depth buffer attached\\n\");\n\t\t\tm_state.drawSequenceSkip = true;\n\t\t\treturn; // no render target\n\t\t}\n"
    "\t\t\tdebug_printf(\"Drawcall with no color buffer or depth buffer attached\\n\");\n\t\t\tm_state.drawSequenceSkip = true;\n\t\t\treturn; // no render target\n\t\t}\n\t\tif (EmuCoreD_SkipDraws(streamoutEnable || !m_occlusionQueries.list_currentlyActiveQueries.empty(), g_emucoredFirstDrawVertices))\n\t\t{\n\t\t\tm_state.drawSequenceSkip = s_emucoredLeftOut = true;\n\t\t\treturn;\n\t\t}\n")
emucored_replace_checked(source "\tm_state.drawSequenceSkip = false;\n\tm_inDrawSequence = true;\n"
    "\tm_state.drawSequenceSkip = s_emucoredLeftOut = false;\n\tm_inDrawSequence = true;\n")
emucored_replace_checked(source "void VulkanRenderer::draw_beginSequence()\n"
    "uint32 g_emucoredFirstDrawVertices = 0; // set by the command processor\nstatic bool s_emucoredLeftOut = false;	// the draws are left out, their targets stay as they are\n\nvoid VulkanRenderer::draw_beginSequence()\n")
emucored_replace_checked(source "\tif (pixelShader)\n\t\tLatteRenderTarget_trackUpdates();\n"
    "\tif (pixelShader && !s_emucoredLeftOut)\n\t\tLatteRenderTarget_trackUpdates();\n")
emucored_replace_checked(source "\tm_state.descriptorSetsChanged = true;\n\n\tif (!m_pendingSoCopies.empty())\n\t\tstreamout_flushPendingCopiesIfRead();\n\tdraw_setRenderPass();\n\t// the set that samples the copies is for this draw only"
    "\tm_state.descriptorSetsChanged = true;\n\tfor (VkDescriptorSetInfo* ds : {vertexDS, pixelDS, geometryDS})\n\t\tif (ds)\n\t\t\tfor (LatteTextureVk* texture : ds->list_fboCandidates)\n\t\t\t\tEmuCoreD_NoteTextureUse(texture->physAddress);\n\n\tif (!m_pendingSoCopies.empty())\n\t\tstreamout_flushPendingCopiesIfRead();\n\tdraw_setRenderPass();\n\t// the set that samples the copies is for this draw only")
emucored_replace_checked(source "\tif (!m_state.activeRenderpassFBO)\n\t\treturn;\n\tPerfLog::RenderPassEnded(reason);\n"
    "\tif (!m_state.activeRenderpassFBO)\n\t{\n\t\tEmuCoreD_FlushClears(reason);\n\t\treturn;\n\t}\n\tPerfLog::RenderPassEnded(reason);\n")
emucored_replace_checked(source "\tsync_RenderPassStoreTextures(m_state.activeRenderpassFBO);\n\tm_state.activeRenderpassFBO = nullptr;\n"
    "\tsync_RenderPassStoreTextures(m_state.activeRenderpassFBO);\n\tm_state.activeRenderpassFBO = nullptr;\n\tEmuCoreD_FlushClears(reason);\n")
emucored_replace_checked(source "void VulkanRenderer::draw_setRenderPass()\n{\n\tCachedFBOVk* fboVk = m_state.activeFBO;\n"
    "static EmuCoreDClearPass s_emucoredClears; // what the last render pass started with\n\nvoid VulkanRenderer::draw_setRenderPass()\n{\n\tCachedFBOVk* fboVk = m_state.activeFBO;\n\tif ((m_state.descriptorSetsChanged || !m_state.activeRenderpassFBO) && EmuCoreD_SamplesWaitingClear({m_state.activeVertexDS, m_state.activeGeometryDS, m_state.activePixelDS}))\n\t\tdraw_endRenderPass(PerfLog::RenderPassEnd::Other);\n")
emucored_replace_checked(source "\t// the active pass skips the depth/stencil store, but this draw writes them: restart it with the store\n"
    "\t// the draw samples what this pass has cleared: only the end of the pass puts the clear where it can be read\n\tif (selfDependencyNeedsPassSplit && m_state.activeRenderpassFBO == fboVk && s_emucoredClears.Covers(currentSelfDependencyInfo.GetAspectMask(), currentSelfDependencyInfo.colorAttachmentMask))\n\t{\n\t\toverridePassReuse = true;\n\t\tkeptForSelfDependency = false;\n\t}\n\t// the active pass skips the depth/stencil store, but this draw writes them: restart it with the store\n")
emucored_replace_checked(source "PerfLog::RenderPassEnd::SelfDependency : PerfLog::RenderPassEnd::Fbo);\n"
    "PerfLog::RenderPassEnd::SelfDependency : PerfLog::RenderPassEnd::Fbo);\n\ts_emucoredClears = EmuCoreD_TakeClears(fboVk, m_state.currentCommandBuffer);\n")
emucored_replace_checked(source "\tm_state.renderPassDepthStoreNone = canSkipDepthStore && "
    "\tm_state.renderPassDepthStoreNone = canSkipDepthStore && !(s_emucoredClears.aspects & kDepthStencil) && ")
emucored_replace_checked(source "\t\tVkRenderPass renderPass = vkObjRenderPass->m_renderPass;\n"
    "\t\tif (s_emucoredClears.renderPass)\n\t\t\tvkObjRenderPass = s_emucoredClears.renderPass;\n\t\tVkRenderPass renderPass = vkObjRenderPass->m_renderPass;\n")
emucored_replace_checked(source "\t\trenderPassInfo.clearValueCount = 0;\n"
    "\t\trenderPassInfo.clearValueCount = s_emucoredClears.count;\n\t\trenderPassInfo.pClearValues = s_emucoredClears.values.data();\n")
emucored_replace_checked(source "\tm_state.renderPassWrittenAspects = 0;\n\tm_state.renderPassDepthTested = false;\n\tm_state.renderPassWrittenColorMask = 0;\n"
    "\tm_state.renderPassWrittenAspects = s_emucoredClears.aspects;\n\tm_state.renderPassDepthTested = false;\n\tm_state.renderPassWrittenColorMask = s_emucoredClears.colors;\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/VulkanRendererCore.cpp "#include \"${BRIDGE_DIR}/HiddenScreen.h\"\n#include \"${BRIDGE_DIR}/PendingClears.h\"\n${source}")

emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteCommandProcessor.cpp)
foreach(packet "INDEX_2;3" "INDEX_AUTO;0" "INDEX_IMMD;0")
    list(GET packet 0 name)
    list(GET packet 1 position)
    set(before "${source}")
    string(REGEX REPLACE "(case IT_DRAW_${name}:[^}]*)(drawPassCtx\\.beginDrawPass\\(\\);[^}]*LatteCP_itDraw[A-Za-z0-9]*\\()([A-Za-z]+),"
        "\\1g_emucoredFirstDrawVertices = (uint32)\\3[${position}];\n\\2\\3," source "${source}")
    if(source STREQUAL before)
        message(FATAL_ERROR "Wii U core: LatteCommandProcessor.cpp has no draw packet ${name}")
    endif()
endforeach()
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteCommandProcessor.cpp "#include \"Common/precompiled.h\"\nextern uint32 g_emucoredFirstDrawVertices;\n${source}")

# --- The interpreter as a reference for the recompiler ----------------------------------------------------
emucored_wiiu_read(source Cafe/HW/Espresso/Interpreter/PPCInterpreterImpl.cpp)
emucored_replace_checked(source "#include \"PPCInterpreterHelper.h\"\n"
    "#include \"PPCInterpreterHelper.h\"\n#include \"${BRIDGE_DIR}/PairedSingleConversion.h\"\n#define dequantize EmuCoreD_Dequantize\n#define quantize EmuCoreD_Quantize\n")
# ps_cmpo1 was missing
emucored_replace_checked(source "\t\t\t\tcase 2: // Assassin's Creed 3, Sonic All Stars Racing\n" "\t\t\t\tcase 2: // Assassin's Creed 3, Sonic All Stars Racing\n\t\t\t\tcase 3:\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Espresso/Interpreter/PPCInterpreterImpl.cpp "${source}")
# The console rounds a multiply-add once.
foreach(unit PPCInterpreterPS PPCInterpreterFPU)
    emucored_wiiu_read(source Cafe/HW/Espresso/Interpreter/${unit}.cpp)
    if(unit STREQUAL "PPCInterpreterPS")
        foreach(half 0 1)
            emucored_replace_checked(source "(float)((float)(hCPU->fpr[frA].fp${half} * roundTo25BitAccuracy(hCPU->fpr[frC].fp${half})) + hCPU->fpr[frB].fp${half})"
                "(float)(hCPU->fpr[frA].fp${half} * roundTo25BitAccuracy(hCPU->fpr[frC].fp${half}) + hCPU->fpr[frB].fp${half})")
        endforeach()
    endif()
    string(REGEX REPLACE "(hCPU->fpr\\[frA\\]\\.fpr?[01]?) \\* (roundTo25BitAccuracy\\(hCPU->fpr\\[frC\\]\\.fpr?[01]?\\)|c|hCPU->fpr\\[frC\\]\\.fpr?[01]?) ([+-]) (hCPU->fpr\\[frB\\]\\.fpr?[01]?)"
        "__builtin_fma(\\1, \\2, \\3\\4)" fused "${source}")
    if(fused STREQUAL source)
        message(FATAL_ERROR "Multiply-add of ${unit} no longer matches the pinned core")
    endif()
    emucored_wiiu_use(CemuCafe Cafe/HW/Espresso/Interpreter/${unit}.cpp "${fused}")
endforeach()
# mcrxr: the field was cut off and its bits were in the wrong order
emucored_wiiu_read(source Cafe/HW/Espresso/Interpreter/PPCInterpreterOPC.cpp)
emucored_replace_checked(source "\tcr = (Opcode >> (31 - 8)) & 7;\n\tcr >>= 2;\n" "\tcr = (Opcode >> (31 - 8)) & 7;\n")
foreach(bit 0 1 2 3)
    math(EXPR from "3 - ${bit}")
    emucored_replace_checked(source "ppc_setCRBit(hCPU, cr * 4 + ${bit}, (xerBits >> ${bit}) & 1);" "ppc_setCRBit(hCPU, cr * 4 + ${bit}, (xerBits >> ${from}) & 1);")
endforeach()
emucored_wiiu_use(CemuCafe Cafe/HW/Espresso/Interpreter/PPCInterpreterOPC.cpp "${source}")

# --- Our versions of whole files --------------------------------------------------------------------------
file(GLOB_RECURSE overlay CONFIGURE_DEPENDS RELATIVE "${BRIDGE_DIR}/../overlay" "${BRIDGE_DIR}/../overlay/*.cpp")
foreach(path IN LISTS overlay)
    get_filename_component(own "${BRIDGE_DIR}/../overlay/${path}" ABSOLUTE)
    emucored_use_source(CemuCafe "${CORE_SRC}/${path}" "${own}")
    get_filename_component(folder "${CORE_SRC}/${path}" DIRECTORY)
    set_property(SOURCE "${own}" TARGET_DIRECTORY CemuCafe APPEND PROPERTY INCLUDE_DIRECTORIES "${folder}")
endforeach()

# --- Messages reach the app -------------------------------------------------------------------------------
emucored_wiiu_read(source gui/androidgui/AndroidWindowSystem.cpp)
emucored_replace_checked(source "std::optional<WindowSystem::ErrorCategory> /*errorId*/)\n{\n}"
    "std::optional<WindowSystem::ErrorCategory> /*errorId*/)\n{\n\tEmuCoreD_ShowCoreMessage(message);\n}")
emucored_replace_checked(source "#include \"../interface/WindowSystem.h\"\n" "#include \"gui/interface/WindowSystem.h\"\nvoid EmuCoreD_ShowCoreMessage(std::string_view message);\n")
emucored_wiiu_use(CemuAndroidGui gui/androidgui/AndroidWindowSystem.cpp "${source}")
# Player builds keep the core's log in its own file only.
if(NOT EMUCORED_DIAGNOSTICS)
    emucored_wiiu_read(source Cemu/Logging/CemuLogging.cpp)
    emucored_replace_checked(source "\t__android_log_write(ANDROID_LOG_INFO, \"Cemu\", std::string(text).c_str());\n" "")
    emucored_wiiu_use(CemuComponents Cemu/Logging/CemuLogging.cpp "${source}")
endif()

add_library(emucored_wiiu SHARED
    "${BRIDGE_DIR}/WiiUEvents.cpp" "${BRIDGE_DIR}/WiiUFiles.cpp" "${BRIDGE_DIR}/WiiUInput.cpp"
    "${BRIDGE_DIR}/WiiUOptions.cpp" "${BRIDGE_DIR}/WiiUPacks.cpp" "${BRIDGE_DIR}/WiiUProbe.cpp"
    "${BRIDGE_DIR}/WiiURuntime.cpp" "${BRIDGE_DIR}/WiiUJni.cpp")
target_precompile_headers(emucored_wiiu PRIVATE "${CORE_SRC}/Common/precompiled.h")
target_include_directories(emucored_wiiu PRIVATE "${CORE_SRC}" "${BRIDGE_DIR}")
target_compile_definitions(emucored_wiiu PRIVATE VK_USE_PLATFORM_ANDROID_KHR
    EMUCORED_DIAGNOSTICS=$<BOOL:${EMUCORED_DIAGNOSTICS}>)
target_compile_options(emucored_wiiu PRIVATE -Wno-multichar -Wno-invalid-offsetof -Wno-switch -Wno-ignored-attributes
    -Wno-ambiguous-reversed-operator -Wno-deprecated-enum-enum-conversion)
target_link_libraries(emucored_wiiu PRIVATE CemuCommon CemuAudio CemuComponents CemuCafe CemuBin CemuGui
    CemuInput CemuConfig CemuUtil ZArchive::zarchive stb android log mediandk)
target_link_options(emucored_wiiu PRIVATE "-Wl,--no-undefined" "-Wl,--exclude-libs,ALL" "-Wl,-z,max-page-size=16384"
    "-Wl,-Bsymbolic-functions" "-Wl,--version-script=${BRIDGE_DIR}/exports.map")
set_property(TARGET emucored_wiiu APPEND PROPERTY LINK_DEPENDS "${BRIDGE_DIR}/exports.map")

# Tools for development, built by oracle/build.sh into a folder of their own. Linked quickly instead of optimally.
option(EMUCORED_WIIU_ORACLE "Build the recompiler and renderer checks" OFF)
if(EMUCORED_WIIU_ORACLE)
    set_target_properties(CemuCommon CemuAudio CemuComponents CemuCafe CemuBin CemuGui CemuAndroidGui CemuInput CemuConfig
        CemuUtil emucored_wiiu PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF INTERPROCEDURAL_OPTIMIZATION OFF)
    include("${BRIDGE_DIR}/../oracle/Oracle.cmake")
    set_target_properties(wiiu_oracle PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
endif()
