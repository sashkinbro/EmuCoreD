// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What was drawn into a target must be made visible with a barrier before a later pass samples it, and a barrier can't stand
// in an open render pass: Adreno 7xx draws garbage into the compressed blocks of the pass then (Nintendo Land's gates: the
// first draw of the scene samples no shadow map, the second one does). So such a draw begins another pass, once: the
// target is remembered, and from then on the barrier stands before the first pass after the target was drawn
class LatteTargetSync
{
public:
	struct Target
	{
		uint64 read{};		  // m_index when it was last sampled
		uint64 write{};		  // m_index when it was last drawn into
		uint64 vertexWrite{}; // m_vertexIndex at that time
		bool sampledLate{};		  // a draw in the middle of a pass was the first to sample it
		bool vertexSampledLate{}; // the same for vertex and geometry shaders
	};

	void Sampled(Target& target) const { target.read = m_index; }
	bool NeedsBarrier(const Target& target, bool byVertexShader) const { return byVertexShader ? target.vertexWrite == m_vertexIndex : target.write == m_index; }
	void SampledLate(Target& target, bool byVertexShader) const { (byVertexShader ? target.vertexSampledLate : target.sampledLate) = true; }

	// A pass that draws into the target is about to begin. Returns whether it needs a barrier before it
	bool Begin(Target& target) const
	{
		const bool needed = target.write == m_index || target.read == m_index;
		Written(target);
		return needed;
	}
	void End(Target& target)
	{
		Written(target);
		if (target.sampledLate)
			m_early = m_index;
		if (target.vertexSampledLate)
			m_earlyVertex = m_vertexIndex;
	}
	// Whether the pass that is about to begin needs a barrier for what its later draws are known to sample
	bool NeedsEarlyBarrier(bool& forVertexShaders) const
	{
		forVertexShaders = m_earlyVertex == m_vertexIndex;
		return forVertexShaders || m_early == m_index;
	}
	void Barrier(bool forVertexShaders)
	{
		m_index++;
		if (forVertexShaders)
			m_vertexIndex++;
	}

private:
	void Written(Target& target) const
	{
		target.write = m_index;
		target.vertexWrite = m_vertexIndex;
	}

	uint64 m_index{1};		 // one more with each barrier
	uint64 m_vertexIndex{1}; // one more with each barrier that vertex and geometry shaders wait for too
	uint64 m_early{};
	uint64 m_earlyVertex{};
};
