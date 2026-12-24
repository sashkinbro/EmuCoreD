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
    "\tEmuCoreD_NoteTextureUse(textureView->baseTexture->physAddress);\n\ttextureView = EmuCoreD_OriginalSize(textureView);\n\tauto* result = new LatteTextureReadbackInfoVk(m_logicalDevice, textureView);\n")
# Clears wait for the render pass that draws on the picture, see PendingClears.h.
emucored_replace_checked(source "\tClearColorImage(vkTexture, sliceIndex, mipIndex, {r, g, b, a}, vkTexture->GetDefaultLayout());\n"
    "\tdraw_endRenderPass(PerfLog::RenderPassEnd::Clear);\n\tif (EmuCoreD_DeferColorClear(vkTexture, sliceIndex, mipIndex, {r, g, b, a}))\n\t\treturn;\n\tClearColorImage(vkTexture, sliceIndex, mipIndex, {r, g, b, a}, vkTexture->GetDefaultLayout());\n")
emucored_replace_checked(source "uint32 mipIndex, const VkClearColorValue& color, VkImageLayout outputLayout)\n{\n\tif(vkTexture->isDepth)\n"
    "uint32 mipIndex, const VkClearColorValue& color, VkImageLayout outputLayout)\n{\n\tEmuCoreD_FlushClearsOf(vkTexture);\n\tif(vkTexture->isDepth)\n")
emucored_replace_checked(source "\tauto imageObj = vkTexture->GetImageObj();\n\timageObj->flagForCurrentCommandBuffer();\n\n\tVkImageSubresourceLayers subresourceRange{};\n\tsubresourceRange.aspectMask = vkTexture->GetImageAspect();\n"
    "\tif (EmuCoreD_DeferDepthClear(vkTexture, sliceIndex, mipIndex, aspectMask, depthValue, stencilValue))\n\t\treturn;\n\tEmuCoreD_FlushClearsOf(vkTexture);\n\tauto imageObj = vkTexture->GetImageObj();\n\timageObj->flagForCurrentCommandBuffer();\n\n\tVkImageSubresourceLayers subresourceRange{};\n\tsubresourceRange.aspectMask = vkTexture->GetImageAspect();\n")
emucored_replace_checked(source "\t\tentry.loadOp = discardLoad ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VkDiagAttachmentOps::Get().colorLoad;\n"
    "\t\tentry.loadOp = discardLoad ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VkDiagAttachmentOps::Get().colorLoad;\n\t\tif (t_emucoredClearedColors & (1u << i))\n\t\t\tentry.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;\n")
# Copies that stretch, see ResolutionScale.h
emucored_replace_checked(source "\telse\n\t\tvkCmdCopyImage(m_state.currentCommandBuffer, srcVkObj->m_image, VK_IMAGE_LAYOUT_GENERAL, dstVkObj->m_image, VK_IMAGE_LAYOUT_GENERAL, 1, &region);\n"
    "\telse if (s_emucoredStretch.width)\n\t{\n\t\tVkImageBlit blit{};\n\t\tblit.srcSubresource = region.srcSubresource;\n\t\tblit.srcOffsets[0] = region.srcOffset;\n\t\tblit.srcOffsets[1] = {region.srcOffset.x + (sint32)region.extent.width, region.srcOffset.y + (sint32)region.extent.height, 1};\n\t\tblit.dstSubresource = region.dstSubresource;\n\t\tblit.dstOffsets[0] = region.dstOffset;\n\t\tblit.dstOffsets[1] = {region.dstOffset.x + (sint32)s_emucoredStretch.width, region.dstOffset.y + (sint32)s_emucoredStretch.height, 1};\n\t\tVkFormatProperties properties{};\n\t\tvkGetPhysicalDeviceFormatProperties(m_physicalDevice, srcVkObj->m_format, &properties);\n\t\tconst bool smooth = region.srcSubresource.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT && (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);\n\t\tvkCmdBlitImage(m_state.currentCommandBuffer, srcVkObj->m_image, VK_IMAGE_LAYOUT_GENERAL, dstVkObj->m_image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit, smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);\n\t}\n\telse\n\t\tvkCmdCopyImage(m_state.currentCommandBuffer, srcVkObj->m_image, VK_IMAGE_LAYOUT_GENERAL, dstVkObj->m_image, VK_IMAGE_LAYOUT_GENERAL, 1, &region);\n")
emucored_replace_checked(source "void VulkanRenderer::texture_copyImageSubData("
    "static VkExtent2D s_emucoredStretch{};\nvoid EmuCoreD_StretchNextCopy(uint32 width, uint32 height) { s_emucoredStretch = {width, height}; }\n\nvoid VulkanRenderer::texture_copyImageSubData(")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.cpp "#include \"${BRIDGE_DIR}/ResolutionScale.h\"\n#include \"${BRIDGE_DIR}/HiddenScreen.h\"\n#include \"${BRIDGE_DIR}/PendingClears.h\"\nextern thread_local uint8 t_emucoredClearedColors;\nvoid EmuCoreD_NotePresent();\n${source}")
# A new window would stay black while the game is paused: the last pictures are shown on it once more.
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteShader.cpp)
emucored_replace_checked(source "\t\tshaderSrc.assign(*customShaderSrc);\n"
    "\t\tshaderSrc.assign(*customShaderSrc);\n\t\tcemuLog_log(LogType::Force, \"Shader {:016x}_{:016x} comes from a graphic pack\", shader->baseHash, shader->auxHash);\n")
# Replaced vertex shaders keep the exact position too (see LatteDecompilerEmitGLSLHeader.hpp below)
emucored_replace_checked(source "\t\tshader->isCustomShader = true;\n"
    "\t\tshader->isCustomShader = true;\n\t\tif (const auto at = shaderSrc.find(\"\\tvec4 gl_Position;\"); shaderType != RendererShader::ShaderType::kFragment && at != std::string::npos)\n\t\t\tshaderSrc.insert(at + 1, \"invariant precise \");\n")
emucored_replace_checked(source "\t// CB_SHADER_MASK can remap pixel shader outputs\n\tauxHash = (auxHash >> 3) | (auxHash << 61);\n\tauxHash += (uint64)contextRegisters[mmCB_SHADER_MASK];\n"
    "\t// CB_SHADER_MASK can remap pixel shader outputs\n\tauxHash = (auxHash >> 3) | (auxHash << 61);\n\tauxHash += (uint64)contextRegisters[mmCB_SHADER_MASK];\n\tif (const uint32 unwritten = EmuCoreD_UnwrittenTargets(contextRegisters))\n\t\tauxHash = std::rotl<uint64>(auxHash, 11) ^ (unwritten * 0x9E3779B97F4A7C15ull);\n")
# A vertex description that was not used for three frames may be another one by now (Cemu fa7a265)
emucored_replace_checked(source "\tauto it = s_shaderStateCache.find(h);\n\tif (it != s_shaderStateCache.end())\n\t{\n\t\tshaderStateInfo = &it->second;\n"
    "\tauto it = s_shaderStateCache.find(h);\n\tif (it != s_shaderStateCache.end() && LatteGPUState.frameCounter - it->second.lastAccessFrameCount >= 3 && it->second.fetchShader && it->second.fetchShader->m_cacheHash != LatteFetchShader::CalculateCacheHash(memory_getPointerFromPhysicalOffset(fsProgramAddr), fsProgramSize))\n\t{\n\t\tLatteSHRC_RemoveShaderStateCacheEntryByKey(h);\n\t\tit = s_shaderStateCache.end();\n\t}\n\tif (it != s_shaderStateCache.end())\n\t{\n\t\tshaderStateInfo = &it->second;\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteShader.cpp "#include \"${BRIDGE_DIR}/ShaderFixes.h\"\n${source}")

# A game often draws an object twice: its depth first, its colour later with another shader. The console computes the
# same position both times. A phone's driver may round the two differently, and then pieces of the object are missing.
# "invariant precise" makes it compute them alike. The compiled shaders of before must not be used any more.
emucored_wiiu_read(header Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerEmitGLSLHeader.hpp)
emucored_replace_checked(header "src->add(\"out gl_PerVertex\" _CRLF);\n\t\t\tsrc->add(\"{\" _CRLF);\n\t\t\tsrc->add(\"\tvec4 gl_Position;\" _CRLF);\n"
    "src->add(\"out gl_PerVertex\" _CRLF);\n\t\t\tsrc->add(\"{\" _CRLF);\n\t\t\tstatic const bool s_exactPosition = PerfLog::Tunable(\"exact_position\", 1) != 0;\n\t\t\tsrc->add(s_exactPosition ? \"\tinvariant precise vec4 gl_Position;\" _CRLF : \"\tvec4 gl_Position;\" _CRLF);\n")
emucored_wiiu_use("" Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerEmitGLSLHeader.hpp "${header}")
emucored_wiiu_read(source Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerEmitGLSL.cpp)
emucored_replace_checked(source "#include \"Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerEmitGLSLHeader.hpp\""
    "#include \"${CMAKE_BINARY_DIR}/emucored/Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerEmitGLSLHeader.hpp\"")
# Targets that the draw may write but the shader has no value for (ShaderFixes.h)
emucored_replace_checked(source "\t// header part (definitions for inputs and outputs)\n\tLatteDecompiler::emitHeader(shaderContext);\n"
    "\tconst uint32 unwrittenTargets = shaderContext->shaderType == LatteConst::ShaderType::Pixel ? EmuCoreD_UnwrittenTargets(shaderContext->contextRegisters) & ~shader->pixelColorOutputMask : 0;\n\tshader->pixelColorOutputMask |= unwrittenTargets;\n\t// header part (definitions for inputs and outputs)\n\tLatteDecompiler::emitHeader(shaderContext);\n")
emucored_replace_checked(source "\tsrc->add(\"void main()\" _CRLF);\n\tsrc->add(\"{\" _CRLF);\n"
    "\tsrc->add(\"void main()\" _CRLF);\n\tsrc->add(\"{\" _CRLF);\n\tfor (uint32 i = 0; i < 8; i++)\n\t\tif (unwrittenTargets & (1u << i))\n\t\t\tsrc->addFmt(\"passPixelColor{} = vec4(0.0);\" _CRLF, i);\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerEmitGLSL.cpp "#include \"${BRIDGE_DIR}/ShaderFixes.h\"\n#include \"Cafe/HW/Latte/Core/LattePerfLog.h\"\n${source}")
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/RendererShaderVk.cpp)
string(REPLACE "if (m_glslCode.find(\"relW0\") != std::string::npos)" "if (m_glslCode.find(\"invariant precise vec4 gl_Position\") != std::string::npos)\n\t\t\th2 ^= 0x4558504F5331ull;\n\t\tif (m_glslCode.find(\"relW0\") != std::string::npos)" source "${source}")
string(REGEX MATCHALL "0x4558504F5331ull" emucored_places "${source}")
list(LENGTH emucored_places emucored_count)
if(NOT emucored_count EQUAL 2)
    message(FATAL_ERROR "The shader cache of the pinned core has changed")
endif()
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/RendererShaderVk.cpp "${source}")

# The name of a pack's shader file is two 64 bit numbers: read them the same way on every Android version
emucored_wiiu_read(source Cafe/GraphicPack/GraphicPack2.cpp)
emucored_replace_checked(source "if (filename.size() < 256 && swscanf(filename.c_str(), L\"%\" SCNx64 \"_%\" SCNx64 \"_%ls\", &shader_base_hash, &shader_aux_hash, shader_type) == 3)\n"
    "if (EmuCoreD_ShaderFileName(p.filename().string(), shader_base_hash, shader_aux_hash, shader_type))\n")
emucored_replace_checked(source "void GraphicPack2::LoadShaders()\n"
    "template<size_t N>\nstatic bool EmuCoreD_ShaderFileName(const std::string& name, uint64& base, uint64& aux, wchar_t (&type)[N])\n{\n\tconst char* const end = name.data() + name.size();\n\tconst auto first = std::from_chars(name.data(), end, base, 16);\n\tif (first.ec != std::errc() || first.ptr == end || *first.ptr != '_')\n\t\treturn false;\n\tconst auto second = std::from_chars(first.ptr + 1, end, aux, 16);\n\tif (second.ec != std::errc() || second.ptr == end || *second.ptr != '_' || size_t(end - second.ptr) > N)\n\t\treturn false;\n\tstd::copy(second.ptr + 1, end, type);\n\treturn true;\n}\n\nvoid GraphicPack2::LoadShaders()\n")
emucored_wiiu_use(CemuCafe Cafe/GraphicPack/GraphicPack2.cpp "#include <charconv>\n${source}")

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
# A picture without a format takes no colours (Cemu 2a7f632)
emucored_replace_checked(source "\t\tif (regView[mmCB_COLOR0_BASE + i] == MPTR_NULL) [[unlikely]]\n"
    "\t\tif (regView[mmCB_COLOR0_BASE + i] == MPTR_NULL || ((regView[mmCB_COLOR0_INFO + i] >> 2) & 0x3F) == 0) [[unlikely]]\n")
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

# --- The internal resolution, see ResolutionScale.h ---------------------------------------------------------
target_sources(CemuCafe PRIVATE "${BRIDGE_DIR}/ResolutionScale.cpp")
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteTexture.cpp)
emucored_replace_checked(source "\t// calculate number of potential mip levels (from effective size)\n"
    "\tEmuCoreD_ChooseSize(*this);\n\n\t// calculate number of potential mip levels (from effective size)\n")
emucored_replace_checked(source "\t\t//cemuLog_logDebug(LogType::Force, \"If these textures are not meant to share data you can ignore this\");\n\t\treturn;\n"
    "\t\tEmuCoreD_CopyRescaled(srcTexture, srcMip, srcX, srcY, srcSlice, dstTexture, dstMip, dstX, dstY, dstSlice, width, height, sliceCount);\n\t\treturn;\n")
emucored_replace_checked(source "effectiveWidth_src, effectiveHeight_src, (uint32)srcTexture->format, 0);\n\t\treturn;\n\t}\n"
    "effectiveWidth_src, effectiveHeight_src, (uint32)srcTexture->format, 0);\n\t\trescaled = true;\n\t}\n")
emucored_replace_checked(source "\tsint32 effectiveCopyWidth = srcTexture->width;\n\tsint32 effectiveCopyHeight = srcTexture->height;\n\tif (LatteTexture_doesEffectiveRescaleRatioMatch"
    "\tbool rescaled = false;\n\tsint32 effectiveCopyWidth = srcTexture->width;\n\tsint32 effectiveCopyHeight = srcTexture->height;\n\tif (LatteTexture_doesEffectiveRescaleRatioMatch")
emucored_replace_checked(source "\t\tg_renderer->texture_copyImageSubData(srcTexture, mipIndex, 0, 0, 0, dstTexture, mipIndex, 0, 0, 0, sliceCopyWidth, sliceCopyHeight, sliceCount);\n"
    "\t\tif (rescaled)\n\t\t\tEmuCoreD_CopyRescaled(srcTexture, mipIndex, 0, 0, 0, dstTexture, mipIndex, 0, 0, 0, srcTexture->GetMipWidth(mipIndex), srcTexture->GetMipHeight(mipIndex), sliceCount);\n\t\telse\n\t\t\tg_renderer->texture_copyImageSubData(srcTexture, mipIndex, 0, 0, 0, dstTexture, mipIndex, 0, 0, 0, sliceCopyWidth, sliceCopyHeight, sliceCount);\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteTexture.cpp "#include \"${BRIDGE_DIR}/ResolutionScale.h\"\n${source}")
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteTextureLoader.cpp)
emucored_replace_checked(source "\tif (hostTexture->overwriteInfo.hasResolutionOverwrite || hostTexture->overwriteInfo.hasFormatOverwrite)\n\t{\n"
    "\tconst void* fitted = nullptr;\n\tif (hostTexture->overwriteInfo.hasResolutionOverwrite && !hostTexture->overwriteInfo.hasFormatOverwrite)\n\t\tfitted = EmuCoreD_FitUpload(*hostTexture, width, height, pixelData, mipIndex, compressedImageSize);\n\tif (fitted)\n\t{\n\t\tg_renderer->texture_loadSlice(hostTexture, width, height, depth, const_cast<void*>(fitted), sliceIndex, mipIndex, compressedImageSize);\n\t}\n\telse if (hostTexture->overwriteInfo.hasResolutionOverwrite || hostTexture->overwriteInfo.hasFormatOverwrite)\n\t{\n")
emucored_replace_checked(source "\tif (tex->overwriteInfo.hasFormatOverwrite == false && tex->overwriteInfo.hasResolutionOverwrite == false)\n"
    "\tif (tex->overwriteInfo.hasFormatOverwrite == false)\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteTextureLoader.cpp "#include \"${BRIDGE_DIR}/ResolutionScale.h\"\n${source}")
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteSurfaceCopy.cpp)
emucored_replace_checked(source "\t\t\tdebug_printf(\"gx2CP_itHLECopySurface(): Copy texture with non-matching effective size\\n\");\n"
    "\t\t\tEmuCoreD_CopyRescaled(sourceTexture, sourceView->firstMip, 0, 0, realSrcSlice, destinationTexture, destinationView->firstMip, 0, 0, destinationView->firstSlice, rect.width, rect.height, 1);\n\t\t\tLatteTexture_MarkDynamicTextureAsChanged(destinationTexture->baseView, destinationView->firstSlice, destinationView->firstMip, LatteTexture_getNextUpdateEventCounter());\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteSurfaceCopy.cpp "#include \"${BRIDGE_DIR}/ResolutionScale.h\"\n${source}")
emucored_wiiu_read(source Cafe/HW/Latte/Core/LatteTextureReadback.cpp)
emucored_replace_checked(source "\tif (textureView->baseTexture->overwriteInfo.hasResolutionOverwrite)\n\t{\n"
    "\tif (textureView->baseTexture->overwriteInfo.hasResolutionOverwrite && g_renderer->GetType() != RendererAPI::Vulkan)\n\t{\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteTextureReadback.cpp "${source}")

# --- The picture nobody sees is not drawn, see HiddenScreen.h ----------------------------------------------
target_sources(CemuCafe PRIVATE "${BRIDGE_DIR}/HiddenScreen.cpp" "${BRIDGE_DIR}/PendingClears.cpp" "${BRIDGE_DIR}/ShaderFixes.cpp" "${BRIDGE_DIR}/SoundMixes.cpp")
emucored_wiiu_read(source Cafe/HW/Latte/Renderer/Vulkan/VulkanSurfaceCopy.cpp)
emucored_replace_checked(source "\t// scale copy size to effective size\n\tsint32 effectiveCopyWidth = width;\n"
    "\tEmuCoreD_NoteTextureUse(sourceTexture->physAddress);\n\t// scale copy size to effective size\n\tsint32 effectiveCopyWidth = width;\n")
emucored_replace_checked(source "void VulkanRenderer::surfaceCopy_notifyTextureRelease(LatteTextureVk* hostTexture)\n{\n"
    "void VulkanRenderer::surfaceCopy_notifyTextureRelease(LatteTextureVk* hostTexture)\n{\n\tEmuCoreD_ForgetClears(hostTexture);\n\tEmuCoreD_ForgetTwin(hostTexture);\n")
emucored_replace_checked(source "void VulkanRenderer::surfaceCopy_cleanup()\n{\n"
    "void VulkanRenderer::surfaceCopy_cleanup()\n{\n\tEmuCoreD_ReleaseClearPasses();\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Renderer/Vulkan/VulkanSurfaceCopy.cpp "#include \"${BRIDGE_DIR}/ResolutionScale.h\"\n#include \"${BRIDGE_DIR}/HiddenScreen.h\"\n#include \"${BRIDGE_DIR}/PendingClears.h\"\n${source}")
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
# The list of a frame's draws also names every target, the outputs of the shader and the stencil rules
emucored_replace_checked(source "\tif (key != s_key)\n\t{\n\t\tflushRun();\n\t\ts_key = std::move(key);\n"
    "\tkey += fmt::format(\" | cb1-3 {:08x} {:08x} {:08x} out {:08x} cc {:08x} stencil {:08x} {:08x}\", regs[mmCB_COLOR0_BASE + 1], regs[mmCB_COLOR0_BASE + 2],\n\t\tregs[mmCB_COLOR0_BASE + 3], regs[mmCB_SHADER_MASK], regs[Latte::REGADDR::CB_COLOR_CONTROL], regs[mmDB_STENCILREFMASK], regs[mmDB_STENCILREFMASK_BF]);\n\tif (key != s_key)\n\t{\n\t\tflushRun();\n\t\ts_key = std::move(key);\n")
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
# A game says when it has changed a shader in memory (Cemu fa7a265)
emucored_replace_checked(source "\t\tLatteTexture_Invalidate(addressPhys, size);\n\treturn cmd;\n"
    "\t\tLatteTexture_Invalidate(addressPhys, size);\n\tif (HAS_FLAG(invalidationFlags, Latte::E_COHER_CNTL::SH_ACTION_ENA))\n\t\tEmuCoreD_ForgetFetchShader(addressPhys);\n\treturn cmd;\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/LatteCommandProcessor.cpp "#include \"Common/precompiled.h\"\nvoid EmuCoreD_ForgetFetchShader(MPTR address);\nextern uint32 g_emucoredFirstDrawVertices;\n${source}")

# --- Compatibility fixes of newer Cemu versions -----------------------------------------------------------
# Fetch shaders (they describe the vertices) can be replaced in place. The core took the old one in that case. fa7a265
emucored_wiiu_read(source Cafe/HW/Latte/Core/FetchShader.cpp)
emucored_replace_checked(source "\t\tuint32 framesSinceLastAccess = LatteGPUState.frameCounter - lookupInfo->lastFrameAccessed;\n\t\tif (lookupInfo->programSize == fsSize && framesSinceLastAccess == 0)\n\t\t{\n\t\t\tlookupInfo->lastFrameAccessed = LatteGPUState.frameCounter;\n\t\t\treturn lookupInfo->fetchShader;\n\t\t}\n" "")
emucored_wiiu_use(CemuCafe Cafe/HW/Latte/Core/FetchShader.cpp "${source}
void EmuCoreD_ForgetFetchShader(MPTR address)
{
	FetchShaderLookupInfo* info = g_fetchShaderLookupCache.lookup(address >> 8);
	if (!info)
		return;
	while (info->fetchShader && !info->fetchShader->m_shaderStateCacheKeys.empty())
	{
		const uint64 key = info->fetchShader->m_shaderStateCacheKeys.back();
		LatteSHRC_RemoveShaderStateCacheEntryByKey(key);
		std::erase(info->fetchShader->m_shaderStateCacheKeys, key); // also when the entry is gone already
	}
	FetchShaderLookupInfo* none = nullptr;
	g_fetchShaderLookupCache.store(address >> 8, none);
	delete info;
}
")
# Textures that the game opens for the processor (overlay/Cafe/OS/libs/gx2/GX2_TilingAperture.cpp). 9cac875
emucored_wiiu_read(source Cafe/OS/libs/gx2/GX2.cpp)
emucored_replace_checked(source "\t\t\tGX2ResetTilingAperture();\n" "")
emucored_replace_checked(source "\t\t\tosLib_addFunction(\"gx2\", \"GX2AllocateTilingApertureEx\", gx2Export_GX2AllocateTilingApertureEx);\n\t\t\tosLib_addFunction(\"gx2\", \"GX2FreeTilingAperture\", gx2Export_GX2FreeTilingAperture);\n" "")
emucored_replace_checked(source "\t\t\ts_gx2StaticData.Deallocate();\n" "\t\t\tGX2ApertureShutdown();\n\t\t\ts_gx2StaticData.Deallocate();\n")
emucored_replace_checked(source "\t\t\tGX2::GX2TextureInit();\n" "\t\t\tGX2::GX2TextureInit();\n\t\t\tGX2::GX2ApertureInit();\n")
emucored_replace_checked(source "#include \"GX2_Texture.h\"\n" "#include \"GX2_Texture.h\"\nnamespace GX2\n{\n\tvoid GX2ApertureInit();\n\tvoid GX2ApertureShutdown();\n}\n")
emucored_wiiu_use(CemuCafe Cafe/OS/libs/gx2/GX2.cpp "${source}")
# Volume functions (SoundMixes.cpp)
emucored_wiiu_read(source Cafe/OS/libs/snd_core/ax_exports.cpp)
emucored_replace_checked(source "\tvoid RegisterVoiceFunctions()\n\t{\n" "\tvoid RegisterVoiceFunctions()\n\t{\n\t\tEmuCoreD_RegisterSoundMixes();\n")
emucored_wiiu_use(CemuCafe Cafe/OS/libs/snd_core/ax_exports.cpp "void EmuCoreD_RegisterSoundMixes();\n${source}")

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

# Translated functions call each other directly, see DirectLinks.h
emucored_wiiu_read(source Cafe/HW/Espresso/Recompiler/PPCRecompiler.cpp)
emucored_replace_checked(source "bool PPCRecompiler_makeRecompiledFunctionActive("
    "static const void* EmuCoreD_TranslatedCodeOf(uint32 address);\n\nbool PPCRecompiler_makeRecompiledFunctionActive(")
emucored_replace_checked(source "\t\tppcRecFunc->jumpTableEntries.emplace_back(itr.first, ((uint8*)ppcRecFunc->x86Code + itr.second));\n\t}\n"
    "\t\tppcRecFunc->jumpTableEntries.emplace_back(itr.first, ((uint8*)ppcRecFunc->x86Code + itr.second));\n\t\tEmuCoreDLinks::EntrySet(itr.first, (uint8*)ppcRecFunc->x86Code + itr.second);\n\t}\n\tEmuCoreDLinks::Activate(ppcRecFunc->x86Code, EmuCoreD_TranslatedCodeOf);\n")
emucored_replace_checked(source "\t\t\tppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[entrypoint.ppcAddr / 4] = PPCRecompiler_leaveRecompilerCode_unvisited;\n\t}\n"
    "\t\t{\n\t\t\tppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[entrypoint.ppcAddr / 4] = PPCRecompiler_leaveRecompilerCode_unvisited;\n\t\t\tEmuCoreDLinks::EntryRemoved(entrypoint.ppcAddr);\n\t\t}\n\t}\n\tEmuCoreDLinks::Removed(func->x86Code);\n")
emucored_replace_checked(source "void PPCRecompiler_reserveLookupTableBlock(uint32 offset)\n"
    "static const void* EmuCoreD_TranslatedCodeOf(uint32 address)\n{\n\tconst uint32 block = address / PPC_REC_ALLOC_BLOCK_SIZE;\n\tif ((address & 3) != 0 || block >= ppcRecompiler_reservedBlockMask.size() || !ppcRecompiler_reservedBlockMask[block])\n\t\treturn nullptr;\n\tconst PPCREC_JUMP_ENTRY entry = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4];\n\treturn entry == PPCRecompiler_leaveRecompilerCode_unvisited || entry == PPCRecompiler_leaveRecompilerCode_visited ? nullptr : (const void*)entry;\n}\n\nvoid PPCRecompiler_reserveLookupTableBlock(uint32 offset)\n")
emucored_replace_checked(source "    s_ppcRecompilerState.functionStorage.clear();\n" "    s_ppcRecompilerState.functionStorage.clear();\n    EmuCoreDLinks::Clear();\n")
emucored_wiiu_use(CemuCafe Cafe/HW/Espresso/Recompiler/PPCRecompiler.cpp "#include \"${BRIDGE_DIR}/DirectLinks.h\"\n${source}")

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
