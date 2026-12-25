// SPDX-License-Identifier: GPL-3.0-or-later
// Only in an instrumented build, see profile.cmake. Android ends the app without running its exit handlers, so the
// counters go to files/pgo/ every 20 seconds.
#include <sys/stat.h>

#include <chrono>
#include <fstream>
#include <string>
#include <thread>

extern "C" int __llvm_profile_write_file(void);
extern "C" void __llvm_profile_set_filename(const char*);

namespace {

const bool s_started = [] {
    std::string package;
    std::getline(std::ifstream("/proc/self/cmdline"), package, '\0');
    const std::string folder = "/data/data/" + package.substr(0, package.find(':')) + "/files/pgo";
    mkdir(folder.c_str(), 0700);
    static const std::string s_file = folder + "/" ECD_PGO_NAME "-%p.profraw";
    __llvm_profile_set_filename(s_file.c_str());
    std::thread([] {
        while (true)
        {
            std::this_thread::sleep_for(std::chrono::seconds(20));
            __llvm_profile_write_file();
        }
    }).detach();
    return true;
}();

} // namespace
