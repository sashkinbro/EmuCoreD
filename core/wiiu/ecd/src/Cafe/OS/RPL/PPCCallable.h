#pragma once

#include <string>
#include <string_view>

struct PPCInterpreter_t;

using PPCCallableExport = void (*)(PPCInterpreter_t* hCPU);

// Host functions that guest code can call through an address. They are entered into a list when the core is loaded,
// under the name the compiler knows them by: a quick save keeps the name, and finds the function again even if the
// game has not asked for it yet or another build of the core put it elsewhere.
bool RPLLoader_NamePPCCallable(PPCCallableExport function, std::string name);
uint32 RPLLoader_GetPPCCallableAddress(PPCCallableExport function);

// <named> is what the name is taken from: the compiler names every instance of a template wrapper alike
template<auto fn, auto named = fn>
struct PPCCallableName
{
	static std::string Get()
	{
		std::string_view name = __PRETTY_FUNCTION__; // "... [fn = ..., named = &coreinit::threadEntry]"
		const size_t from = name.rfind(", named = ");
		if (from != std::string_view::npos)
			name = name.substr(from + 10, name.size() - from - 11);
		std::string result(name);
		// a lambda is named after its place in the source; drop the folder of the computer it was built on
		if (const size_t at = result.find("(lambda at "); at != std::string::npos)
		{
			if (const size_t slash = result.find_last_of("/\\"); slash != std::string::npos && slash > at)
				result.erase(at + 11, slash + 1 - (at + 11));
		}
		return result;
	}

	static inline const bool s_named = RPLLoader_NamePPCCallable(fn, Get());
};

template<auto fn, auto named = fn>
uint32 RPLLoader_MakePPCCallable()
{
	(void)&PPCCallableName<fn, named>::s_named;
	return RPLLoader_GetPPCCallableAddress(fn);
}
