#pragma once
#include <atomic>

// what became of the occlusion queries of a frame, logged with perf/tuning.txt query_log=1
struct LatteQueryStats
{
	std::atomic<uint32> begun{}, seen{}, hidden{};				// render thread: begun; finished with and without samples
	std::atomic<uint32> uncounted{}, leftOut{};					// samples that could not be counted
	std::atomic<uint32> gotSeen{}, gotHidden{}, gotNotReady{};	// what GX2QueryGetOcclusionResult told the game
};
extern LatteQueryStats g_queryStats;

class LatteQueryObject
{
public:
	virtual bool getResult(uint64& numSamplesPassed) = 0;
	virtual void begin() = 0;
	virtual void end() = 0;

	uint32 index{};
	bool queryEnded{}; // set to true once the query is ended, but the result may not be available for some time after this
	uint64 queryEventStart{};
	uint64 queryEventEnd{};
};