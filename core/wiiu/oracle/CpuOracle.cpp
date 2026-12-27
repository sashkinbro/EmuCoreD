// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the same guest code through the interpreter and through the recompiler and compares everything they leave
// behind. A development tool for the device's shell, never part of the app.
#include "Oracle.h"

#include "Cafe/HW/Espresso/PPCState.h"
#include "Cafe/HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "Cafe/HW/Espresso/Recompiler/PPCRecompiler.h"
#include "Cafe/HW/Espresso/Recompiler/IML/IML.h"
#include "Cafe/HW/MMU/MMU.h"
#include "util/MemMapper/MemMapper.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>

bool PPCRecompiler_recompileAtAddress(uint32 address);
extern thread_local uint32 g_recompilerUnsupportedOpcode;

namespace oracle
{
	namespace
	{
		constexpr uint32 kCode = 0x02000000, kCodeSize = 0x400000;
		constexpr uint32 kExit = kCode + 0x3FFF00; // never translated: arriving here ends a program
		constexpr uint32 kData = 0x10000000, kDataSize = 0x4000, kDataBase = kData + 0x2000;
		constexpr uint32 kNop = 0x60000000, kBlr = 0x4E800020;

		// Registers with a fixed meaning in generated programs. Results never go there.
		constexpr uint32 rBase = 20, rIndex = 21, rUpdate = 22, rLoop = 23;

		// ---- Encoding ----
		uint32 D(uint32 op, uint32 d, uint32 a, sint32 imm) { return op << 26 | d << 21 | a << 16 | ((uint32)imm & 0xFFFF); }
		uint32 X(uint32 op, uint32 d, uint32 a, uint32 b, uint32 xo, uint32 rc = 0) { return op << 26 | d << 21 | a << 16 | b << 11 | xo << 1 | rc; }
		uint32 A(uint32 op, uint32 d, uint32 a, uint32 b, uint32 c, uint32 xo, uint32 rc = 0) { return op << 26 | d << 21 | a << 16 | b << 11 | c << 6 | xo << 1 | rc; }
		uint32 M(uint32 op, uint32 s, uint32 a, uint32 b, uint32 mb, uint32 me, uint32 rc) { return op << 26 | s << 21 | a << 16 | b << 11 | mb << 6 | me << 1 | rc; }
		uint32 Psq(uint32 op, uint32 d, uint32 a, uint32 w, uint32 i, sint32 imm) { return op << 26 | d << 21 | a << 16 | w << 15 | i << 12 | ((uint32)imm & 0xFFF); }
		uint32 PsqX(uint32 xo, uint32 d, uint32 a, uint32 b, uint32 w, uint32 i) { return 4u << 26 | d << 21 | a << 16 | b << 11 | w << 10 | i << 7 | xo << 1; }
		uint32 Bc(uint32 bo, uint32 bi, sint32 offset, uint32 lk = 0) { return 16u << 26 | bo << 21 | bi << 16 | ((uint32)offset & 0xFFFC) | lk; }
		uint32 Bl(sint32 offset) { return 18u << 26 | ((uint32)offset & 0x3FFFFFC) | 1; }

		// ---- Random operands ----
		struct Rng
		{
			uint64 s;
			uint32 next()
			{
				s ^= s << 13, s ^= s >> 7, s ^= s << 17;
				return (uint32)(s >> 16);
			}
			uint32 below(uint32 n) { return next() % n; }
			bool chance(uint32 percent) { return below(100) < percent; }
		};
		Rng rng{1};

		uint32 Gpr()
		{
			// a small set, so that results are used again
			static const uint8 pool[] = {0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 24, 25, 26, 27, 30, 31};
			return pool[rng.chance(70) ? rng.below(8) : rng.below(sizeof(pool))];
		}
		uint32 Fpr() { return rng.chance(70) ? rng.below(8) : rng.below(32); }
		sint32 Offset(uint32 align) { return (sint32)(rng.below(0x700 / align) * align) - 0x380 / (sint32)align * (sint32)align; }

		uint32 RandomWord()
		{
			static const uint32 special[] = {0, 1, 2, 0xFFFFFFFF, 0xFFFFFFFE, 0x80000000, 0x80000001, 0x7FFFFFFF, 0x7FFFFFFE, 0xFFFF, 0x8000, 0x7FFF, 0xFF, 0x80, 0x7F, 31, 32, 33, 63};
			switch (rng.below(4))
			{
			case 0: return special[rng.below(std::size(special))];
			case 1: return rng.below(0x200) - 0x100;
			default: return rng.next();
			}
		}
		enum class Floats { Any, Usual };
		bool s_anyDouble = false;
		bool s_estimates = false;
		uint64 RandomDouble(Floats kind)
		{
			static const double special[] = {0.0, -0.0, 1.0, -1.0, 0.5, -2.0, 3.0, 255.0, 256.0, -128.5, 32767.0, -32769.0, 2147483647.0, -2147483648.0, 4294967296.0, 1e-3, 1.5e10, 3.4028234663852886e38, -3.4028234663852886e38, 1.1754943508222875e-38};
			static const uint64 odd[] = {0x7FF0000000000000, 0xFFF0000000000000, 0x7FF8000000000000, 0xFFF8000000000000, 0x7FF8123400000000, 0x7FF0000020000000, 0x47EFFFFFE0000000, 0xC7EFFFFFE0000000, 0x3810000000000000};
			const uint32 pick = rng.below(10);
			if (kind == Floats::Any && pick < 3)
				return odd[rng.below(std::size(odd))];
			if (pick < 6)
			{
				const double value = special[rng.below(std::size(special))];
				return std::bit_cast<uint64>(s_anyDouble ? value : (double)(float)value);
			}
			// A single of a usual size. The recompiler leaves out what only shows with wider or tiny (denormal) numbers.
			if (!s_anyDouble || pick < 9 || kind == Floats::Usual)
				return std::bit_cast<uint64>((double)std::ldexp((float)(sint32)rng.next() / 2147483648.0f, (int)rng.below(40) - 20));
			return (uint64)rng.next() << 32 | rng.next();
		}

		// The recompiler copies the summary overflow flag into the condition register only where a function can set it.
		// Games never carry it from one function to another, so programs start without it. so=any tests that as well.
		bool s_startWithOverflow = false;

		// ---- The state of the processor ----
		struct State
		{
			uint32 gpr[32];
			uint64 fpr[32][2];
			uint8 cr[32];
			uint8 ca, so, ov;
			uint32 lr, ctr, gqr[8];
			uint8 data[kDataSize];
			uint32 xer; // without its flags
		};
		thread_local PPCInterpreter_t* s_cpu;

		void Apply(const State& state, uint32 start)
		{
			auto& c = *s_cpu;
			memcpy(c.gpr, state.gpr, sizeof(c.gpr));
			memcpy(c.fpr, state.fpr, sizeof(c.fpr));
			memcpy(c.cr, state.cr, sizeof(c.cr));
			c.xer_ca = state.ca, c.xer_so = state.so, c.xer_ov = state.ov;
			c.spr.XER = state.xer;
			c.spr.LR = state.lr, c.spr.CTR = state.ctr;
			memcpy(c.spr.UGQR, state.gqr, sizeof(state.gqr));
			c.reservedMemAddr = c.reservedMemValue = 0;
			c.instructionPointer = start;
			memcpy(memory_base + kData, state.data, kDataSize);
		}
		void Capture(State& state)
		{
			const auto& c = *s_cpu;
			memcpy(state.gpr, c.gpr, sizeof(c.gpr));
			memcpy(state.fpr, c.fpr, sizeof(c.fpr));
			memcpy(state.cr, c.cr, sizeof(c.cr));
			state.ca = c.xer_ca, state.so = c.xer_so, state.ov = c.xer_ov;
			state.xer = c.spr.XER & 0x1FFFFFFF; // the flags above live apart from it
			state.lr = c.spr.LR, state.ctr = c.spr.CTR;
			memcpy(state.gqr, c.spr.UGQR, sizeof(state.gqr));
			memcpy(state.data, memory_base + kData, kDataSize);
		}
		void Randomize(State& state, Floats kind)
		{
			for (auto& v : state.gpr)
				v = RandomWord();
			state.gpr[1] = kDataBase - 0x1000; // a stack for calls
			state.gpr[rBase] = state.gpr[rUpdate] = kDataBase;
			state.gpr[rIndex] = rng.below(0x80) * 8;
			state.gpr[rLoop] = 1 + rng.below(6);
			for (auto& v : state.fpr)
				v[0] = RandomDouble(kind), v[1] = RandomDouble(kind);
			for (int i = 0; i < 32; i += 4)
			{
				const uint32 order = rng.below(3);
				for (uint32 bit = 0; bit < 3; bit++)
					state.cr[i + bit] = bit == order;
				state.cr[i + 3] = s_startWithOverflow && rng.chance(20);
			}
			state.ca = rng.chance(50), state.so = s_startWithOverflow && rng.chance(20), state.ov = 0;
			state.xer = 0;
			state.lr = kExit, state.ctr = RandomWord();
			state.gqr[0] = 0;
			static const uint32 types[] = {0, 4, 5, 6, 7};
			for (int i = 1; i < 8; i++)
			{
				const uint32 store = types[rng.below(5)], load = types[rng.below(5)];
				state.gqr[i] = rng.below(64) << 24 | load << 16 | rng.below(64) << 8 | store;
			}
			// half of the memory holds floats, so that loads of them find something sensible
			for (uint32 i = 0; i < kDataSize; i += 4)
			{
				uint32 v = rng.chance(50) ? std::bit_cast<uint32>((float)std::bit_cast<double>(RandomDouble(kind))) : RandomWord();
				if (!s_anyDouble && !(v & 0x7F800000))
					v |= 0x3F800000;
				const uint32 big = _swapEndianU32(v);
				memcpy(state.data + i, &big, 4);
			}
		}

		// ---- Running ----
		void WriteCode(uint32 address, const std::vector<uint32>& code)
		{
			for (size_t i = 0; i < code.size(); i++)
				memory_writeU32(address + (uint32)i * 4, code[i]);
		}
		uint32 s_steps; // instructions of the last run
		bool RunInterpreter(uint32 maxSteps = 200000)
		{
			PPCRecompiler_Disable();
			uint32& steps = s_steps = 0;
			// a shortened program can jump anywhere
			while (s_cpu->instructionPointer != kExit && s_cpu->instructionPointer - kCode < kCodeSize && ++steps < maxSteps)
				PPCInterpreterSlim_executeInstruction(s_cpu);
			PPCRecompiler_Enable();
			return s_cpu->instructionPointer == kExit;
		}
		PPCREC_JUMP_ENTRY Translate(uint32 address)
		{
			auto& entry = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4];
			if (entry == PPCRecompiler_leaveRecompilerCode_unvisited)
			{
				entry = PPCRecompiler_leaveRecompilerCode_visited;
				PPCRecompiler_recompileAtAddress(address);
				// new code was just written here: the core throws away the first translation made after that
				if (entry == PPCRecompiler_leaveRecompilerCode_visited)
					PPCRecompiler_recompileAtAddress(address);
			}
			return entry == PPCRecompiler_leaveRecompilerCode_visited || entry == PPCRecompiler_leaveRecompilerCode_unvisited ? nullptr : entry;
		}
		uint32 s_refusedOpcode;
		uint64 s_countedCycles; // by the last run
		// Everything the recompiler refuses is done by the interpreter, as in a game.
		bool RunRecompiler(uint32& interpreted, sint32 quantum = 0x3FFFFFFF, uint32 maxRounds = 200000)
		{
			interpreted = 0;
			s_countedCycles = 0;
			for (uint32 round = 0; s_cpu->instructionPointer != kExit && round < maxRounds; round++)
			{
				s_cpu->remainingCycles = quantum;
				if (auto entry = Translate(s_cpu->instructionPointer))
				{
					PPCRecompiler_enterRecompilerCode((uint64)entry, (uint64)s_cpu);
					s_countedCycles += (uint64)((sint64)quantum - s_cpu->remainingCycles);
					continue;
				}
				if (!interpreted++)
					s_refusedOpcode = memory_readU32(s_cpu->instructionPointer);
				PPCRecompiler_Disable();
				PPCInterpreterSlim_executeInstruction(s_cpu);
				PPCRecompiler_Enable();
			}
			return s_cpu->instructionPointer == kExit;
		}

		// ---- Comparing ----
		bool IsNan(uint64 v) { return (v & 0x7FFFFFFFFFFFFFFF) > 0x7FF0000000000000; }
		bool s_exactNan = false;
		std::string Difference(const State& a, const State& b, const State& before)
		{
			std::string out;
			auto add = [&](const std::string& s) { if (out.size() < 1200) out += "    " + s + "\n"; };
			// registers without a value after a return are left out, see IMLAbi_IsOn. jit_abi=0 compares them all
			const auto unused = [](uint32 name) { return IMLAbi_IsDeadAtReturn(name); };
			for (int i = 0; i < 32; i++)
				if (a.gpr[i] != b.gpr[i])
					add(fmt::format("r{}: interpreter {:08x} recompiler {:08x} (was {:08x})", i, a.gpr[i], b.gpr[i], before.gpr[i]));
			for (int i = 0; i < 32; i++)
				for (int k = 0; k < 2; k++)
				{
					const uint64 x = a.fpr[i][k], y = b.fpr[i][k];
					if (x == y || (!s_exactNan && IsNan(x) && IsNan(y)))
						continue;
					if (x >> 33 == 0xFFF80000 >> 1 && y >> 32 == 0 && (uint32)x == (uint32)y)
						continue; // result of fctiw, see above
					if (!s_anyDouble && !(y << 1) && std::fabs(std::bit_cast<double>(x)) < 1.1754943508222875e-38)
						continue; // tiny results become zero
					add(fmt::format("f{}.ps{}: interpreter {:016x} ({}) recompiler {:016x} ({}) (was {:016x})", i, k, x, std::bit_cast<double>(x), y, std::bit_cast<double>(y), before.fpr[i][k]));
				}
			for (int i = 0; i < 32; i++)
				if (a.cr[i] != b.cr[i] && !unused(PPCREC_NAME_CR + i) && (i != 3 || s_startWithOverflow))
					add(fmt::format("cr{}.{}: interpreter {} recompiler {}", i / 4, &"lt\0gt\0eq\0so"[(i % 4) * 3], a.cr[i], b.cr[i]));
			if (a.ca != b.ca && !unused(PPCREC_NAME_XER_CA))
				add(fmt::format("xer.ca: interpreter {} recompiler {}", a.ca, b.ca));
			if (a.so != b.so || a.ov != b.ov)
				add(fmt::format("xer.so/ov: interpreter {}/{} recompiler {}/{}", a.so, a.ov, b.so, b.ov));
			if (a.xer != b.xer)
				add(fmt::format("xer: interpreter {:08x} recompiler {:08x}", a.xer, b.xer));
			if (a.lr != b.lr)
				add(fmt::format("lr: interpreter {:08x} recompiler {:08x}", a.lr, b.lr));
			if (a.ctr != b.ctr && !unused(PPCREC_NAME_SPR0 + SPR_CTR))
				add(fmt::format("ctr: interpreter {:08x} recompiler {:08x}", a.ctr, b.ctr));
			for (uint32 i = 0; i < kDataSize; i += 4)
			{
				uint32 x, y;
				memcpy(&x, a.data + i, 4), memcpy(&y, b.data + i, 4);
				if (x == y)
					continue;
				x = _swapEndianU32(x), y = _swapEndianU32(y);
				if (!s_exactNan && (x & 0x7FFFFFFF) > 0x7F800000 && (y & 0x7FFFFFFF) > 0x7F800000)
					continue;
				add(fmt::format("[base{:+#x}]: interpreter {:08x} recompiler {:08x}", (sint32)(kData + i - kDataBase), x, y));
			}
			return out;
		}

		uint32 s_nextCode = 0;
		// Translations are never freed, so programs move through the code area and old ones are thrown away on return.
		uint32 PlaceCode(const std::vector<uint32>& code)
		{
			if (s_nextCode + code.size() * 4 + 64 > 0x3F0000)
			{
				PPCRecompiler_invalidateRange(kCode, kCode + kCodeSize);
				s_nextCode = 0;
			}
			const uint32 address = kCode + 0x1000 + s_nextCode;
			s_nextCode += (uint32)((code.size() * 4 + 31) & ~31) + 32;
			PPCRecompiler_invalidateRange(address, address + (uint32)code.size() * 4);
			for (uint32 i = 0; i < code.size(); i++)
				ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[address / 4 + i] = PPCRecompiler_leaveRecompilerCode_unvisited;
			WriteCode(address, code);
			return address;
		}

		enum class Outcome { Same, Different, Refused, Endless };
		sint32 s_quantum = 0x3FFFFFFF;
		// Time slices end by the cycles that recompiled code counts, one for each instruction on average. Only the sums over
		// many programs have to agree, the way through a single one may be far from the average
		struct CycleTotals
		{
			uint64 instructions, counted;
		};
		CycleTotals s_cycles;
		Outcome Try(const std::vector<uint32>& code, const State& before, std::string* difference = nullptr)
		{
			static State interpreter, recompiler;
			const uint32 address = PlaceCode(code);
			Apply(before, address);
			if (!RunInterpreter())
				return Outcome::Endless;
			Capture(interpreter);
			Apply(before, address);
			uint32 interpreted;
			if (!RunRecompiler(interpreted, s_quantum))
			{
				if (difference)
					*difference = "    the recompiled program does not end\n";
				return Outcome::Different;
			}
			Capture(recompiler);
			if (!interpreted)
			{
				s_cycles.instructions += s_steps;
				s_cycles.counted += s_countedCycles;
			}
			const auto text = Difference(interpreter, recompiler, before);
			if (difference)
				*difference = text;
			if (!text.empty())
				return Outcome::Different;
			return interpreted ? Outcome::Refused : Outcome::Same;
		}

		// Leaves only the instructions that the difference needs.
		std::vector<uint32> Reduce(std::vector<uint32> code, const State& before)
		{
			for (int pass = 0; pass < 3; pass++)
			{
				bool changed = false;
				for (size_t i = 0; i + 1 < code.size(); i++)
				{
					if (code[i] == kNop)
						continue;
					const uint32 old = std::exchange(code[i], kNop);
					if (Try(code, before) == Outcome::Different)
						changed = true;
					else
						code[i] = old;
				}
				if (!changed)
					break;
			}
			return code;
		}

		// ---- Instructions ----
		enum Class : uint32 { kInteger = 1, kCarry = 2, kCompare = 4, kMemory = 8, kFloat = 16, kPaired = 32, kQuantized = 64, kEverything = 127, kFlagBits = 128 };
		struct Op
		{
			const char* name;
			uint32 kind;
			std::function<uint32()> make;
		};
		uint32 Rc() { return rng.chance(35); }
		std::vector<Op> MakeOps()
		{
			std::vector<Op> ops;
			auto imm = [] { return (sint32)(sint16)RandomWord(); };
			auto d = [&](const char* name, uint32 op, uint32 kind = kInteger) { ops.push_back({name, kind, [=] { return D(op, Gpr(), Gpr(), imm()); }}); };
			auto xo = [&](const char* name, uint32 code, uint32 kind = kInteger) { ops.push_back({name, kind, [=] { return X(31, Gpr(), Gpr(), Gpr(), code, Rc()); }}); };
			auto xo2 = [&](const char* name, uint32 code, uint32 kind = kInteger) { ops.push_back({name, kind, [=] { return X(31, Gpr(), Gpr(), 0, code, Rc()); }}); };
			auto field = [] { return rng.below(8) << 2; };
			d("mulli", 7), d("subfic", 8, kCarry), d("addic", 12, kCarry), d("addic.", 13, kCarry), d("addi", 14), d("addis", 15);
			d("ori", 24), d("oris", 25), d("xori", 26), d("xoris", 27), d("andi.", 28), d("andis.", 29);
			ops.push_back({"cmplwi", kCompare, [=] { return D(10, field(), Gpr(), imm()); }});
			ops.push_back({"cmpwi", kCompare, [=] { return D(11, field(), Gpr(), imm()); }});
			ops.push_back({"cmpw", kCompare, [=] { return X(31, field(), Gpr(), Gpr(), 0); }});
			ops.push_back({"cmplw", kCompare, [=] { return X(31, field(), Gpr(), Gpr(), 32); }});
			ops.push_back({"rlwimi", kInteger, [] { return M(20, Gpr(), Gpr(), rng.below(32), rng.below(32), rng.below(32), Rc()); }});
			ops.push_back({"rlwinm", kInteger, [] { return M(21, Gpr(), Gpr(), rng.below(32), rng.below(32), rng.below(32), Rc()); }});
			ops.push_back({"rlwnm", kInteger, [] { return M(23, Gpr(), Gpr(), Gpr(), rng.below(32), rng.below(32), Rc()); }});
			xo("subfc", 8, kCarry), xo("addc", 10, kCarry), xo("mulhwu", 11), xo("mulhw", 75), xo("subf", 40), xo2("neg", 104);
			xo("subfe", 136, kCarry), xo("adde", 138, kCarry), xo2("subfze", 200, kCarry), xo2("addze", 202, kCarry);
			xo2("subfme", 232, kCarry), xo2("addme", 234, kCarry), xo("mullw", 235), xo("add", 266), xo("divwu", 459), xo("divw", 491);
			xo("subfco", 520, kCarry), xo("addco", 522, kCarry), xo("subfo", 552), xo("addo", 778), xo("mullwo", 747), xo("divwuo", 971), xo("divwo", 1003), xo2("nego", 616);
			xo("slw", 24), xo("and", 28), xo("andc", 60), xo("nor", 124), xo("eqv", 284), xo("xor", 316), xo("orc", 412), xo("or", 444), xo("nand", 476);
			xo("srw", 536), xo("sraw", 792, kCarry), xo2("cntlzw", 26), xo2("extsh", 922), xo2("extsb", 954);
			ops.push_back({"srawi", kCarry, [] { return X(31, Gpr(), Gpr(), rng.below(32), 824, Rc()); }});
			ops.push_back({"mfcr", kCompare, [] { return X(31, Gpr(), 0, 0, 19); }});
			ops.push_back({"mtcrf", kCompare, [] { return 31u << 26 | Gpr() << 21 | rng.below(256) << 12 | 144 << 1; }});
			ops.push_back({"mcrf", kCompare, [=] { return X(19, field(), field(), 0, 0); }});
			ops.push_back({"mcrxr", kCompare, [=] { return X(31, field(), 0, 0, 512); }});
			for (auto [name, code] : std::initializer_list<std::pair<const char*, uint32>>{{"crnor", 33}, {"crandc", 129}, {"crxor", 193}, {"crnand", 225}, {"crand", 257}, {"creqv", 289}, {"crorc", 417}, {"cror", 449}})
				ops.push_back({name, kCompare, [=] { return X(19, rng.below(32), rng.below(32), rng.below(32), code); }});
			auto spr = [](uint32 code, uint32 reg, uint32 number) { return X(31, reg, number & 31, number >> 5, code); };
			ops.push_back({"mflr", kInteger, [=] { return spr(339, Gpr(), 8); }});
			ops.push_back({"mfctr", kInteger, [=] { return spr(339, Gpr(), 9); }});
			ops.push_back({"mtctr", kInteger, [=] { return spr(467, Gpr(), 9); }});
			ops.push_back({"mfxer", kCarry, [=] { return spr(339, Gpr(), 1); }});
			ops.push_back({"mtxer", kCarry, [=] { return spr(467, Gpr(), 1); }});
			ops.push_back({"mfspr gqr", kInteger, [=] { return spr(339, Gpr(), 896 + rng.below(8)); }});

			// memory: base + displacement, base + index, and the forms that write the address back
			struct Access { const char* name; uint32 op; uint32 align; };
			for (auto [name, op, align] : std::initializer_list<Access>{{"lwz", 32, 1}, {"lbz", 34, 1}, {"stw", 36, 1}, {"stb", 38, 1}, {"lhz", 40, 1}, {"lha", 42, 1}, {"sth", 44, 1}})
				ops.push_back({name, kMemory, [=] { return D(op, Gpr(), rBase, Offset(align)); }});
			for (auto [name, op, align] : std::initializer_list<Access>{{"lwzu", 33, 4}, {"lbzu", 35, 1}, {"stwu", 37, 4}, {"stbu", 39, 1}, {"lhzu", 41, 2}, {"lhau", 43, 2}, {"sthu", 45, 2}})
				ops.push_back({name, kMemory, [=] { return D(op, Gpr(), rUpdate, (sint32)rng.below(9) * 4 - 16); }});
			for (auto [name, op, align] : std::initializer_list<Access>{{"lwzx", 23, 4}, {"lbzx", 87, 1}, {"stwx", 151, 4}, {"stbx", 215, 1}, {"lhzx", 279, 2}, {"lhax", 343, 2}, {"sthx", 407, 2}, {"lwbrx", 534, 4}, {"stwbrx", 662, 4}, {"lhbrx", 790, 2}, {"sthbrx", 918, 2}})
				ops.push_back({name, kMemory, [=] { return rng.chance(20) ? X(31, Gpr(), 0, rBase, op) : rng.chance(50) ? X(31, Gpr(), rBase, rIndex, op) : X(31, Gpr(), rIndex, rBase, op); }});
			for (auto [name, op, align] : std::initializer_list<Access>{{"lwzux", 55, 4}, {"lbzux", 119, 1}, {"stwux", 183, 4}, {"stbux", 247, 1}, {"lhzux", 311, 2}, {"lhaux", 375, 2}, {"sthux", 439, 2}})
				ops.push_back({name, kMemory, [=] { return X(31, Gpr(), rUpdate, 29, op); }}); // r29 is kept small, see Prepare
			ops.push_back({"lmw", kMemory, [] { return D(46, 30, rBase, Offset(4)); }});
			ops.push_back({"stmw", kMemory, [] { return D(47, 20 + rng.below(12), rBase, Offset(4)); }});
			ops.push_back({"lswi", kMemory, [] { return X(31, 5 + rng.below(3), rBase, 1 + rng.below(16), 597); }});
			ops.push_back({"stswi", kMemory, [] { return X(31, 5 + rng.below(3), rBase, 1 + rng.below(16), 725); }});
			ops.push_back({"dcbz", kMemory, [] { return X(31, 0, rBase, rIndex, 1014); }});
			ops.push_back({"dcbf", kMemory, [] { return X(31, 0, rBase, rIndex, 86); }});

			// floating point
			auto fx = [&](const char* name, uint32 op, uint32 code, uint32 kind = kFloat) { ops.push_back({name, kind, [=] { return X(op, Fpr(), 0, Fpr(), code); }}); };
			auto fab = [&](const char* name, uint32 op, uint32 code, uint32 kind = kFloat) { ops.push_back({name, kind, [=] { return A(op, Fpr(), Fpr(), Fpr(), 0, code); }}); };
			auto fac = [&](const char* name, uint32 op, uint32 code, uint32 kind = kFloat) { ops.push_back({name, kind, [=] { return A(op, Fpr(), Fpr(), 0, Fpr(), code); }}); };
			auto fabc = [&](const char* name, uint32 op, uint32 code, uint32 kind = kFloat) { ops.push_back({name, kind, [=] { return A(op, Fpr(), Fpr(), Fpr(), Fpr(), code); }}); };
			fab("fdivs", 59, 18), fab("fsubs", 59, 20), fab("fadds", 59, 21), fx("fres", 59, 24), fac("fmuls", 59, 25);
			fabc("fmsubs", 59, 28), fabc("fmadds", 59, 29), fabc("fnmsubs", 59, 30), fabc("fnmadds", 59, 31);
			fab("fdiv", 63, 18), fab("fsub", 63, 20), fab("fadd", 63, 21), fabc("fsel", 63, 23), fac("fmul", 63, 25), fx("frsqrte", 63, 26);
			fabc("fmsub", 63, 28), fabc("fmadd", 63, 29), fabc("fnmsub", 63, 30), fabc("fnmadd", 63, 31);
			fx("frsp", 63, 12), fx("fctiw", 63, 14), fx("fctiwz", 63, 15), fx("fneg", 63, 40), fx("fmr", 63, 72), fx("fnabs", 63, 136), fx("fabs", 63, 264);
			ops.push_back({"fcmpu", kFloat, [=] { return X(63, field(), Fpr(), Fpr(), 0); }});
			ops.push_back({"fcmpo", kFloat, [=] { return X(63, field(), Fpr(), Fpr(), 32); }});
			for (auto [name, op, align] : std::initializer_list<Access>{{"lfs", 48, 4}, {"lfd", 50, 4}, {"stfs", 52, 4}, {"stfd", 54, 4}})
				ops.push_back({name, kFloat, [=] { return D(op, Fpr(), rBase, Offset(align)); }});
			for (auto [name, op, align] : std::initializer_list<Access>{{"lfsu", 49, 4}, {"lfdu", 51, 4}, {"stfsu", 53, 4}, {"stfdu", 55, 4}})
				ops.push_back({name, kFloat, [=] { return D(op, Fpr(), rUpdate, (sint32)rng.below(9) * 4 - 16); }});
			for (auto [name, op, align] : std::initializer_list<Access>{{"lfsx", 535, 4}, {"lfdx", 599, 4}, {"stfsx", 663, 4}, {"stfdx", 727, 4}, {"stfiwx", 983, 4}})
				ops.push_back({name, kFloat, [=] { return X(31, Fpr(), rBase, rIndex, op); }});
			for (auto [name, op, align] : std::initializer_list<Access>{{"lfsux", 567, 4}, {"lfdux", 631, 4}, {"stfsux", 695, 4}, {"stfdux", 759, 4}})
				ops.push_back({name, kFloat, [=] { return X(31, Fpr(), rUpdate, 29, op); }});

			// paired singles
			for (auto [name, code] : std::initializer_list<std::pair<const char*, uint32>>{{"ps_cmpu0", 0}, {"ps_cmpo0", 32}, {"ps_cmpu1", 64}, {"ps_cmpo1", 96}})
				ops.push_back({name, kPaired, [=] { return X(4, field(), Fpr(), Fpr(), code); }});
			fx("ps_neg", 4, 40, kPaired), fx("ps_mr", 4, 72, kPaired), fx("ps_nabs", 4, 136, kPaired), fx("ps_abs", 4, 264, kPaired);
			fabc("ps_sum0", 4, 10, kPaired), fabc("ps_sum1", 4, 11, kPaired), fac("ps_muls0", 4, 12, kPaired), fac("ps_muls1", 4, 13, kPaired);
			fabc("ps_madds0", 4, 14, kPaired), fabc("ps_madds1", 4, 15, kPaired);
			for (auto [name, code] : std::initializer_list<std::pair<const char*, uint32>>{{"ps_merge00", 528}, {"ps_merge01", 560}, {"ps_merge10", 592}, {"ps_merge11", 624}})
				ops.push_back({name, kPaired, [=] { return X(4, Fpr(), Fpr(), Fpr(), code); }});
			fab("ps_div", 4, 18, kPaired), fab("ps_sub", 4, 20, kPaired), fab("ps_add", 4, 21, kPaired), fabc("ps_sel", 4, 23, kPaired), fx("ps_res", 4, 24, kPaired);
			fac("ps_mul", 4, 25, kPaired), fx("ps_rsqrte", 4, 26, kPaired), fabc("ps_msub", 4, 28, kPaired), fabc("ps_madd", 4, 29, kPaired);
			fabc("ps_nmsub", 4, 30, kPaired), fabc("ps_nmadd", 4, 31, kPaired);
			auto gqr = [] { return rng.chance(40) ? 0 : rng.below(8); };
			ops.push_back({"psq_l", kQuantized, [=] { return Psq(56, Fpr(), rBase, rng.below(2), gqr(), Offset(4)); }});
			ops.push_back({"psq_st", kQuantized, [=] { return Psq(60, Fpr(), rBase, rng.below(2), gqr(), Offset(4)); }});
			ops.push_back({"psq_lu", kQuantized, [=] { return Psq(57, Fpr(), rUpdate, rng.below(2), gqr(), (sint32)rng.below(9) * 4 - 16); }});
			ops.push_back({"psq_stu", kQuantized, [=] { return Psq(61, Fpr(), rUpdate, rng.below(2), gqr(), (sint32)rng.below(9) * 4 - 16); }});
			ops.push_back({"psq_lx", kQuantized, [=] { return PsqX(6, Fpr(), rBase, rIndex, rng.below(2), gqr()); }});
			ops.push_back({"psq_stx", kQuantized, [=] { return PsqX(7, Fpr(), rBase, rIndex, rng.below(2), gqr()); }});
			return ops;
		}
		const std::vector<Op>& Ops()
		{
			static const auto ops = MakeOps();
			return ops;
		}
		const char* NameOf(uint32 word, const std::vector<std::pair<uint32, const char*>>& names)
		{
			for (auto& [w, name] : names)
				if (w == word)
					return name;
			return word == kNop ? "nop" : word == kBlr ? "blr" : "";
		}

		struct Program
		{
			std::vector<uint32> code;
			std::vector<std::pair<uint32, const char*>> names;
			void add(const Op& op)
			{
				const uint32 word = op.make();
				code.push_back(word);
				names.emplace_back(word, op.name);
			}
			void raw(uint32 word, const char* name)
			{
				code.push_back(word);
				names.emplace_back(word, name);
			}
		};
		void Report(const char* what, const Program& program, const State& before, uint64 seed, const std::string& first)
		{
			const auto reduced = Reduce(program.code, before);
			std::string difference;
			Try(reduced, before, &difference);
			printf("  %s, seed %llu:\n", what, (unsigned long long)seed);
			for (size_t i = 0; i < reduced.size(); i++)
				if (reduced[i] != kNop)
					printf("    +%03zx %08x %s\n", i * 4, reduced[i], NameOf(reduced[i], program.names));
			if (difference.empty()) // depends on what ran before
				printf("    only once:\n%s", first.c_str());
			printf("%s", difference.c_str());
			fflush(stdout);
		}
		void Prepare(State& state, Floats kind)
		{
			Randomize(state, kind);
			state.gpr[29] = rng.below(5) * 4;
		}

		// ---- Suites ----
		bool Matches(const char* name, const std::string& filter)
		{
			return filter.empty() || filter == name;
		}
		// Every instruction by itself, then a few of the same kind in a row.
		int SuiteOps(const Settings& settings)
		{
			int bad = 0;
			static State before;
			std::vector<const char*> refused;
			for (const auto& op : Ops())
			{
				if (!Matches(op.name, settings.filter))
					continue;
				uint32 different = 0, fallback = 0, cases = settings.count ? settings.count : 300;
				for (uint32 i = 0; i < cases; i++)
				{
					const uint64 seed = settings.seed * 1000003 + i;
					rng.s = seed * 0x9E3779B97F4A7C15 | 1;
					Prepare(before, i % 2 ? Floats::Any : Floats::Usual);
					Program program;
					for (uint32 n = i % 4 ? 1 : 6; n; n--)
						program.add(op);
					program.raw(kBlr, "blr");
					const auto outcome = Try(program.code, before);
					if (outcome == Outcome::Refused)
						fallback++;
					else if (outcome != Outcome::Same && different++ < settings.examples)
						Report(op.name, program, before, seed, "");
				}
				if (fallback)
					refused.push_back(op.name);
				if (different)
				{
					printf("DIFFERENT %-12s %u of %u\n", op.name, different, cases);
					bad++;
				}
			}
			printf("ops: %zu instructions, %d differ\n", Ops().size(), bad);
			if (!refused.empty())
			{
				printf("left to the interpreter:");
				for (auto name : refused)
					printf(" %s", name);
				printf("\n");
			}
			return bad;
		}

		// Whole functions: branches over parts, counted loops, calls.
		Program RandomFunction(uint32 kinds, uint32 length, bool calls)
		{
			Program p;
			static std::vector<const Op*> usable;
			static uint32 usableKinds = 0;
			if (usableKinds != kinds)
			{
				usable.clear();
				for (auto& op : Ops())
					if (op.kind & kinds)
						usable.push_back(&op);
				usableKinds = kinds;
			}
			auto some = [&](uint32 n) {
				while (n--)
				{
					const Op& op = *usable[rng.below((uint32)usable.size())];
					if ((kinds & (kFloat | kPaired)) && rng.below(24) == 0)
					{
						// a call of a C++ function in the middle. What it returns is only an estimate, so that is overwritten
						const uint32 result = rng.below(32) << 21, operand = rng.below(32) << 11;
						const bool isRoot = rng.chance(50);
						p.raw((isRoot ? 63u : 59u) << 26 | result | operand | (isRoot ? 26 : 24) << 1, isRoot ? "frsqrte" : "fres");
						p.raw(4u << 26 | result | operand | 72 << 1, "ps_mr");
					}
					if ((kinds & kFlagBits) && rng.below(4) == 0)
					{
						// one flag as a number, after the flags have changed again in between
						const uint32 all = Gpr(), bit = rng.below(32);
						p.raw(X(31, all, 0, 0, 19), "mfcr");
						if (rng.chance(70))
							p.raw(D(11, (rng.chance(60) ? bit / 4 : rng.below(8)) << 2, Gpr(), (sint32)rng.below(9) - 4), "cmpwi");
						p.raw(M(21, all, rng.chance(50) ? all : Gpr(), (bit + 1) & 31, 31, 31, 0), "rlwinm");
						if (rng.chance(30))
							p.raw(M(21, all, Gpr(), (rng.below(32) + 1) & 31, 31, 31, 0), "rlwinm");
					}
					if ((kinds & kFlagBits) && rng.below(6) == 0)
					{
						// "a and b" without a branch: the flags of up to six compares are kept, and only then is one of each taken
						// out. FIFA 13 decides that way who runs where
						static const uint8 registers[] = {14, 15, 24, 25, 26, 27, 30, 31, 9, 10, 11, 12};
						uint32 kept[6], bits[6];
						const uint32 count = 2 + rng.below(5), first = rng.below(12);
						const uint32 sharedBit = rng.below(32);
						for (uint32 k = 0; k < count; k++)
						{
							kept[k] = registers[(first + k) % 12];
							bits[k] = rng.chance(60) ? sharedBit : rng.below(32);
							p.raw(D(11, bits[k] / 4 << 2, Gpr(), (sint32)rng.below(9) - 4), "cmpwi");
							p.raw(X(31, kept[k], 0, 0, 19), "mfcr");
						}
						if (rng.chance(70))
							p.raw(D(11, sharedBit / 4 << 2, Gpr(), (sint32)rng.below(9) - 4), "cmpwi");
						for (uint32 k = 0; k < count; k++)
							p.raw(M(21, kept[k], kept[k], (bits[k] + 1) & 31, 31, 31, 0), "rlwinm");
					}
					if (!s_anyDouble && !strncmp(op.name, "lfd", 3))
						continue; // would bring in numbers wider than a single
					if (!s_estimates && (!strcmp(op.name, "fres") || !strcmp(op.name, "frsqrte") || !strcmp(op.name, "ps_res") || !strcmp(op.name, "ps_rsqrte")))
						continue; // known to differ
					if (!strncmp(op.name, "fctiw", 5))
						continue; // the upper half of its result differs and no game looks at it
					if (!strcmp(op.name, "lmw") || !strcmp(op.name, "mtctr"))
						continue; // would overwrite the registers that steer the program
					p.add(op);
				}
			};
			std::vector<size_t> callSites;
			if (calls)
			{
				p.raw(X(31, 2, 8, 0, 339), "mflr r2");
				p.raw(D(36, 2, 1, 0x7F0), "stw r2");
			}
			while (p.code.size() < length)
			{
				switch (rng.below(calls ? 5 : 4))
				{
				case 0: some(1 + rng.below(8)); break;
				case 1: // skip a part
				{
					const size_t at = p.code.size();
					p.raw(0, "bc");
					some(1 + rng.below(6));
					const uint32 word = Bc(rng.chance(50) ? 12 : 4, rng.below(32), (sint32)(p.code.size() - at) * 4);
					p.code[at] = word, p.names.emplace_back(word, "bc");
					break;
				}
				case 2: // loop on the counter register
				{
					p.raw(D(14, 28, 0, 1 + (sint32)rng.below(5)), "li r28");
					p.raw(X(31, 28, 9, 0, 467), "mtctr r28");
					const size_t top = p.code.size();
					p.raw(D(14, rUpdate, rBase, 0), "addi r22");
					some(1 + rng.below(10));
					p.raw(Bc(16, 0, (sint32)(top - p.code.size()) * 4), "bdnz");
					break;
				}
				case 3: // loop on a register, with a way out in the middle
				{
					p.raw(D(14, rLoop, 0, 1 + (sint32)rng.below(5)), "li r23");
					const size_t top = p.code.size();
					p.raw(D(14, rUpdate, rBase, 0), "addi r22");
					some(1 + rng.below(6));
					const size_t leave = p.code.size();
					p.raw(0, "bc");
					some(1 + rng.below(4));
					p.raw(D(13, rLoop, rLoop, -1), "addic. r23");
					p.raw(Bc(4, 2, (sint32)(top - p.code.size()) * 4), "bne");
					const uint32 word = Bc(rng.chance(50) ? 12 : 4, rng.below(32), (sint32)(p.code.size() - leave) * 4);
					p.code[leave] = word, p.names.emplace_back(word, "bc");
					break;
				}
				case 4:
					callSites.push_back(p.code.size());
					p.raw(0, "bl");
					p.raw(D(14, rUpdate, rBase, 0), "addi r22");
					break;
				}
			}
			if (calls)
			{
				p.raw(D(32, 2, 1, 0x7F0), "lwz r2");
				p.raw(X(31, 2, 8, 0, 467), "mtlr r2");
			}
			p.raw(kBlr, "blr");
			// the functions it calls, some of which end early
			std::vector<size_t> callees;
			for (int i = 0; i < 3 && !callSites.empty(); i++)
			{
				callees.push_back(p.code.size());
				some(1 + rng.below(6));
				if (rng.chance(40))
					p.raw(X(19, rng.chance(50) ? 12 : 4, rng.below(32), 0, 16), "bclr");
				some(1 + rng.below(6));
				p.raw(kBlr, "blr");
			}
			for (size_t site : callSites)
			{
				const uint32 word = Bl((sint32)(callees[rng.below((uint32)callees.size())] - site) * 4);
				p.code[site] = word, p.names.emplace_back(word, "bl");
			}
			return p;
		}
		int SuiteRandom(const char* name, const Settings& settings, uint32 kinds, bool calls, sint32 quantum)
		{
			if (!Matches(name, settings.filter))
				return 0;
			static State before;
			uint32 different = 0, endless = 0, fallback = 0, cases = settings.count ? settings.count : 4000;
			s_quantum = quantum;
			s_cycles = {};
			for (uint32 i = 0; i < cases; i++)
			{
				const uint64 seed = settings.seed * 1000003 + i;
				rng.s = seed * 0x9E3779B97F4A7C15 | 1;
				Prepare(before, i % 3 ? Floats::Usual : Floats::Any);
				const auto program = RandomFunction(kinds, 4 + rng.below(i % 10 ? 40 : 200), calls);
				std::string difference;
				const auto outcome = Try(program.code, before, &difference);
				if (outcome == Outcome::Endless)
					endless++;
				else if (outcome == Outcome::Refused)
					fallback++;
				else if (outcome == Outcome::Different && different++ < settings.examples)
					Report(name, program, before, seed, difference);
			}
			s_quantum = 0x3FFFFFFF;
			printf("%s %-10s %u programs, %u differ, %u partly interpreted, %u without end\n", different ? "DIFFERENT" : "same     ", name, cases, different, fallback, endless);
			bool isCountWrong = false;
			if (s_cycles.instructions)
			{
				const double ratio = (double)s_cycles.counted / (double)s_cycles.instructions;
				isCountWrong = ratio < 0.5 || ratio > 2.0;
				printf("%s %-10s counts %.2f cycles for each instruction\n", isCountWrong ? "DIFFERENT" : "same     ", name, ratio);
			}
			fflush(stdout);
			return different != 0 || isCountWrong;
		}

		// ---- Speed ----
		struct Kernel
		{
			const char* name;
			std::vector<uint32> code; // one call; ends with blr
		};
		std::vector<Kernel> Kernels()
		{
			std::vector<Kernel> all;
			auto loop = [](uint32 count, std::vector<uint32> body, std::vector<uint32> setup = {}) {
				std::vector<uint32> code = std::move(setup);
				code.push_back(D(14, 28, 0, (sint32)count));
				code.push_back(X(31, 28, 9, 0, 467));
				const size_t top = code.size();
				code.insert(code.end(), body.begin(), body.end());
				code.push_back(Bc(16, 0, (sint32)(top - code.size()) * 4));
				code.push_back(kBlr);
				return code;
			};
			const uint32 reset = D(14, rUpdate, rBase, -0x400);
			all.push_back({"integer", loop(1000, {X(31, 3, 3, 4, 266), X(31, 5, 5, 3, 316), M(21, 5, 6, 7, 3, 28, 0), X(31, 7, 6, 7, 40), D(14, 4, 4, 13)})});
			all.push_back({"compare", loop(1000, {D(14, 3, 3, 1), M(21, 3, 4, 0, 29, 31, 0), D(11, 0, 4, 3), Bc(4, 2, 8), D(14, 5, 5, 1), D(10, 4, 4, 5), Bc(12, 5, 8), D(14, 6, 6, 1), D(13, 7, 7, -1), Bc(4, 0, 8), D(14, 7, 0, 100)})});
			all.push_back({"copy", loop(256, {D(33, 5, rUpdate, 4), D(36, 5, rUpdate, 0x400)}, {reset})});
			all.push_back({"copy bytes", loop(1000, {D(35, 5, rUpdate, 1), D(38, 5, rUpdate, 0x400)}, {reset})});
			all.push_back({"float", loop(1000, {D(48, 1, rBase, 0), D(48, 2, rBase, 4), A(59, 3, 1, 3, 2, 29), A(59, 4, 3, 0, 1, 25), A(59, 5, 4, 5, 0, 21), D(52, 5, rBase, 8)})});
			all.push_back({"double", loop(1000, {A(63, 3, 1, 3, 2, 29), A(63, 4, 3, 0, 1, 25), A(63, 5, 4, 5, 0, 21), X(63, 0, 5, 1, 0)})});
			// the usual 4x4 matrix times vector with paired singles
			all.push_back({"ps matrix", loop(500, {Psq(56, 0, rBase, 0, 0, 0x40), Psq(56, 1, rBase, 0, 0, 0x48), Psq(56, 2, rBase, 0, 0, 0), Psq(56, 3, rBase, 0, 0, 8), Psq(56, 4, rBase, 0, 0, 16), Psq(56, 5, rBase, 0, 0, 24),
				A(4, 6, 2, 0, 0, 25), A(4, 7, 4, 0, 0, 25), A(4, 6, 3, 6, 1, 29), A(4, 7, 5, 7, 1, 29), A(4, 8, 6, 7, 6, 10), A(4, 8, 7, 8, 7, 11), Psq(60, 8, rBase, 0, 0, 0x50)})});
			all.push_back({"ps quantized", loop(500, {Psq(56, 1, rBase, 0, 2, 0), Psq(56, 2, rBase, 0, 3, 8), A(4, 3, 1, 2, 0, 21), Psq(60, 3, rBase, 0, 4, 16)})});
			// a small function called in a loop
			{
				std::vector<uint32> code{X(31, 2, 8, 0, 339), D(36, 2, 1, 0x7F0), D(14, 28, 0, 500), X(31, 28, 9, 0, 467)};
				const size_t top = code.size();
				code.push_back(0);
				code.push_back(0);
				code.push_back(Bc(16, 0, (sint32)(top - code.size()) * 4));
				code.insert(code.end(), {D(32, 2, 1, 0x7F0), X(31, 2, 8, 0, 467), kBlr});
				const size_t callee = code.size();
				code.insert(code.end(), {X(31, 3, 3, 4, 266), D(14, 4, 4, 3), kBlr});
				code[top] = Bl((sint32)(callee - top) * 4), code[top + 1] = Bl((sint32)(callee - top - 1) * 4);
				all.push_back({"calls", code});
			}
			// a function that calls itself twice: the way back differs from call to call
			all.push_back({"calls deep", {X(31, 2, 8, 0, 339), D(36, 2, 1, 0x7F0), D(14, 3, 0, 12), Bl(16), D(32, 2, 1, 0x7F0), X(31, 2, 8, 0, 467), kBlr,
				D(11, 0, 3, 2), Bc(4, 0, 8), kBlr, D(37, 1, 1, -32), X(31, 6, 8, 0, 339), D(36, 6, 1, 20), D(36, 3, 1, 24), D(14, 3, 3, -1), Bl(-32),
				D(32, 7, 1, 24), D(36, 3, 1, 28), D(14, 3, 7, -2), Bl(-48), D(32, 7, 1, 28), X(31, 3, 3, 7, 266), D(32, 6, 1, 20), X(31, 6, 8, 0, 467), D(14, 1, 1, 32), kBlr}});
			// calls through the counter register, as virtual functions do
			{
				std::vector<uint32> code{X(31, 2, 8, 0, 339), D(36, 2, 1, 0x7F0), D(14, 27, 0, 500), Bl(4), X(31, 26, 8, 0, 339)};
				const size_t here = 4;
				code.push_back(0); // addi r26: address of the callee
				const size_t top = code.size();
				code.insert(code.end(), {X(31, 26, 9, 0, 467), X(19, 20, 0, 0, 528, 1), D(13, 27, 27, -1), Bc(4, 2, -12)});
				code.insert(code.end(), {D(32, 2, 1, 0x7F0), X(31, 2, 8, 0, 467), kBlr});
				code[5] = D(14, 26, 26, (sint32)(code.size() - here) * 4);
				code.insert(code.end(), {X(31, 3, 3, 4, 266), D(14, 4, 4, 3), kBlr});
				(void)top;
				all.push_back({"calls bctrl", code});
			}
			return all;
		}
		// Functions that call each other and are replaced all the time: every call has to reach the newest one.
		int Links(uint32 count)
		{
			constexpr uint32 kFunctions = 12, kSpace = 0x100;
			static State before, interpreter, recompiler;
			PPCRecompiler_invalidateRange(kCode, kCode + kCodeSize);
			s_nextCode = 0;
			const auto at = [](uint32 n) { return kCode + 0x1000 + n * kSpace; };
			const auto write = [&](uint32 n) {
				std::vector<uint32> code{D(37, 1, 1, -32), X(31, 6, 8, 0, 339), D(36, 6, 1, 20), D(14, 3, 3, (sint32)rng.below(1000)), X(31, 4, 4, 3, 316)};
				const auto to = [&](uint32 other) { return (sint32)(at(other) - at(n)) - (sint32)code.size() * 4; };
				for (uint32 calls = rng.below(3); calls && n + 1 < kFunctions; calls--)
				{
					code.push_back(Bl(to(n + 1 + rng.below(kFunctions - n - 1))));
					code.push_back(X(31, 5, 5, 3, 266));
				}
				code.insert(code.end(), {D(32, 6, 1, 20), X(31, 6, 8, 0, 467), D(14, 1, 1, 32)});
				if (n + 1 < kFunctions && rng.chance(40))
					code.push_back(Bl(to(n + 1 + rng.below(kFunctions - n - 1))) & ~1u); // ends with a jump to another one
				else
					code.push_back(kBlr);
				PPCRecompiler_invalidateRange(at(n), at(n) + kSpace);
				for (uint32 k = 0; k < kSpace / 4; k++)
					ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[at(n) / 4 + k] = PPCRecompiler_leaveRecompilerCode_unvisited;
				WriteCode(at(n), code);
			};
			for (uint32 n = 0; n < kFunctions; n++)
				write(n);
			Prepare(before, Floats::Usual);
			uint32 wrong = 0;
			for (uint32 round = 0; round < count; round++)
			{
				const uint32 start = rng.below(3);
				Apply(before, at(start));
				RunInterpreter();
				Capture(interpreter);
				for (int again = 0; again < 2; again++)
				{
					Apply(before, at(start));
					uint32 interpreted;
					const bool ended = RunRecompiler(interpreted);
					Capture(recompiler);
					const auto text = ended ? Difference(interpreter, recompiler, before) : "    does not end\n";
					if (!text.empty() && wrong++ < 5)
						printf("links: round %u differs\n%s", round, text.c_str());
				}
				if (rng.chance(60))
					write(rng.below(kFunctions));
			}
			printf("links: %u rounds, %u wrong\n", count, wrong);
			return wrong ? 1 : 0;
		}

		// A flag set before a call and read after it. Nothing in the calling convention keeps it, but the C library of Green Hills
		// asks its system calls that way: FIFA 13 got no date, and stopped at the kick-off.
		int FlagsOverCalls(uint32 count)
		{
			static State before, interpreter, recompiler;
			uint32 wrong = 0;
			for (uint32 round = 0; round < count; round++)
			{
				std::vector<uint32> code{D(37, 1, 1, -32), X(31, 6, 8, 0, 339), D(36, 6, 1, 20)};
				std::vector<size_t> calls;
				const auto filler = [&] {
					for (uint32 i = rng.below(4); i; i--)
						code.push_back(D(14, 4, 4, (sint32)rng.below(100)));
				};
				for (uint32 part = 1 + rng.below(4); part; part--)
				{
					const uint32 bit = rng.below(32);
					const bool carry = rng.chance(20);
					if (carry)
						code.push_back(D(12, 5, 4, -(sint32)rng.below(0x8000))); // addic
					else if (rng.chance(50))
						code.push_back(X(19, bit, bit, bit, rng.chance(50) ? 289 : 193)); // crset, crclr
					else
						code.push_back(D(11, bit / 4 * 4, 3 + rng.below(3), (sint32)rng.below(40) - 20)); // cmpwi
					if (rng.chance(30)) // read on one of two ways only
						code.push_back(Bc(12, rng.below(32), 8)), code.push_back(D(14, 5, 5, 3));
					for (uint32 times = 1 + rng.below(2); times; times--)
					{
						filler();
						calls.push_back(code.size());
						code.push_back(0);
					}
					filler();
					if (carry)
						code.push_back(X(31, 3, 3, 0, 202)); // addze
					else
						code.push_back(Bc(rng.chance(50) ? 12 : 4, bit, 8)), code.push_back(D(14, 3, 3, 1 + (sint32)rng.below(9)));
				}
				code.insert(code.end(), {D(32, 6, 1, 20), X(31, 6, 8, 0, 467), D(14, 1, 1, 32), kBlr});
				// what it calls: short, long, or one that goes on somewhere else, like the stub of a system call
				for (const size_t call : calls)
				{
					code[call] = Bl((sint32)(code.size() - call) * 4);
					for (uint32 i = rng.chance(50) ? rng.below(3) : 20 + rng.below(20); i; i--)
						code.push_back(D(14, 7 + rng.below(3), 7, (sint32)rng.below(100)));
					code.push_back(kBlr);
				}
				const uint32 at = PlaceCode(code);
				Prepare(before, Floats::Usual);
				Apply(before, at);
				RunInterpreter();
				Capture(interpreter);
				Apply(before, at);
				uint32 interpreted;
				const bool ended = RunRecompiler(interpreted);
				Capture(recompiler);
				const auto text = ended ? Difference(interpreter, recompiler, before) : "    does not end\n";
				if (!text.empty() && wrong++ < 3)
					printf("flags over calls: round %u differs\n%s", round, text.c_str());
			}
			printf("flags over calls: %u rounds, %u wrong\n", count, wrong);
			return wrong ? 1 : 0;
		}

		void UseGameFpcr()
		{
			// as the game's threads have it: flush to zero, NaNs kept
			uint64 fpcr;
			asm volatile("mrs %0, fpcr" : "=r"(fpcr));
			fpcr = (fpcr | 1u << 24) & ~(uint64)(1u << 25);
			asm volatile("msr fpcr, %0" : : "r"(fpcr));
		}

		// Three cores take nodes off a list without locks and put them back, with the code Sonic Lost World has for it.
		// A node two cores own at once, or a list that is not whole at the end, means that stwcx. stored where it must not.
		// "atomics interpreter" is the same through the interpreter.
		int Atomics(uint32 count, bool interpreted)
		{
			constexpr uint32 kHead = kData + 0x100, kErrors = kData + 0x200, kTotal = kData + 0x300, kNodes = kData + 0x1000, kNodeSize = 0x40;
			constexpr uint32 kNodeCount = 4, kCores = 3; // few nodes: the same one comes back soon
			const uint32 rounds = interpreted ? 20000 : 200000;
			// r3 = head, r4 = errors, r5 = this core, r10 = total, ctr = rounds
			const std::vector<uint32> code{
				/* 0 take  */ X(31, 12, 0, 3, 20), // lwarx r12, 0, r3
				/* 1       */ D(11, 0, 12, 0),
				/* 2       */ Bc(12, 2, -8), // nothing there
				/* 3       */ D(32, 0, 12, 0), // the next one
				/* 4       */ X(31, 0, 0, 3, 150, 1), // stwcx. r0, 0, r3
				/* 5       */ Bc(4, 2, -20),
				/* 6       */ X(31, 0, 0, 0, 598), // sync
				/* 7       */ D(32, 6, 12, 4), // the owner has to be nobody
				/* 8       */ D(36, 5, 12, 4),
				/* 9       */ D(11, 0, 6, 0),
				/* 10      */ Bc(12, 2, 20),
				/* 11 bad  */ X(31, 7, 0, 4, 20),
				/* 12      */ D(14, 7, 7, 1),
				/* 13      */ X(31, 7, 0, 4, 150, 1),
				/* 14      */ Bc(4, 2, -12),
				/* 15 own  */ D(32, 6, 12, 4),
				/* 16      */ X(31, 0, 6, 5, 0), // still this core
				/* 17      */ Bc(4, 2, -24),
				/* 18      */ D(14, 6, 0, 0),
				/* 19      */ D(36, 6, 12, 4),
				/* 20      */ X(31, 0, 0, 0, 598),
				/* 21 put  */ X(31, 8, 0, 3, 20),
				/* 22      */ D(36, 8, 12, 0),
				/* 23      */ X(31, 12, 0, 3, 150, 1),
				/* 24      */ Bc(4, 2, -12),
				/* 25 sum  */ X(31, 9, 0, 10, 20),
				/* 26      */ D(14, 9, 9, 1),
				/* 27      */ X(31, 9, 0, 10, 150, 1),
				/* 28      */ Bc(4, 2, -12),
				/* 29      */ Bc(16, 0, -29 * 4),
				/* 30      */ kBlr};
			const uint32 address = PlaceCode(code);
			if (!interpreted && !Translate(address))
			{
				printf("atomics: not translated\n");
				return 1;
			}
			if (interpreted)
				PPCRecompiler_Disable();
			uint32 wrong = 0;
			for (uint32 run = 0; run < count; run++)
			{
				memory_writeU32(kErrors, 0);
				memory_writeU32(kTotal, 0);
				memory_writeU32(kHead, kNodes);
				for (uint32 i = 0; i < kNodeCount; i++)
				{
					memory_writeU32(kNodes + i * kNodeSize, i + 1 < kNodeCount ? kNodes + (i + 1) * kNodeSize : 0);
					memory_writeU32(kNodes + i * kNodeSize + 4, 0);
				}
				std::atomic<uint32> ready = 0, stuck = 0;
				std::vector<std::thread> cores;
				for (uint32 core = 0; core < kCores; core++)
					cores.emplace_back([&, core] {
						UseGameFpcr();
						s_cpu = PPCInterpreter_createInstance(address);
						PPCInterpreter_setCurrentInstance(s_cpu);
						s_cpu->gpr[1] = kData + 0x3000 + core * 0x200;
						s_cpu->gpr[3] = kHead, s_cpu->gpr[4] = kErrors, s_cpu->gpr[5] = core + 1, s_cpu->gpr[10] = kTotal;
						s_cpu->spr.CTR = rounds;
						s_cpu->spr.LR = kExit;
						ready++;
						while (ready < kCores)
							;
						const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
						for (uint32 step = 0; s_cpu->instructionPointer != kExit; step++)
						{
							if ((!interpreted || step % 4096 == 0) && std::chrono::steady_clock::now() > end)
							{
								stuck++; // a broken list may have no end
								break;
							}
							if (interpreted)
							{
								PPCInterpreterSlim_executeInstruction(s_cpu);
								continue;
							}
							s_cpu->remainingCycles = 100000;
							auto entry = ppcRecompilerInstanceData->ppcRecompilerDirectJumpTable[s_cpu->instructionPointer / 4];
							if (entry == PPCRecompiler_leaveRecompilerCode_visited || entry == PPCRecompiler_leaveRecompilerCode_unvisited)
								PPCInterpreterSlim_executeInstruction(s_cpu);
							else
								PPCRecompiler_enterRecompilerCode((uint64)entry, (uint64)s_cpu);
						}
					});
				for (auto& core : cores)
					core.join();
				uint32 found = 0;
				for (uint32 node = memory_readU32(kHead); node >= kNodes && node < kNodes + kNodeCount * kNodeSize && found <= kNodeCount; node = memory_readU32(node))
					found++;
				const uint32 errors = memory_readU32(kErrors), total = memory_readU32(kTotal);
				if (errors || stuck || found != kNodeCount || total != rounds * kCores)
				{
					if (wrong++ < 5)
						printf("atomics: run %u: %u nodes with two owners, %u of %u nodes left, %u of %u rounds, %u cores stuck\n", run, errors, found, kNodeCount, total, rounds * kCores, stuck.load());
				}
			}
			if (interpreted)
				PPCRecompiler_Enable();
			printf("%s atomics%s: %u runs, %u wrong\n", wrong ? "DIFFERENT" : "same     ", interpreted ? " (interpreter)" : "", count, wrong);
			return wrong ? 1 : 0;
		}

		void Bench(const Settings& settings)
		{
			static State state;
			rng.s = 12345;
			Prepare(state, Floats::Usual);
			state.gqr[2] = 5 << 24 | 7 << 16 | 5 << 8 | 7, state.gqr[3] = 7 << 24 | 6 << 16 | 7 << 8 | 6, state.gqr[4] = 5 << 24 | 7 << 16 | 5 << 8 | 7;
			for (uint32 i = 0; i < kDataSize; i += 4)
			{
				const uint32 one = _swapEndianU32(std::bit_cast<uint32>(0.5f));
				memcpy(state.data + i, &one, 4);
			}
			for (auto& v : state.fpr)
				v[0] = v[1] = std::bit_cast<uint64>(0.5);
			for (auto& kernel : Kernels())
			{
				if (!Matches(kernel.name, settings.filter))
					continue;
				const uint32 address = PlaceCode(kernel.code);
				double best = 1e30;
				uint32 interpreted = 0;
				for (int round = 0; round < 12; round++)
				{
					const auto start = std::chrono::steady_clock::now();
					for (int i = 0; i < 400; i++)
					{
						s_cpu->instructionPointer = address;
						if (!i)
							Apply(state, address);
						s_cpu->spr.LR = kExit;
						RunRecompiler(interpreted);
					}
					best = std::min(best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 400);
				}
				if (interpreted)
					printf("%-14s %8.3f us (%u steps interpreted, first %08x)\n", kernel.name, best, interpreted, s_refusedOpcode);
				else
					printf("%-14s %8.3f us\n", kernel.name, best);
				fflush(stdout);
			}
		}

		void Start()
		{
			memory_init();
			// through the core's own ranges: it looks there before it follows a branch
			mmuRange_TEXT_AREA.mapMem();
			mmuRange_MEM2.mapMem();
			PPCRecompiler_init();
			PPCRecompiler_allocateRange(kCode, kCodeSize);
			s_cpu = PPCInterpreter_createInstance(0);
			PPCInterpreter_setCurrentInstance(s_cpu);
			UseGameFpcr();
		}
	} // namespace

	int RunCpu(const Settings& settings)
	{
		Start();
		s_exactNan = settings.exactNan;
		s_startWithOverflow = settings.startWithOverflow;
		s_anyDouble = settings.anyDouble;
		s_estimates = settings.estimates;
		if (settings.suite == "links")
			return Links(settings.count ? settings.count : 5000) | FlagsOverCalls(settings.count ? settings.count : 5000);
		if (settings.suite == "atomics")
			return Atomics(settings.count ? settings.count : 20, false) | Atomics(settings.count ? settings.count : 20, true);
		if (settings.suite == "bench")
		{
			Bench(settings);
			return 0;
		}
		int bad = 0;
		if (settings.suite == "ops" || settings.suite == "all")
			bad += SuiteOps(settings);
		if (settings.suite == "random" || settings.suite == "all")
		{
			const uint32 integers = kInteger | kCarry | kCompare;
			bad += SuiteRandom("integer", settings, integers, false, 0x3FFFFFFF);
			bad += SuiteRandom("flags", settings, kInteger | kCompare | kFlagBits, false, 0x3FFFFFFF);
			bad += SuiteRandom("memory", settings, integers | kMemory, false, 0x3FFFFFFF);
			bad += SuiteRandom("float", settings, kFloat | kInteger | kCompare, false, 0x3FFFFFFF);
			bad += SuiteRandom("paired", settings, kPaired | kQuantized | kFloat, false, 0x3FFFFFFF);
			// random functions hand values to each other in any register, which the calling convention does not allow
			const bool calls = !IMLAbi_IsOn();
			bad += SuiteRandom(calls ? "calls" : "everything", settings, kEverything, calls, 0x3FFFFFFF);
			bad += SuiteRandom("quantum", settings, kEverything, calls, 25);
		}
		printf("%s\n", bad ? "DIFFERENCES FOUND" : "NO DIFFERENCES");
		return bad ? 1 : 0;
	}
} // namespace oracle
