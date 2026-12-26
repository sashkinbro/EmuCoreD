// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <deque>

// What the command processor writes to guest memory while a result of the GPU (streamout that the CPU reads) is still on
// its way. The console writes "job 3 is done" after the output of job 3; here the output arrives later than the packets
// are read, so what follows it waits in this line in the order of the packets, and the command processor goes on. To the
// CPU it looks like a GPU that is a little behind.
class LatteGuestWrites
{
public:
	enum class Kind : uint8_t
	{
		Bytes,		  // value, size bytes of it as they are in memory
		RetireMarker, // the same, and the driver of the console hears about it
		Time,		  // the clock at the moment of the write
		Output,		  // size bytes of streamout, value: where the renderer keeps them, buffer: the command buffer that makes them
	};
	struct Write
	{
		Kind kind;
		uint32_t address;
		uint32_t size;
		uint64_t value;
		uint64_t buffer = 0;
	};

	bool IsEmpty() const { return m_line.empty(); }
	void Add(const Write& write) { m_line.push_back(write); }

	// Is something for this memory still in the line? Then the command processor must not read it yet.
	bool Touches(uint32_t address, uint32_t size) const
	{
		for (const Write& write : m_line)
			if (address < write.address + write.size && write.address < address + size)
				return true;
		return false;
	}

	// Writes from the front of the line up to the first output that is not there yet
	template<typename IsDone, typename Perform>
	void Release(IsDone&& isDone, Perform&& perform)
	{
		while (!m_line.empty())
		{
			const Write write = m_line.front();
			if (write.kind == Kind::Output && !isDone(write.buffer))
				return;
			m_line.pop_front();
			perform(write);
		}
	}

private:
	std::deque<Write> m_line;
};
