// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from EmuCoreX runtime/android_adpf.cpp (same author). Resolved with
// dlsym so the cores keep minSdk 26 and degrade to no-ops on older systems
// (the NDK API exists from API 33; setThreads from 34, power efficiency from 35).
#include "android_adpf.h"

#include <atomic>
#include <chrono>
#include <mutex>

#if defined(__ANDROID__)
#include <android/log.h>
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace emucored::adpf {
namespace {
#if defined(__ANDROID__)
constexpr const char* kTag = "EmuCoreDAdpf";
struct APerformanceHintManager;
struct APerformanceHintSession;
using FnGetManager = APerformanceHintManager* (*)();
using FnCreateSession = APerformanceHintSession* (*)(APerformanceHintManager*, const int32_t*, size_t, int64_t);
using FnUpdateTarget = int (*)(APerformanceHintSession*, int64_t);
using FnReportActual = int (*)(APerformanceHintSession*, int64_t);
using FnCloseSession = void (*)(APerformanceHintSession*);
using FnSetThreads = int (*)(APerformanceHintSession*, const int32_t*, size_t);
using FnSetPreferPowerEfficiency = int (*)(APerformanceHintSession*, bool);

struct Api {
  bool attempted = false;
  bool available = false;
  FnGetManager get_manager = nullptr;
  FnCreateSession create_session = nullptr;
  FnUpdateTarget update_target = nullptr;
  FnReportActual report_actual = nullptr;
  FnCloseSession close_session = nullptr;
  FnSetThreads set_threads = nullptr;                          // API 34
  FnSetPreferPowerEfficiency set_prefer_power_efficiency = nullptr;  // API 35
  APerformanceHintManager* manager = nullptr;
};

std::mutex s_mutex;
Api s_api;
APerformanceHintSession* s_session = nullptr;
std::vector<int32_t> s_tids;
int64_t s_target_ns = 0;

bool EnsureLoadedLocked() {
  if (s_api.attempted) return s_api.available;
  s_api.attempted = true;
  void* library = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
  if (!library) return false;
  s_api.get_manager = reinterpret_cast<FnGetManager>(dlsym(library, "APerformanceHint_getManager"));
  s_api.create_session = reinterpret_cast<FnCreateSession>(dlsym(library, "APerformanceHint_createSession"));
  s_api.update_target = reinterpret_cast<FnUpdateTarget>(dlsym(library, "APerformanceHint_updateTargetWorkDuration"));
  s_api.report_actual = reinterpret_cast<FnReportActual>(dlsym(library, "APerformanceHint_reportActualWorkDuration"));
  s_api.close_session = reinterpret_cast<FnCloseSession>(dlsym(library, "APerformanceHint_closeSession"));
  s_api.set_threads = reinterpret_cast<FnSetThreads>(dlsym(library, "APerformanceHint_setThreads"));
  s_api.set_prefer_power_efficiency = reinterpret_cast<FnSetPreferPowerEfficiency>(
      dlsym(library, "APerformanceHint_setPreferPowerEfficiency"));
  if (!s_api.get_manager || !s_api.create_session || !s_api.update_target || !s_api.report_actual ||
      !s_api.close_session) {
    __android_log_print(ANDROID_LOG_INFO, kTag, "APerformanceHint unavailable on this system");
    return false;
  }
  s_api.manager = s_api.get_manager();
  s_api.available = s_api.manager != nullptr;
  if (!s_api.available) __android_log_print(ANDROID_LOG_INFO, kTag, "APerformanceHint manager unavailable");
  return s_api.available;
}

void CloseLocked() {
  if (s_session && s_api.close_session) {
    s_api.close_session(s_session);
    __android_log_print(ANDROID_LOG_INFO, kTag, "hint session closed");
  }
  s_session = nullptr;
  s_tids.clear();
  s_target_ns = 0;
}

void UpdateTargetLocked(int64_t target_ns) {
  if (s_target_ns != target_ns && s_api.update_target(s_session, target_ns) == 0) s_target_ns = target_ns;
}
#endif
}  // namespace

void UpdateSessionThreads(const int32_t* tids, size_t count, int64_t target_ns) {
#if defined(__ANDROID__)
  auto threads = NormalizeThreads(tids, count);
  const int64_t target = std::clamp<int64_t>(target_ns > 0 ? target_ns : 16'666'667, kMinTargetNs, kMaxTargetNs);
  std::lock_guard lock(s_mutex);
  if (!EnsureLoadedLocked()) return;
  if (threads.empty()) { CloseLocked(); return; }
  if (s_session && s_tids == threads) { UpdateTargetLocked(target); return; }
  if (s_session && s_api.set_threads && s_api.set_threads(s_session, threads.data(), threads.size()) == 0) {
    s_tids = std::move(threads);
    UpdateTargetLocked(target);
    __android_log_print(ANDROID_LOG_INFO, kTag, "hint session threads updated (%zu)", s_tids.size());
    return;
  }
  CloseLocked();
  s_session = s_api.create_session(s_api.manager, threads.data(), threads.size(), target);
  if (!s_session) {
    __android_log_print(ANDROID_LOG_WARN, kTag, "hint session creation failed (%zu threads)", threads.size());
    return;
  }
  if (s_api.set_prefer_power_efficiency) s_api.set_prefer_power_efficiency(s_session, false);
  s_tids = std::move(threads);
  s_target_ns = target;
  __android_log_print(ANDROID_LOG_INFO, kTag, "hint session created: %zu threads, target %.2f ms",
                      s_tids.size(), static_cast<double>(target) / 1e6);
#else
  (void)tids; (void)count; (void)target_ns;
#endif
}

void ReportActualDuration(int64_t actual_ns) {
#if defined(__ANDROID__)
  if (actual_ns <= 0) return;
  std::unique_lock lock(s_mutex, std::try_to_lock);
  if (!lock.owns_lock() || !s_session || !s_api.available) return;
  s_api.report_actual(s_session, std::clamp(actual_ns, kMinActualNs, kMaxActualNs));
#else
  (void)actual_ns;
#endif
}

void Shutdown() {
#if defined(__ANDROID__)
  std::lock_guard lock(s_mutex);
  CloseLocked();
#endif
}

int64_t MonotonicNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

namespace {
std::mutex s_helpers_mutex;
std::vector<int32_t> s_helpers;
std::atomic<uint32_t> s_helpers_changes{0};

int32_t CurrentThread() {
#if defined(__ANDROID__)
  return static_cast<int32_t>(gettid());
#else
  return 1;
#endif
}
}  // namespace

HelperThread::HelperThread() : tid_(CurrentThread()) {
  std::lock_guard lock(s_helpers_mutex);
  s_helpers.push_back(tid_);
  s_helpers_changes.fetch_add(1, std::memory_order_release);
}

HelperThread::~HelperThread() {
  std::lock_guard lock(s_helpers_mutex);
  s_helpers.erase(std::find(s_helpers.begin(), s_helpers.end(), tid_));
  s_helpers_changes.fetch_add(1, std::memory_order_release);
}

void LoopThreadHint::Frame(int64_t now_ns, int64_t target_ns, int64_t work_ns) {
  const int64_t interval = tracker_.Sample(now_ns);
  if (target_ns <= 0) {
    // Unthrottled (fast-forward without a limit): no meaningful frame budget.
    if (requested_) Shutdown();
    requested_ = false;
    return;
  }
  const int32_t tid = CurrentThread();
  const uint32_t helpers = s_helpers_changes.load(std::memory_order_acquire);
  if (!requested_ || tid != tid_ || target_ns != target_ns_ || helpers != helpers_seen_) {
    // Requested once per set of threads and target, also when refused, so an
    // unsupported device does not repeat the binder call on every frame.
    std::vector<int32_t> threads{tid};
    {
      std::lock_guard lock(s_helpers_mutex);
      threads.insert(threads.end(), s_helpers.begin(), s_helpers.end());
    }
    UpdateSessionThreads(threads.data(), threads.size(), target_ns);
    helpers_seen_ = helpers;
    requested_ = true;
    tid_ = tid;
    target_ns_ = target_ns;
  }
  ReportActualDuration(interval > 0 && work_ns > 0 ? work_ns : interval);
}

void LoopThreadHint::Pause() {
  tracker_.Reset();
  if (!requested_) return;
  requested_ = false;
  tid_ = 0;
  target_ns_ = 0;
  Shutdown();
}

bool HasSession() {
#if defined(__ANDROID__)
  std::lock_guard lock(s_mutex);
  return s_session != nullptr;
#else
  return false;
#endif
}

}  // namespace emucored::adpf
