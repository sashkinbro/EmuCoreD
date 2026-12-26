#include "helpers.h"

#include <algorithm> 
#include <functional> 
#include <cctype>
#include <random>

#include "config/ActiveSettings.h"

#include <boost/random/uniform_int.hpp>

#include <zlib.h>


#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#include <fstream>

std::string& ltrim(std::string& str, const std::string& chars)
{
	str.erase(0, str.find_first_not_of(chars));
	return str;
}

std::string& rtrim(std::string& str, const std::string& chars)
{
	str.erase(str.find_last_not_of(chars) + 1);
	return str;
}

std::string& trim(std::string& str, const std::string& chars)
{
	return ltrim(rtrim(str, chars), chars);
}


std::string_view& ltrim(std::string_view& str, const std::string& chars)
{
	str.remove_prefix(std::min(str.find_first_not_of(chars), str.size()));
	return str;
}
std::string_view& rtrim(std::string_view& str, const std::string& chars)
{
	str.remove_suffix(std::max(str.size() - str.find_last_not_of(chars) - 1, (size_t)0));
	return str;
}
std::string_view& trim(std::string_view& str, const std::string& chars)
{
	return ltrim(rtrim(str, chars), chars);
}


std::string GetSystemErrorMessage()
{
	return "";
}


std::string GetSystemErrorMessage(const std::exception& ex)
{
	const std::string msg = GetSystemErrorMessage();
	if(msg.empty())
		return ex.what();

	return fmt::format("{}\n{}",msg, ex.what());
}

std::string GetSystemErrorMessage(const std::error_code& ec)
{
	const std::string msg = GetSystemErrorMessage();
	if(msg.empty())
		return ec.message();

	return fmt::format("{}\n{}",msg, ec.message());
}


void SetThreadName(const char* name)
{
	if(std::strlen(name) > 15)
		ecdLog_log(LogType::Force, "Truncating thread name {} because it was longer than 15 characters", name);
	pthread_setname_np(pthread_self(), std::string{name}.substr(0,15).c_str());
}


fs::path GetParentProcess()
{
	fs::path result;
	
	assert_dbg();

	return result;
}

std::string ltrim_copy(const std::string& s)
{
	std::string result = s;
	ltrim(result);
	return result;
}

std::string rtrim_copy(const std::string& s)
{
	std::string result = s;
	rtrim(result);
	return result;
}

uint32_t GetPhysicalCoreCount()
{
	static uint32_t s_core_count = 0;
	if (s_core_count != 0)
		return s_core_count;
	
	return std::thread::hardware_concurrency();
}

bool TestWriteAccess(const fs::path& p)
{
	std::error_code ec;
	// must be path and must exist
	if (!fs::exists(p, ec) || !fs::is_directory(p, ec))
		return false;

	// retry 3 times
	for (int i = 0; i < 3; ++i)
	{
		const auto filename = p / fmt::format("_{}.tmp", GenerateRandomString(8));
		if (fs::exists(filename, ec))
			continue;

		std::ofstream file(filename);
		if (!file.is_open()) // file couldn't be created
			break;
		
		file.close();

		fs::remove(filename, ec);
		return true;
	}
	
	return false;
}

// make path relative to ECD directory
fs::path MakeRelativePath(const fs::path& base, const fs::path& path)
{
	try
	{
		return fs::relative(path, base);
	}
	catch (const std::exception&)
	{
		return path;
	}
}


std::vector<std::string_view> TokenizeView(std::string_view str, char delimiter)
{
	std::vector<std::string_view> result;

	size_t last_token_index = 0;
	for (auto index = str.find(delimiter); index != std::string_view::npos; index = str.find(delimiter, index + 1))
	{
		const auto token = str.substr(last_token_index, index - last_token_index);
		result.emplace_back(token);

		last_token_index = index + 1;
	}

	try
	{
		const auto token = str.substr(last_token_index);
		result.emplace_back(token);
	}
	catch (const std::invalid_argument&) {}

	return result;
}

std::vector<std::string> Tokenize(std::string_view str, char delimiter)
{
	std::vector<std::string> result;

	size_t last_token_index = 0;
	for (auto index = str.find(delimiter); index != std::string_view::npos; index = str.find(delimiter, index + 1))
	{
		const auto token = str.substr(last_token_index, index - last_token_index);
		result.emplace_back(token);

		last_token_index = index + 1;
	}

	try
	{
		const auto token = str.substr(last_token_index);
		result.emplace_back(token);
	}
	catch (const std::invalid_argument&) {}

	return result;
}

std::string GenerateRandomString(size_t length)
{
	const std::string kCharacters{
	"abcdefghijklmnopqrstuvwxyz"
	"ABCDEFGHIJKLMNOPQRSTUVWXYZ"
	"1234567890" };
	return GenerateRandomString(length, kCharacters);
}

std::string GenerateRandomString(const size_t length, const std::string_view characters)
{
	assert(!characters.empty());
	std::string result;
	result.resize(length);

	std::random_device rd;
	std::mt19937 gen(rd());
     
        // workaround for static asserts using boost
        boost::random::uniform_int_distribution<decltype(characters.size())> index_dist(0, characters.size() - 1);
	std::generate_n(
		result.begin(),
		length,
		[&] { return characters[index_dist(gen)]; }
	);

	return result;
}

std::optional<std::vector<uint8>> zlibDecompress(const std::vector<uint8>& compressed, size_t sizeHint)
{
	int err;
	std::vector<uint8> decompressed;
	size_t outWritten = 0;
	size_t bytesPerIteration = sizeHint;
	z_stream stream;
	stream.zalloc = Z_NULL;
	stream.zfree = Z_NULL;
	stream.opaque = Z_NULL;
	stream.avail_in = compressed.size();
	stream.next_in = (Bytef*)compressed.data();
	err = inflateInit2(&stream, 32); // 32 is a zlib magic value to enable header detection
	if (err != Z_OK)
		return {};

	do
	{
		decompressed.resize(decompressed.size() + bytesPerIteration);
		const auto availBefore = decompressed.size() - outWritten;
		stream.avail_out = availBefore;
		stream.next_out = decompressed.data() + outWritten;
		err = inflate(&stream, Z_NO_FLUSH);
		if (!(err == Z_OK || err == Z_STREAM_END))
		{
			inflateEnd(&stream);
			return {};
		}
		outWritten += availBefore - stream.avail_out;
		bytesPerIteration *= 2;
	}
	while (err != Z_STREAM_END);

	inflateEnd(&stream);
	decompressed.resize(stream.total_out);

	return decompressed;
}

// the capacity of every CPU (or its highest clock where the kernel doesn't tell the capacity), empty if some are unknown
static const std::vector<uint64>& GetCpuCapacities()
{
	static const std::vector<uint64> s_capacities = []() -> std::vector<uint64> {
		std::vector<uint64> capacity;
		bool fromFreq = false;
		for (int cpu = 0; cpu < 64; cpu++)
		{
			uint64 value = 0;
			std::ifstream c(fmt::format("/sys/devices/system/cpu/cpu{}/cpu_capacity", cpu));
			if (!fromFreq && c && (c >> value))
			{
				capacity.emplace_back(value);
				continue;
			}
			std::ifstream f(fmt::format("/sys/devices/system/cpu/cpu{}/cpufreq/cpuinfo_max_freq", cpu));
			if (!f || !(f >> value))
				break;
			if (!fromFreq && !capacity.empty())
				return {}; // capacity for some CPUs only: don't guess
			fromFreq = true;
			capacity.emplace_back(value);
		}
		return capacity;
	}();
	return s_capacities;
}

uint64 GetBigCoreMask()
{
	static const uint64 s_mask = []() -> uint64 {
		const std::vector<uint64>& capacity = GetCpuCapacities();
		if (capacity.size() < 2)
			return 0;
		const uint64 largest = *std::max_element(capacity.begin(), capacity.end());
		uint64 mask = 0;
		for (size_t cpu = 0; cpu < capacity.size(); cpu++)
			if (capacity[cpu] * 4 >= largest * 3)
				mask |= 1ull << cpu;
		// the three PPC cores and the GPU thread need a CPU each. The next CPUs down are taken in as well, unless they are
		// little ones: Snapdragon 8 Elite Gen 5 has two CPUs of 1024 and six of 762, just under three quarters
		if (std::popcount(mask) < 4)
			for (size_t cpu = 0; cpu < capacity.size(); cpu++)
				if (capacity[cpu] * 2 >= largest)
					mask |= 1ull << cpu;
		const uint64 all = capacity.size() >= 64 ? ~0ull : (1ull << capacity.size()) - 1;
		return mask == all ? 0 : mask;
	}();
	return s_mask;
}

uint64 GetSaveBatteryCoreMask()
{
	static const uint64 s_mask = []() -> uint64 {
		const std::vector<uint64>& capacity = GetCpuCapacities();
		if (capacity.size() < 5)
			return 0;
		const uint64 smallest = *std::min_element(capacity.begin(), capacity.end());
		const uint64 largest = *std::max_element(capacity.begin(), capacity.end());
		// Only apply to all-big SoCs (no little cluster: smallest >= 50% of largest) that have a faster prime cluster.
		if (smallest == largest || smallest * 2 < largest)
			return 0;
		uint64 mask = 0;
		int count = 0;
		for (size_t cpu = 0; cpu < capacity.size(); cpu++)
		{
			if (capacity[cpu] < largest)
			{
				mask |= 1ull << cpu;
				count++;
			}
		}
		return count >= 4 ? mask : 0;
	}();
	return s_mask;
}

uint64 GetSpareFastestCpuMask()
{
	const std::vector<uint64>& capacity = GetCpuCapacities();
	if (capacity.size() < 5)
		return 0;
	const uint64 largest = *std::max_element(capacity.begin(), capacity.end());
	int fastest = 0, others = 0;
	size_t last = 0;
	for (size_t cpu = 0; cpu < capacity.size(); cpu++)
	{
		if (capacity[cpu] == largest)
		{
			fastest++;
			last = cpu;
		}
		else if (capacity[cpu] * 2 >= largest)
			others++;
	}
	// the other two guest cores have to fit next to them
	return (fastest == 2 || fastest == 3) && others >= 2 ? 1ull << last : 0;
}

bool PinCurrentThreadToCpuMask(uint64 mask)
{
	if (mask == 0)
		return false;
	cpu_set_t set;
	CPU_ZERO(&set);
	for (int cpu = 0; cpu < 64 && cpu < CPU_SETSIZE; cpu++)
		if (mask & (1ull << cpu))
			CPU_SET(cpu, &set);
	return sched_setaffinity(0, sizeof(set), &set) == 0;
}

void LowerCurrentThreadPriority(int nice)
{
	if (nice > 0)
		setpriority(PRIO_PROCESS, (id_t)gettid(), nice);
}

void RaiseCurrentThreadPriority(int nice)
{
	if (nice < 0)
		setpriority(PRIO_PROCESS, (id_t)gettid(), nice);
}

int PinCurrentThreadToFastCores()
{
	static const std::vector<int> s_fastCpus = []() {
		std::vector<std::pair<int, uint64>> cpuFreq;
		for (int cpu = 0; cpu < CPU_SETSIZE; cpu++)
		{
			std::ifstream f(fmt::format("/sys/devices/system/cpu/cpu{}/cpufreq/cpuinfo_max_freq", cpu));
			uint64 freq = 0;
			if (!f || !(f >> freq))
				break;
			cpuFreq.emplace_back(cpu, freq);
		}
		std::vector<int> fast;
		if (cpuFreq.empty())
			return fast;
		uint64 slowest = cpuFreq.front().second;
		for (auto& [cpu, freq] : cpuFreq)
			slowest = std::min(slowest, freq);
		for (auto& [cpu, freq] : cpuFreq)
			if (freq > slowest)
				fast.emplace_back(cpu);
		return fast;
	}();
	if (s_fastCpus.empty())
		return 0;
	cpu_set_t set;
	CPU_ZERO(&set);
	for (int cpu : s_fastCpus)
		CPU_SET(cpu, &set);
	if (sched_setaffinity(0, sizeof(set), &set) != 0)
		return 0;
	return (int)s_fastCpus.size();
}
