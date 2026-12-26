// SPDX-License-Identifier: GPL-3.0-or-later
// `writes`: random packets that write guest memory, mixed with streamout whose output the GPU delivers late. Whatever the
// moment, the CPU must see the memory of a console whose GPU is a little behind: all writes up to some packet, none after
// it, and that packet never goes backwards.
#include "Common/precompiled.h"
#include "Cafe/HW/Latte/Core/LatteGuestWrites.h"
#include "Oracle.h"

#include <array>
#include <cstring>
#include <map>
#include <random>

namespace
{
	constexpr uint32_t kWords = 24;
	using Memory = std::array<uint32_t, kWords>;
	using Kind = LatteGuestWrites::Kind;

	struct Game
	{
		std::mt19937 random;
		LatteGuestWrites line;
		std::vector<LatteGuestWrites::Write> packets; // all of them, in order
		std::map<uint64_t, uint32_t> outputs;		  // value -> what the GPU writes
		Memory seen{};
		uint64_t recorded = 0, finished = 0; // command buffers
		uint32_t retired = 0;

		uint32_t Pick(uint32_t n) { return std::uniform_int_distribution<uint32_t>(0, n - 1)(random); }

		static void Apply(Memory& memory, const LatteGuestWrites::Write& write, const std::map<uint64_t, uint32_t>& outputs)
		{
			for (uint32_t i = 0; i < write.size / 4; i++)
				memory[write.address / 4 + i] = write.kind == Kind::Output ? outputs.at(write.value) + i : (uint32_t)(write.value >> (i * 32));
		}
		void Perform(const LatteGuestWrites::Write& write)
		{
			if (write.kind == Kind::RetireMarker)
				retired++;
			Apply(seen, write, outputs);
		}
		void Send(LatteGuestWrites::Write write)
		{
			packets.push_back(write);
			if (write.kind != Kind::Output && line.IsEmpty())
				Perform(write);
			else
				line.Add(write);
		}
		void Release()
		{
			line.Release([&](uint64_t buffer) { return buffer < finished; }, [&](const auto& write) { Perform(write); });
		}
	};
} // namespace

int oracle::RunWrites(const Settings& settings)
{
	const uint32_t games = settings.count ? settings.count : 2000;
	uint32_t wrong = 0, delayed = 0, checks = 0;
	for (uint32_t g = 0; g < games && wrong < 5; g++)
	{
		Game game;
		game.random.seed((uint32_t)settings.seed + g);
		Memory model{};		   // after `position` packets
		size_t position = 0;
		uint32_t retiredInModel = 0;
		uint64_t outputId = 1;
		for (uint32_t step = 0; step < 300 && wrong < 5; step++)
		{
			const uint32_t action = game.Pick(10);
			const uint32_t words = 1 + game.Pick(2);
			const uint32_t address = game.Pick(kWords - 4) * 4;
			if (action < 2)
			{
				game.outputs[outputId] = game.random();
				game.Send({Kind::Output, address, (1 + game.Pick(4)) * 4, outputId, game.recorded});
				outputId++;
			}
			else if (action < 6)
				game.Send({game.Pick(3) == 0 ? Kind::RetireMarker : Kind::Bytes, address, words * 4, ((uint64_t)game.random() << 32) | game.random()});
			else if (action < 7)
				game.recorded++;
			else if (action < 8)
				game.finished = std::min(game.recorded, game.finished + game.Pick(3));
			else if (action < 9)
				game.Release();
			else if (!game.line.Touches(address, 4))
			{
				// the command processor reads memory itself: it must see everything it has sent
				Memory all = {};
				for (const auto& write : game.packets)
					Game::Apply(all, write, game.outputs);
				checks++;
				if (all[address / 4] != game.seen[address / 4])
				{
					wrong++;
					printf("game %u step %u: word %u is read before it is written\n", g, step, address / 4);
				}
			}
			// the CPU looks
			checks++;
			while ((std::memcmp(model.data(), game.seen.data(), sizeof(Memory)) != 0 || retiredInModel != game.retired) && position < game.packets.size())
			{
				const auto& write = game.packets[position++];
				Game::Apply(model, write, game.outputs);
				retiredInModel += write.kind == Kind::RetireMarker;
			}
			if (std::memcmp(model.data(), game.seen.data(), sizeof(Memory)) != 0 || retiredInModel != game.retired)
			{
				wrong++;
				printf("game %u step %u: the CPU sees memory that no console has\n", g, step);
				break;
			}
			delayed += !game.line.IsEmpty();
		}
		// in the end nothing is left behind
		game.finished = game.recorded + 1;
		game.Release();
		Memory all = {};
		for (const auto& write : game.packets)
			Game::Apply(all, write, game.outputs);
		if (!game.line.IsEmpty() || std::memcmp(all.data(), game.seen.data(), sizeof(Memory)) != 0)
		{
			wrong++;
			printf("game %u: writes are lost\n", g);
		}
	}
	printf("writes: %u games, %u looks, %u with writes on their way, %u wrong\n", games, checks, delayed, wrong);
	return wrong ? 1 : 0;
}
