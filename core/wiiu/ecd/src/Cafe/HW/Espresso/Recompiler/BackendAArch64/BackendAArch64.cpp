#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "BackendAArch64.h"

#pragma push_macro("CSIZE")
#undef CSIZE
#include <xbyak_aarch64.h>
#pragma pop_macro("CSIZE")
#include <xbyak_aarch64_util.h>

#include <cstddef>
#include <sys/mman.h>

#include "../PPCRecompiler.h"
#include "../IML/IML.h"
#include "Common/precompiled.h"
#include "Common/cpu_features.h"
#include "HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "HW/Espresso/Interpreter/PPCInterpreterHelper.h"
#include "HW/Espresso/PPCState.h"
#include "HW/Espresso/PPCReservation.h"
#include "bridge/DirectLinks.h"
#include "bridge/ThreadData.h"

using namespace Xbyak_aarch64;

constexpr uint32 TEMP_GPR_1_ID = 25;
constexpr uint32 TEMP_GPR_2_ID = 26;
constexpr uint32 PPC_RECOMPILER_INSTANCE_DATA_REG_ID = 27;
constexpr uint32 MEMORY_BASE_REG_ID = 28;
constexpr uint32 HCPU_REG_ID = 29;

constexpr uint32 TEMP_FPR_ID = 31;

struct FPReg
{
	explicit FPReg(size_t index)
		: index(index), VReg(index), QReg(index), DReg(index), SReg(index), HReg(index), BReg(index)
	{
	}
	const size_t index;
	const ::VReg VReg;
	const ::QReg QReg;
	const ::DReg DReg;
	const ::SReg SReg;
	const ::HReg HReg;
	const ::BReg BReg;
};

struct GPReg
{
	explicit GPReg(size_t index)
		: index(index), XReg(index), WReg(index)
	{
	}
	const size_t index;
	const ::XReg XReg;
	const ::WReg WReg;
};

static const XReg HCPU_REG{HCPU_REG_ID}, PPC_REC_INSTANCE_REG{PPC_RECOMPILER_INSTANCE_DATA_REG_ID}, MEM_BASE_REG{MEMORY_BASE_REG_ID};
static const GPReg TEMP_GPR1{TEMP_GPR_1_ID};
static const GPReg TEMP_GPR2{TEMP_GPR_2_ID};
// Every jump through the table has the place of its target in the table here, twice the guest address. Behind an entry
// without code, leaveRecompilerCode reads the address from it.
static const GPReg TARGET{TEMP_GPR_2_ID};
static_assert(offsetof(PPCRecompilerInstanceData_t, ppcRecompilerDirectJumpTable) == 0);

static const FPReg TEMP_FPR{TEMP_FPR_ID};

// remainingCycles is decremented at the start of every segment and tested on every backward jump.
// Kept in memory, each segment pays a load, a subtract and a store, and the next test reloads it:
// one long dependency chain through store-to-load forwarding. With the register it is one sub.
// Synchronised with PPCInterpreter_t::remainingCycles when entering and leaving recompiled code and
// around HLE calls (the only C++ code that runs in between and reads or changes it).
static const GPReg CYCLES_REG{IMLArchAArch64::PHYSREG_GPR_CYCLES};
bool PPCRecompilerAArch64_cyclesInRegister()
{
	static const bool s_enabled = PerfLog::Tunable("jit_cycles_reg", 1) != 0;
	return s_enabled;
}

// from the most used on
struct GuestHome
{
	IMLName name;
	uint32 offset; // in PPCInterpreter_t
	uint32 host;
};

static const std::vector<GuestHome>& guestHomes()
{
	static const std::vector<GuestHome> s_homes = [] {
		constexpr uint32 HOSTS[] = {19, 20, 21, 22, 23, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8};
		constexpr sint32 LINK = -1;
		constexpr sint32 GUESTS[std::size(HOSTS)] = {1, 3, 31, LINK, 4, 30, 0, 5, 12, 11, 6, 29, 28, 7, 10};
		const size_t count = std::clamp<size_t>((size_t)PerfLog::Tunable("jit_homes", 12), 0, std::size(HOSTS));
		std::vector<GuestHome> homes;
		for (size_t i = 0; i < count; i++)
		{
			if (GUESTS[i] == LINK)
				homes.push_back({PPCREC_NAME_SPR0 + SPR_LR, (uint32)offsetof(PPCInterpreter_t, spr.LR), HOSTS[i]});
			else
				homes.push_back({PPCREC_NAME_R0 + (uint32)GUESTS[i], (uint32)(offsetof(PPCInterpreter_t, gpr) + sizeof(uint32) * GUESTS[i]), HOSTS[i]});
		}
		std::sort(homes.begin(), homes.end(), [](const GuestHome& a, const GuestHome& b) { return a.offset < b.offset; });
		return homes;
	}();
	return s_homes;
}

sint32 PPCRecompilerAArch64_homeOf(IMLName name)
{
	for (const GuestHome& home : guestHomes())
	{
		if (home.name == name)
			return (sint32)home.host;
	}
	return -1;
}

// Guest calls are host calls: the host's branch predictor then knows where the matching return goes, because the code
// behind the host call is the jump table's entry for the guest's return address. x30 therefore changes while recompiled
// code runs, and the way back to C++ is kept in the frame that enterRecompilerCode makes.
constexpr uint32 FRAME_SAVED_REGS = 160; // x19 .. x30 + v8.d[0] .. v15.d[0]
constexpr uint32 FRAME_EXIT = FRAME_SAVED_REGS;
constexpr uint32 FRAME_GPRS = FRAME_EXIT + 16; // x0 .. x17 during the call of a C++ function, see call_imm
constexpr uint32 FRAME_SIZE = FRAME_GPRS + 18 * 8;
static bool returnPairs()
{
	static const bool s_enabled = PerfLog::Tunable("jit_return_pairs", 1) != 0;
	return s_enabled;
}

static const util::Cpu s_cpu;

// jit_lse=0 in tuning.txt: the code for processors without the atomic instructions of ARMv8.1, to test it on others
static bool HasAtomics()
{
	static const bool s_has = s_cpu.isAtomicSupported() && PerfLog::Tunable("jit_lse", 1) != 0;
	return s_has;
}

class AArch64Allocator : public Allocator
{
  private:
#ifdef XBYAK_USE_MMAP_ALLOCATOR
	inline static MmapAllocator s_allocator;
#else
	inline static Allocator s_allocator;
#endif
	inline static std::mutex s_allocatorMutex;
	Allocator* m_allocatorImpl;
	bool m_freeDisabled = false;

  public:
	AArch64Allocator()
		: m_allocatorImpl(reinterpret_cast<Allocator*>(&s_allocator)) {}

	uint32* alloc(size_t size) override
	{
		std::lock_guard lock{s_allocatorMutex};
		return m_allocatorImpl->alloc(size);
	}

	void setFreeDisabled(bool disabled)
	{
		m_freeDisabled = disabled;
	}

	void free(uint32* p) override
	{
		if (m_freeDisabled)
			return;

		std::lock_guard lock{s_allocatorMutex};
		m_allocatorImpl->free(p);
	}

	[[nodiscard]] bool useProtect() const override
	{
		return !m_freeDisabled && m_allocatorImpl->useProtect();
	}
};


// Recompiled functions are packed into one large executable mapping. xbyak's allocator gives every
// function its own page-aligned buffer: all function entries then share the same few L1 instruction
// cache sets and every call lands on another page (iTLB), and each function wastes at least 4 KB.
// Code is generated into a temporary buffer as before and copied here; it only uses PC-relative
// references inside the function and absolute addresses for everything else, so it can move.
// Functions are never freed (the old buffers weren't either). perf/tuning.txt jit_arena=0 disables it.
class JitCodeArena
{
  public:
	static void* Put(const void* code, size_t size)
	{
		static JitCodeArena s_arena;
		return s_arena.put(code, size);
	}

  private:
	static constexpr size_t RESERVE = 512 * 1024 * 1024;
	static constexpr size_t ALIGN = 64;

	JitCodeArena()
	{
		if (PerfLog::Tunable("jit_arena", 1) == 0)
			return;
		void* p = mmap(nullptr, RESERVE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (p == MAP_FAILED)
		{
			ecdLog_log(LogType::Force, "Recompiler: could not map the code arena, using one buffer per function");
			return;
		}
		m_base = (uint8*)p;
	}

	void* put(const void* code, size_t size)
	{
		if (!m_base)
			return nullptr;
		std::lock_guard lock(m_mutex);
		size_t offset = (m_used + ALIGN - 1) & ~(ALIGN - 1);
		if (offset + size > RESERVE)
			return nullptr;
		uint8* dst = m_base + offset;
		memcpy(dst, code, size);
		__builtin___clear_cache((char*)dst, (char*)dst + size);
		m_used = offset + size;
		return dst;
	}

	uint8* m_base = nullptr;
	size_t m_used = 0;
	std::mutex m_mutex;
};

struct UnconditionalJumpInfo
{
	IMLSegment* target;
};

struct ConditionalRegJumpInfo
{
	IMLSegment* target;
	WReg regBool;
	bool mustBeTrue;
	// regBool is cset(cond) and the flags still hold that compare: branch on the flags (b.cond)
	bool useFlags = false;
	Cond cond = Cond::EQ;
	bool isWholeReg{}; // regBool is any value and true if it is not zero, otherwise only its lowest bit counts
};

struct NegativeRegValueJumpInfo
{
	IMLSegment* target;
	WReg regValue;
};

using JumpInfo = std::variant<
	UnconditionalJumpInfo,
	ConditionalRegJumpInfo,
	NegativeRegValueJumpInfo>;

template<std::derived_from<RReg> T>
T gpReg(const IMLReg& imlReg);
template<std::derived_from<VRegSc> T>
T fpReg(const IMLReg& imlReg);

struct AArch64GenContext_t : CodeGenerator
{
	explicit AArch64GenContext_t(Allocator* allocator = nullptr);
	void enterRecompilerCode();
	void leaveRecompilerCode();

	void r_name(IMLInstruction* imlInstruction);
	void name_r(IMLInstruction* imlInstruction);
	bool statePair(const IMLInstruction& first, const IMLInstruction& second);
	bool r_s32(IMLInstruction* imlInstruction);
	bool r_r(IMLInstruction* imlInstruction);
	bool r_r_s32(IMLInstruction* imlInstruction, const IMLInstruction* nextInstruction = nullptr);
	bool r_r_s32_carry(IMLInstruction* imlInstruction);
	bool r_r_r(IMLInstruction* imlInstruction, const IMLInstruction* nextInstruction = nullptr);
	bool r_r_r_carry(IMLInstruction* imlInstruction);
	void compare(IMLInstruction* imlInstruction);
	void compare_s32(IMLInstruction* imlInstruction);
	bool load(IMLInstruction* imlInstruction);
	bool store(IMLInstruction* imlInstruction);
	void reservation_entry(const WReg& eaReg);
	void atomic_cmp_store(IMLInstruction* imlInstruction);
	bool macro(IMLInstruction* imlInstruction);
	void call_imm(IMLInstruction* imlInstruction);
	bool fpr_load(IMLInstruction* imlInstruction);
	bool fpr_store(IMLInstruction* imlInstruction);
	void fpr_r_r(IMLInstruction* imlInstruction);
	void fpr_r_r_r(IMLInstruction* imlInstruction);
	template<typename T>
	void fpr_r_r_r_sized(IMLInstruction* imlInstruction);
	void fpr_r_r_r_r(IMLInstruction* imlInstruction);
	template<typename T>
	void fpr_r_r_r_r_sized(IMLInstruction* imlInstruction);
	void fpr_r(IMLInstruction* imlInstruction);
	void fpr_compare(IMLInstruction* imlInstruction);
	void cjump(IMLInstruction* imlInstruction, IMLSegment* imlSegment);
	void jump(IMLSegment* imlSegment);
	void callThrough(const XReg& target, uint32 guestReturnAddress);
	void poisonDeadRegisters(bool atCall);
	void jumpToFunction(uint32 target, uint32 guestReturnAddress);
	std::vector<EmuCoreDLinks::Site> m_linkSites;
	std::map<uint32, IMLSegment*> m_entrySegments;      // by guest address
	std::map<uint32, uint32> m_returnOffsets;           // guest return address -> code behind the host call
	void conditionalJumpCycleCheck(IMLSegment* imlSegment);

	// operands of the last cmp/fcmp and the code size right after its cset (see compare()/fpr_compare())
	struct
	{
		size_t end = SIZE_MAX;
		uint32 a, b;
		sint32 imm;
		bool isImm;
		bool signedZeroOnly = false; // NZCV came from ands/bics (N,Z,V=0 match cmp #0, but C=0 instead of 1)
	} m_lastCmp;

	static bool nextIsSignedZeroCompare(const IMLInstruction* next, IMLReg regR)
	{
		if (!next || next->type != IMLType::COMPARE_S32)
			return false;
		if (next->op_compare_s32.regA != regR || next->op_compare_s32.immS32 != 0)
			return false;
		const IMLCondition c = next->op_compare_s32.cond;
		return c == IMLCondition::EQ || c == IMLCondition::NEQ || c == IMLCondition::SIGNED_LT || c == IMLCondition::SIGNED_GT;
	}
	struct
	{
		size_t end = SIZE_MAX;
		uint32 a, b;
		bool areSingles;
	} m_lastFprCmp;

	// bool registers produced by cset from the current NZCV (one PPC compare sets up to 3 of them
	// from the same cmp). Cleared when an instruction that may change the flags is emitted
	struct FlagsBool
	{
		uint32 reg;
		Cond cond;
	};
	std::array<FlagsBool, 4> m_flagsBools;
	size_t m_flagsBoolCount = 0;
	void flagsBoolSet(uint32 reg, Cond cond, bool flagsReused)
	{
		if (!flagsReused)
			m_flagsBoolCount = 0;
		flagsBoolForget(reg);
		if (m_flagsBoolCount < m_flagsBools.size())
			m_flagsBools[m_flagsBoolCount++] = {reg, cond};
	}
	void flagsBoolForget(uint32 reg)
	{
		for (size_t i = 0; i < m_flagsBoolCount;)
		{
			if (m_flagsBools[i].reg == reg)
				m_flagsBools[i] = m_flagsBools[--m_flagsBoolCount];
			else
				i++;
		}
	}
	const FlagsBool* flagsBoolFind(uint32 reg) const
	{
		for (size_t i = 0; i < m_flagsBoolCount; i++)
			if (m_flagsBools[i].reg == reg)
				return &m_flagsBools[i];
		return nullptr;
	}
	// after emitting an instruction other than compare/cjump
	void flagsBoolTrackBefore(const IMLInstruction* imlInstruction)
	{
		if (m_flagsBoolCount == 0)
			return;
		switch (imlInstruction->type)
		{
		// emitters that never write NZCV nor call out
		case IMLType::R_NAME:
		case IMLType::NAME_R:
		case IMLType::R_R:
		case IMLType::R_S32:
		case IMLType::R_R_S32:
		case IMLType::LOAD:
		case IMLType::LOAD_INDEXED:
		case IMLType::STORE:
		case IMLType::STORE_INDEXED:
		case IMLType::NO_OP:
		case IMLType::FPR_LOAD:
		case IMLType::FPR_LOAD_INDEXED:
		case IMLType::FPR_R_R:
		case IMLType::FPR_R_R_R:
		case IMLType::FPR_R:
		{
			IMLUsedRegisters used;
			imlInstruction->CheckRegisterUsage(&used);
			used.ForEachWrittenGPR([&](IMLReg r) { flagsBoolForget(r.GetRegID()); });
			return;
		}
		default:
			m_flagsBoolCount = 0;
			return;
		}
	}
	static bool flagBranchEnabled()
	{
		static const bool s_enabled = PerfLog::Tunable("jit_flag_branch", 1) != 0;
		return s_enabled;
	}
	static constexpr size_t MAX_JUMP_INSTR_COUNT = 2;
	// instructions reserved per jump. Functions are first generated with 1 (every conditional jump
	// within reach of a single tbz/cbz, no nop left behind) and regenerated with 2 if one doesn't fit
	size_t m_jumpSlots = MAX_JUMP_INSTR_COUNT;
	std::list<std::pair<size_t, JumpInfo>> jumps;

	// immediate add/sub/cmp in one instruction where an imm12 (optionally << 12) fits, also for
	// negative values (sub/add/cmn of the magnitude). xbyak's *_imm helpers only do positive imm12
	static bool shortImmEnabled()
	{
		static const bool s_enabled = PerfLog::Tunable("jit_short_imm", 1) != 0;
		return s_enabled;
	}
	static bool fitsAddSubImm(uint32 v) { return v < 0x1000 || ((v & 0xfff) == 0 && v < 0x1000000); }
	void emitAddSubImm(const WReg& dst, const WReg& src, uint32 v, bool isSub)
	{
		uint32 sh = v < 0x1000 ? 0 : 12;
		uint32 imm = sh ? (v >> 12) : v;
		if (isSub)
			sub(dst, src, imm, sh);
		else
			add(dst, src, imm, sh);
	}
	void addImm32(const WReg& dst, const WReg& src, sint32 imm, const WReg& tmp)
	{
		uint32 v = (uint32)imm;
		if (shortImmEnabled() && fitsAddSubImm(v))
			emitAddSubImm(dst, src, v, false);
		else if (shortImmEnabled() && imm < 0 && fitsAddSubImm(0u - v))
			emitAddSubImm(dst, src, 0u - v, true);
		else
			add_imm(dst, src, imm, tmp);
	}
	void subImm32(const WReg& dst, const WReg& src, sint32 imm, const WReg& tmp)
	{
		if (imm == std::numeric_limits<sint32>::min())
		{
			sub_imm(dst, src, imm, tmp);
			return;
		}
		addImm32(dst, src, -imm, tmp);
	}
	void cmpImm32(const WReg& a, sint32 imm, const WReg& tmp)
	{
		uint32 v = (uint32)imm;
		if (shortImmEnabled() && fitsAddSubImm(v))
			cmp(a, v < 0x1000 ? v : (v >> 12), v < 0x1000 ? 0 : 12);
		else if (shortImmEnabled() && imm < 0 && fitsAddSubImm(0u - v))
		{
			// cmn a, #k sets the same NZCV as cmp a, #-k for k != 0
			uint32 k = 0u - v;
			cmn(a, k < 0x1000 ? k : (k >> 12), k < 0x1000 ? 0 : 12);
		}
		else
			cmp_imm(a, imm, tmp);
	}
	// 32-bit guest address memReg + offset (+ indexReg) for an access through MEM_BASE_REG
	WReg guestAddress(WReg memReg, sint32 offset, WReg indexReg, bool indexed)
	{
		if (offset == 0 && !indexed)
			return memReg; // no add needed
		if (offset == 0)
		{
			add(TEMP_GPR1.WReg, memReg, indexReg);
			return TEMP_GPR1.WReg;
		}
		addImm32(TEMP_GPR1.WReg, memReg, offset, TEMP_GPR1.WReg);
		if (indexed)
			add(TEMP_GPR1.WReg, TEMP_GPR1.WReg, indexReg);
		return TEMP_GPR1.WReg;
	}

	// Accesses through one guest register, the fields of a structure, share MEM_BASE_REG + register and need no address
	// calculation of their own. The sum is in TEMP_GPR1 or in a register that is free in the whole segment.
	// perf/tuning.txt jit_share_base=0 turns it off.
	static constexpr uint32 NO_BASE = UINT32_MAX;
	struct SharedBase
	{
		uint32 host;			// holds the sum
		uint32 guest = NO_BASE; // host register with the guest address
		size_t since = 0;		// code offset
		uint32 lastUse = 0;
	};
	boost::container::small_vector<SharedBase, 16> m_sharedBases{SharedBase{TEMP_GPR_1_ID}};
	uint32 m_sharedBaseUses = 0;
	const IMLInstruction* m_segmentEnd = nullptr;

	void forgetSharedBases()
	{
		for (SharedBase& base : m_sharedBases)
			base.guest = NO_BASE;
	}

	// The general purpose registers that hold nothing in a segment and that nobody expects anything from behind it
	static std::vector<uint32> findFreeGprs(const std::vector<IMLSegment*>& segments)
	{
		std::vector<uint32> freeGprs(segments.size(), 0);
		static const bool s_enabled = PerfLog::Tunable("jit_free_bases", 1) != 0;
		if (!s_enabled)
			return freeGprs;
		uint32 allocatable = ((1u << IMLArchAArch64::PHYSREG_GPR_CYCLES) - 1) & ~(1u << 18);
		for (const GuestHome& home : guestHomes())
			allocatable &= ~(1u << home.host);
		struct Usage
		{
			uint32 touched, written, liveIn;
		};
		std::vector<Usage> usage(segments.size());
		std::unordered_map<const IMLSegment*, size_t> indexOf;
		for (size_t i = 0; i < segments.size(); i++)
		{
			indexOf.emplace(segments[i], i);
			Usage u{};
			for (const IMLInstruction& inst : segments[i]->imlList)
			{
				IMLUsedRegisters used;
				inst.CheckRegisterUsage(&used);
				const auto bitOf = [](IMLReg reg) { return reg.GetRegID() < IMLArchAArch64::PHYSREG_GPR_COUNT ? 1u << reg.GetRegID() : 0; };
				used.ForEachReadGPR([&](IMLReg reg) { u.liveIn |= bitOf(reg) & ~u.written; });
				used.ForEachWrittenGPR([&](IMLReg reg) { u.written |= bitOf(reg); });
				used.ForEachAccessedGPR([&](IMLReg reg, bool) { u.touched |= bitOf(reg); });
			}
			usage[i] = u;
		}
		const auto liveOut = [&](const IMLSegment* seg) {
			uint32 live = 0;
			for (const IMLSegment* next : {seg->nextSegmentBranchNotTaken, seg->nextSegmentBranchTaken})
			{
				if (next)
					live |= usage[indexOf.at(next)].liveIn;
			}
			return live;
		};
		for (bool isChanged = true; isChanged;)
		{
			isChanged = false;
			for (size_t i = segments.size(); i-- > 0;)
			{
				const uint32 liveIn = usage[i].liveIn | (liveOut(segments[i]) & ~usage[i].written);
				isChanged |= liveIn != usage[i].liveIn;
				usage[i].liveIn = liveIn;
			}
		}
		for (size_t i = 0; i < segments.size(); i++)
			freeGprs[i] = allocatable & ~(usage[i].touched | usage[i].liveIn | liveOut(segments[i]));
		return freeGprs;
	}

	void setFreeGprs(uint32 freeGprs)
	{
		m_sharedBases.resize(1, SharedBase{TEMP_GPR_1_ID});
		for (uint32 reg = 0; freeGprs >> reg; reg++)
		{
			if (freeGprs >> reg & 1)
				m_sharedBases.push_back(SharedBase{reg});
		}
		forgetSharedBases();
	}

	// the register with MEM_BASE_REG + guest address, or none
	SharedBase* findSharedBase(uint32 guest)
	{
		for (SharedBase& base : m_sharedBases)
		{
			if (base.guest == guest)
			{
				base.lastUse = ++m_sharedBaseUses;
				return &base;
			}
		}
		return nullptr;
	}

	SharedBase& makeSharedBase(const IMLInstruction& access)
	{
		SharedBase* base = &m_sharedBases[0];
		if (m_sharedBases.size() > 1 && isBaseUsedAgain(access))
		{
			base = &m_sharedBases[1];
			for (SharedBase& other : m_sharedBases)
			{
				if (&other != &m_sharedBases[0] && (other.guest == NO_BASE ? 0 : other.lastUse) < (base->guest == NO_BASE ? 0 : base->lastUse))
					base = &other;
			}
		}
		const WReg guest = gpReg<WReg>(access.op_storeLoad.registerMem);
		add(XReg(base->host), MEM_BASE_REG, guest, ExtMod::UXTW);
		*base = {base->host, guest.getIdx(), getSize(), ++m_sharedBaseUses};
		return *base;
	}

	static bool isGuestAccess(const IMLInstruction& inst)
	{
		return inst.type == IMLType::LOAD || inst.type == IMLType::STORE || inst.type == IMLType::FPR_LOAD || inst.type == IMLType::FPR_STORE ||
			inst.type == IMLType::LOAD_INDEXED || inst.type == IMLType::STORE_INDEXED || inst.type == IMLType::FPR_LOAD_INDEXED || inst.type == IMLType::FPR_STORE_INDEXED;
	}

	static bool isIndexed(const IMLInstruction& inst)
	{
		return inst.type == IMLType::LOAD_INDEXED || inst.type == IMLType::STORE_INDEXED || inst.type == IMLType::FPR_LOAD_INDEXED || inst.type == IMLType::FPR_STORE_INDEXED;
	}

	static uint32 accessSize(const IMLInstruction& inst)
	{
		if (inst.type == IMLType::FPR_LOAD)
			return inst.op_storeLoad.mode == PPCREC_FPR_LD_MODE_DOUBLE ? 8 : 4;
		if (inst.type == IMLType::FPR_STORE)
			return inst.op_storeLoad.mode == PPCREC_FPR_ST_MODE_DOUBLE ? 8 : 4;
		return inst.op_storeLoad.copyWidth / 8;
	}

	// an access that has to add something to the register, which the instruction itself can do
	static bool canShareBase(const IMLInstruction& inst)
	{
		if (!isGuestAccess(inst) || isIndexed(inst))
			return false;
		const sint32 offset = inst.op_storeLoad.immS32;
		const sint32 size = (sint32)accessSize(inst);
		return offset > 0 && offset % size == 0 && offset / size <= 4095;
	}

	// whether another access that can use the sum comes before the register changes
	bool isBaseUsedAgain(const IMLInstruction& access) const
	{
		const IMLReg base = access.op_storeLoad.registerMem;
		const IMLInstruction* end = std::min(m_segmentEnd, &access + 64);
		for (const IMLInstruction* inst = &access; inst < end; inst++)
		{
			if (inst != &access)
			{
				if (canShareBase(*inst) && inst->op_storeLoad.registerMem == base)
					return true;
				if ((inst->type == IMLType::MACRO && inst->operation != IMLOperation::MACRO_COUNT_CYCLES) || inst->type == IMLType::CALL_IMM || inst->type == IMLType::ATOMIC_CMP_STORE)
					return false;
			}
			IMLUsedRegisters used;
			inst->CheckRegisterUsage(&used);
			if (used.IsWrittenByRegId(base.GetRegID()))
				return false;
		}
		return false;
	}

	// the same for TEMP_GPR1, which other accesses need as well
	bool isBaseWorthSharing(const IMLInstruction& access) const
	{
		if (m_sharedBases.size() > 1)
			return isBaseUsedAgain(access);

		const IMLReg base = access.op_storeLoad.registerMem;
		const IMLInstruction* end = std::min(m_segmentEnd, &access + 16);
		for (const IMLInstruction* inst = &access; inst < end; inst++)
		{
			if (inst != &access)
			{
				if (canShareBase(*inst) && inst->op_storeLoad.registerMem == base)
					return true;
				if (inst->type == IMLType::MACRO || inst->type == IMLType::CALL_IMM || inst->type == IMLType::ATOMIC_CMP_STORE)
					return false;
				if (isGuestAccess(*inst) && inst->op_storeLoad.immS32 != 0)
					return false; // needs TEMP_GPR1 itself
			}
			IMLUsedRegisters used;
			inst->CheckRegisterUsage(&used);
			bool changesBase = false;
			used.ForEachWrittenGPR([&](IMLReg reg) { changesBase |= reg.GetRegID() == base.GetRegID(); });
			if (changesBase)
				return false;
		}
		return false;
	}

	// whether a host instruction may write the general purpose register. Says yes when in doubt
	static bool mayWriteGpr(uint32 code, uint32 reg)
	{
		const uint32 group = code >> 25 & 0xF;
		const bool isTarget = (code & 31) == reg;
		if ((group & 7) == 7) // SIMD and float: only conversions and moves to general purpose registers
			return isTarget && ((code & 0x1F20FC00) == 0x1E200000 || (code & 0x9FE0FC00) == 0x0E003C00 || (code & 0x1F200000) == 0x1E000000);
		if ((group & 5) == 4) // loads and stores
		{
			const uint32 kind = code >> 27 & 7;
			const bool isFloat = code >> 26 & 1;
			if (kind == 7)
			{
				const bool isAtomic = (code & 0x01200C00) == 0x00200000;
				return isTarget && !isFloat && (isAtomic || (code >> 22 & 3) != 0);
			}
			if (kind == 5)
				return !isFloat && (code >> 22 & 1) && (isTarget || (code >> 10 & 31) == reg);
			return true;
		}
		if ((group & 0xE) == 0xA) // branches
			return (code & 0xFC000000) == 0x94000000 || (code & 0xFFFFFC1F) == 0xD63F0000;
		return isTarget;
	}

	void checkSharedBase(const IMLInstruction& inst, size_t codeStart)
	{
		if (std::all_of(m_sharedBases.begin(), m_sharedBases.end(), [](const SharedBase& base) { return base.guest == NO_BASE; }))
			return;
		if ((inst.type == IMLType::MACRO && inst.operation != IMLOperation::MACRO_COUNT_CYCLES) || inst.type == IMLType::CALL_IMM || inst.type == IMLType::ATOMIC_CMP_STORE)
		{
			forgetSharedBases();
			return;
		}
		const uint8* code = getCode<const uint8*>();
		for (SharedBase& base : m_sharedBases)
		{
			for (size_t i = std::max(codeStart, base.since); base.guest != NO_BASE && i < getSize(); i += 4)
			{
				uint32 word;
				memcpy(&word, code + i, 4);
				if (mayWriteGpr(word, base.host) || mayWriteGpr(word, base.guest))
					base.guest = NO_BASE;
			}
		}
	}

	// calls access(address) with the host address of a guest memory access
	template<typename TAccess>
	void accessGuest(const IMLInstruction& inst, TAccess&& access)
	{
		static const bool s_share = PerfLog::Tunable("jit_share_base", 1) != 0;
		const WReg base = gpReg<WReg>(inst.op_storeLoad.registerMem);
		const sint32 offset = inst.op_storeLoad.immS32;
		if (s_share && canShareBase(inst))
		{
			const SharedBase* shared = findSharedBase(base.getIdx());
			if (!shared && isBaseWorthSharing(inst))
				shared = &makeSharedBase(inst);
			if (shared)
			{
				access(AdrUimm(XReg(shared->host), offset));
				return;
			}
		}
		const bool indexed = isIndexed(inst);
		const WReg index = indexed ? gpReg<WReg>(inst.op_storeLoad.registerMem2) : base;
		access(AdrExt(MEM_BASE_REG, guestAddress(base, offset, index, indexed), ExtMod::UXTW));
	}

	// regR = the bits of regA, then a run of condition bits. In the state every bit is a byte of its own, 0 or 1. The
	// multiplication brings eight (or four) of them side by side to the top of the register.
	void appendCRBits(const WReg& regR, const WReg* regA, uint32 firstAndCount)
	{
		const uint32 first = firstAndCount & 0xff, end = first + (firstAndCount >> 8);
		static_assert(offsetof(PPCInterpreter_t, cr) % 8 == 0);
		mov(TEMP_GPR1.XReg, 0x8040201008040201ull);
		const XReg result = XReg(regR.getIdx());
		bool hasBits = regA != nullptr;
		XReg soFar = regA ? XReg(regA->getIdx()) : result;
		for (uint32 pos = first; pos < end;)
		{
			const uint32 count = pos % 8 == 0 && end - pos >= 8 ? 8 : 4;
			if (count == 8)
				ldr(TEMP_GPR2.XReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, cr) + pos));
			else
				ldr(TEMP_GPR2.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, cr) + pos));
			mul(TEMP_GPR2.XReg, TEMP_GPR2.XReg, TEMP_GPR1.XReg);
			if (hasBits)
				extr(result, soFar, TEMP_GPR2.XReg, 64 - count);
			else
				lsr(result, TEMP_GPR2.XReg, 64 - count);
			hasBits = true;
			soFar = result;
			pos += count;
		}
	}

	// the segment whose code comes behind the current one
	const IMLSegment* m_followingSegment = nullptr;
	void jumpToSegment(IMLSegment* target)
	{
		if (target != m_followingSegment)
			prepareJump(UnconditionalJumpInfo{.target = target});
	}

	// two neighbouring words of the guest memory with one access, see IMLOptimizer_PairGuestAccesses
	bool guestPair(const IMLInstruction& first, const IMLInstruction& second)
	{
		if (!IMLOptimizer_CanPairGuestAccesses(first, second))
			return false;
		const bool inOrder = first.op_storeLoad.immS32 < second.op_storeLoad.immS32;
		const auto& low = inOrder ? first.op_storeLoad : second.op_storeLoad;
		const auto& high = inOrder ? second.op_storeLoad : first.op_storeLoad;
		const WReg base = gpReg<WReg>(low.registerMem);
		const SharedBase* shared = findSharedBase(base.getIdx());
		if (!shared)
			shared = &makeSharedBase(second); // what comes behind the pair decides where it goes
		const bool swap = low.flags2.swapEndian;
		const AdrImm adr(XReg(shared->host), low.immS32);
		if (first.type == IMLType::LOAD)
		{
			const WReg lowReg = gpReg<WReg>(low.registerData), highReg = gpReg<WReg>(high.registerData);
			ldp(lowReg, highReg, adr);
			if (swap)
			{
				rev(lowReg, lowReg);
				rev(highReg, highReg);
			}
		}
		else if (first.type == IMLType::STORE)
		{
			const WReg lowReg = gpReg<WReg>(low.registerData), highReg = gpReg<WReg>(high.registerData);
			if (swap)
			{
				// the upper half of a register is always zero
				orr(TEMP_GPR2.XReg, XReg(highReg.getIdx()), XReg(lowReg.getIdx()), ShMod::LSL, 32);
				rev(TEMP_GPR2.XReg, TEMP_GPR2.XReg);
				stur(TEMP_GPR2.XReg, adr);
			}
			else
				stp(lowReg, highReg, adr);
		}
		else
		{
			const uint32 lowIndex = fpReg<SReg>(low.registerData).getIdx(), highIndex = fpReg<SReg>(high.registerData).getIdx(), temp = TEMP_FPR.SReg.getIdx();
			const bool isLoad = first.type == IMLType::FPR_LOAD;
			const bool isDouble = low.mode == (isLoad ? (uint8)PPCREC_FPR_LD_MODE_DOUBLE : (uint8)PPCREC_FPR_ST_MODE_DOUBLE);
			if (isLoad && isDouble)
			{
				ldp(DReg(lowIndex), DReg(highIndex), adr);
				rev64(VReg8B(lowIndex), VReg8B(lowIndex));
				rev64(VReg8B(highIndex), VReg8B(highIndex));
			}
			else if (isLoad)
			{
				ldp(SReg(lowIndex), SReg(highIndex), adr);
				if (swap)
				{
					rev32(VReg8B(lowIndex), VReg8B(lowIndex));
					rev32(VReg8B(highIndex), VReg8B(highIndex));
				}
			}
			else if (isDouble)
			{
				zip1(VReg2D(temp), VReg2D(lowIndex), VReg2D(highIndex));
				rev64(VReg16B(temp), VReg16B(temp));
				stur(QReg(temp), adr);
			}
			else if (swap)
			{
				zip1(VReg2S(temp), VReg2S(lowIndex), VReg2S(highIndex));
				rev32(VReg8B(temp), VReg8B(temp));
				stur(DReg(temp), adr);
			}
			else
				stp(SReg(lowIndex), SReg(highIndex), adr);
		}
		return true;
	}

	// between the homes of the guest registers and PPCInterpreter_t
	void moveHomes(bool toMemory)
	{
		const std::vector<GuestHome>& homes = guestHomes();
		for (size_t i = 0; i < homes.size(); i++)
		{
			const WReg reg(homes[i].host);
			if (i + 1 < homes.size() && homes[i + 1].offset == homes[i].offset + 4 && homes[i].offset <= 252)
			{
				const WReg next(homes[i + 1].host);
				const AdrImm adr(HCPU_REG, homes[i].offset);
				if (toMemory)
					stp(reg, next, adr);
				else
					ldp(reg, next, adr);
				i++;
			}
			else if (toMemory)
				str(reg, AdrUimm(HCPU_REG, homes[i].offset));
			else
				ldr(reg, AdrUimm(HCPU_REG, homes[i].offset));
		}
	}

	// Whether the branch at the end of the segment can use the flags of this compare, with nothing in between that needs
	// its result or changes the flags. Then the result need not exist in a register.
	// If neverWritten is given, that register also has to keep its value until the branch.
	bool isResultInFlagsEnough(const IMLInstruction& compare, IMLReg result, IMLReg neverWritten = IMLREG_INVALID) const
	{
		static const bool s_enabled = PerfLog::Tunable("jit_branch_compares", 1) != 0;
		if (!s_enabled || !flagBranchEnabled() || !flagsBoolFind(result.GetRegID()))
			return false;
		for (const IMLInstruction* inst = &compare + 1; inst < m_segmentEnd; inst++)
		{
			if (inst->type == IMLType::CONDITIONAL_JUMP)
				return inst->op_conditional_jump.registerBool.GetRegID() == result.GetRegID();
			if (inst->type != IMLType::R_NAME && inst->type != IMLType::NAME_R && inst->type != IMLType::NO_OP && inst->type != IMLType::LOAD && inst->type != IMLType::STORE &&
				inst->type != IMLType::FPR_LOAD && !(inst->type == IMLType::R_R && inst->operation == IMLOperation::OP_ASSIGN))
				return false;
			IMLUsedRegisters used;
			inst->CheckRegisterUsage(&used);
			bool usesResult = false;
			used.ForEachAccessedGPR([&](IMLReg reg, bool) { usesResult |= reg.GetRegID() == result.GetRegID(); });
			if (usesResult || (neverWritten.IsValid() && used.IsWrittenByRegId(neverWritten.GetRegID())))
				return false;
		}
		return false;
	}

	// a compare with zero that the branch at the end of the segment does by itself
	struct ZeroTest
	{
		uint32 reg = UINT32_MAX;
		bool isTrueIfZero = false;
	};
	ZeroTest m_zeroTest;

	void prepareJump(JumpInfo&& jumpInfo)
	{
		jumps.emplace_back(getSize(), jumpInfo);
		for (size_t i = 0; i < m_jumpSlots; ++i)
			nop();
	}

	// cold code emitted after the main code
	std::vector<std::function<void()>> m_coldCode;
	size_t m_coldCodeFirstUse = 0; // code offset of the first branch into the pending cold code

	void addColdCode(std::function<void()>&& code)
	{
		if (m_coldCode.empty())
			m_coldCodeFirstUse = getSize();
		m_coldCode.emplace_back(std::move(code));
	}

	// cold code is entered by b.cond (+/-1MB). Functions can generate more than that (Ninja Gaiden 3: Razor's Edge), so
	// pending cold code is emitted between segments, behind a branch, before the first branch into it gets out of reach
	void flushColdCodeIfFar()
	{
		if (m_coldCode.empty() || getSize() - m_coldCodeFirstUse < 0x40000)
			return;
		Label skipColdCode;
		b(skipColdCode);
		for (auto& code : m_coldCode)
			code();
		m_coldCode.clear();
		L(skipColdCode);
	}

	std::map<IMLSegment*, size_t> segmentStarts;
	void storeSegmentStart(IMLSegment* imlSegment)
	{
		segmentStarts[imlSegment] = getSize();
		m_lastCmp.end = SIZE_MAX; // a segment can be entered by a jump: flags are unknown there
		m_lastFprCmp.end = SIZE_MAX;
		m_flagsBoolCount = 0;
		m_zeroTest = {};
		forgetSharedBases();
	}

	bool processAllJumps()
	{
		for (auto jump : jumps)
		{
			auto jumpStart = jump.first;
			auto jumpInfo = jump.second;
			bool success = std::visit(
				[&, this](const auto& jump) {
					setSize(jumpStart);
					sint64 targetAddress = segmentStarts.at(jump.target);
					sint64 addressOffset = targetAddress - jumpStart;
					return handleJump(addressOffset, jump);
				},
				jumpInfo);
			if (!success)
			{
				return false;
			}
		}
		return true;
	}

	bool handleJump(sint64 addressOffset, const UnconditionalJumpInfo& jump)
	{
		// in +/-128MB
		if (-0x8000000 <= addressOffset && addressOffset <= 0x7ffffff)
		{
			b(addressOffset);
			return true;
		}

		ecd_assert_suspicious();

		return false;
	}

	bool handleJump(sint64 addressOffset, const ConditionalRegJumpInfo& jump)
	{
		bool mustBeTrue = jump.mustBeTrue;
		if (jump.useFlags)
		{
			Cond cond = mustBeTrue ? jump.cond : static_cast<Cond>(jump.cond ^ 1);
			// in +/-1MB
			if (-0x100000 <= addressOffset && addressOffset <= 0xfffff)
			{
				b(cond, addressOffset);
				return true;
			}
			if (m_jumpSlots < 2)
				return false;
			Label skipJump;
			b(static_cast<Cond>(cond ^ 1), skipJump);
			addressOffset -= 4;
			if (-0x8000000 <= addressOffset && addressOffset <= 0x7ffffff)
			{
				b(addressOffset);
				L(skipJump);
				return true;
			}
			ecd_assert_suspicious();
			return false;
		}

		// in +/-32KB
		if (!jump.isWholeReg && -0x8000 <= addressOffset && addressOffset <= 0x7fff)
		{
			if (mustBeTrue)
				tbnz(jump.regBool, 0, addressOffset);
			else
				tbz(jump.regBool, 0, addressOffset);
			return true;
		}

		// in +/-1MB
		if (-0x100000 <= addressOffset && addressOffset <= 0xfffff)
		{
			if (mustBeTrue)
				cbnz(jump.regBool, addressOffset);
			else
				cbz(jump.regBool, addressOffset);
			return true;
		}

		if (m_jumpSlots < 2)
			return false;
		Label skipJump;
		if (mustBeTrue)
			cbz(jump.regBool, skipJump);
		else
			cbnz(jump.regBool, skipJump);
		addressOffset -= 4;

		// in +/-128MB
		if (-0x8000000 <= addressOffset && addressOffset <= 0x7ffffff)
		{
			b(addressOffset);
			L(skipJump);
			return true;
		}

		ecd_assert_suspicious();

		return false;
	}

	bool handleJump(sint64 addressOffset, const NegativeRegValueJumpInfo& jump)
	{
		// in +/-32KB
		if (-0x8000 <= addressOffset && addressOffset <= 0x7fff)
		{
			tbnz(jump.regValue, 31, addressOffset);
			return true;
		}
		if (m_jumpSlots < 2)
			return false;

		// in +/-1MB
		if (-0x100000 <= addressOffset && addressOffset <= 0xfffff)
		{
			tst(jump.regValue, 0x80000000);
			addressOffset -= 4;
			bne(addressOffset);
			return true;
		}

		Label skipJump;
		tbz(jump.regValue, 31, skipJump);
		addressOffset -= 4;

		// in +/-128MB
		if (-0x8000000 <= addressOffset && addressOffset <= 0x7ffffff)
		{
			b(addressOffset);
			L(skipJump);
			return true;
		}

		ecd_assert_suspicious();

		return false;
	}
};

template<std::derived_from<VRegSc> T>
T fpReg(const IMLReg& imlReg)
{
	ecd_assert_debug(imlReg.GetBaseFormat() == IMLRegFormat::F64);
	auto regId = imlReg.GetRegID();
	ecd_assert_debug(regId >= IMLArchAArch64::PHYSREG_FPR_BASE && regId < IMLArchAArch64::PHYSREG_FPR_BASE + IMLArchAArch64::PHYSREG_FPR_COUNT);
	return T(regId - IMLArchAArch64::PHYSREG_FPR_BASE);
}

// see IMLSinglePrecision.cpp
static bool isSingle(const IMLReg& imlReg)
{
	return imlReg.GetRegFormat() == IMLRegFormat::F32;
}

template<std::derived_from<RReg> T>
T gpReg(const IMLReg& imlReg)
{
	auto regFormat = imlReg.GetRegFormat();
	if (std::is_same_v<T, WReg>)
		ecd_assert_debug(regFormat == IMLRegFormat::I32);
	else if (std::is_same_v<T, XReg>)
		ecd_assert_debug(regFormat == IMLRegFormat::I64);
	else
		ecd_assert_unimplemented();

	auto regId = imlReg.GetRegID();
	ecd_assert_debug(regId >= IMLArchAArch64::PHYSREG_GPR_BASE && regId < IMLArchAArch64::PHYSREG_GPR_BASE + IMLArchAArch64::PHYSREG_GPR_COUNT);
	return T(regId - IMLArchAArch64::PHYSREG_GPR_BASE);
}

template<std::derived_from<VRegSc> To, std::derived_from<VRegSc> From>
To aliasAs(const From& reg)
{
	return To(reg.getIdx());
}

template<std::derived_from<RReg> To, std::derived_from<RReg> From>
To aliasAs(const From& reg)
{
	return To(reg.getIdx());
}

AArch64GenContext_t::AArch64GenContext_t(Allocator* allocator)
	: CodeGenerator(DEFAULT_MAX_CODE_SIZE, AutoGrow, allocator)
{
}

constexpr uint64 ones(uint32 size)
{
	return (size == 64) ? 0xffffffffffffffff : ((uint64)1 << size) - 1;
}

constexpr bool isAdrImmValidFPR(sint32 imm, uint32 bits)
{
	uint32 times = bits / 8;
	uint32 sh = std::countr_zero(times);
	return (0 <= imm && imm <= 4095 * times) && ((uint64)imm & ones(sh)) == 0;
}

constexpr bool isAdrImmValidGPR(sint32 imm, uint32 bits = 32)
{
	uint32 size = std::countr_zero(bits / 8u);
	sint32 times = 1 << size;
	return (0 <= imm && imm <= 4095 * times) && ((uint64)imm & ones(size)) == 0;
}

constexpr bool isAdrImmRangeValid(sint32 rangeStart, sint32 rangeOffset, sint32 bits, std::invocable<sint32, uint32> auto check)
{
	for (sint32 i = rangeStart; i <= rangeStart + rangeOffset; i += bits / 8)
		if (!check(i, bits))
			return false;
	return true;
}

constexpr bool isAdrImmRangeValidGPR(sint32 rangeStart, sint32 rangeOffset, sint32 bits = 32)
{
	return isAdrImmRangeValid(rangeStart, rangeOffset, bits, isAdrImmValidGPR);
}

constexpr bool isAdrImmRangeValidFpr(sint32 rangeStart, sint32 rangeOffset, sint32 bits)
{
	return isAdrImmRangeValid(rangeStart, rangeOffset, bits, isAdrImmValidFPR);
}

// Verify that all of the offsets for the PPCInterpreter_t members that we use in r_name/name_r have a valid imm value for AdrUimm
static_assert(isAdrImmRangeValidGPR(offsetof(PPCInterpreter_t, gpr), sizeof(uint32) * 31));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, spr.LR)));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, spr.CTR)));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, spr.XER)));
static_assert(isAdrImmRangeValidGPR(offsetof(PPCInterpreter_t, spr.UGQR), sizeof(PPCInterpreter_t::spr.UGQR[0]) * (SPR_UGQR7 - SPR_UGQR0)));
static_assert(isAdrImmRangeValidGPR(offsetof(PPCInterpreter_t, temporaryGPR_reg), sizeof(uint32) * 3));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, xer_ca), 8));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, xer_so), 8));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, xer_ov), 8));
static_assert(isAdrImmRangeValidGPR(offsetof(PPCInterpreter_t, cr), PPCREC_NAME_CR_LAST - PPCREC_NAME_CR, 8));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, reservedMemAddr)));
static_assert(isAdrImmValidGPR(offsetof(PPCInterpreter_t, reservedMemValue)));
static_assert(isAdrImmRangeValidFpr(offsetof(PPCInterpreter_t, fpr), sizeof(FPR_t) * 63, 64));
static_assert(isAdrImmRangeValidFpr(offsetof(PPCInterpreter_t, recompilerSingles), sizeof(float) * 71, 32));
static_assert(isAdrImmRangeValidFpr(offsetof(PPCInterpreter_t, temporaryFPR), sizeof(FPR_t) * 7, 128));

void AArch64GenContext_t::r_name(IMLInstruction* imlInstruction)
{
	uint32 name = imlInstruction->op_r_name.name;

	if (imlInstruction->op_r_name.regR.GetBaseFormat() == IMLRegFormat::I64)
	{
		XReg regRXReg = gpReg<XReg>(imlInstruction->op_r_name.regR);
		WReg regR = aliasAs<WReg>(regRXReg);
		if (name >= PPCREC_NAME_R0 && name < PPCREC_NAME_R0 + 32)
		{
			ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, gpr) + sizeof(uint32) * (name - PPCREC_NAME_R0)));
		}
		else if (name >= PPCREC_NAME_SPR0 && name < PPCREC_NAME_SPR0 + 1024)
		{
			uint32 sprIndex = (name - PPCREC_NAME_SPR0);
			if (sprIndex == SPR_LR)
				ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.LR)));
			else if (sprIndex == SPR_CTR)
				ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.CTR)));
			else if (sprIndex == SPR_XER)
				ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.XER)));
			else if (sprIndex == SPR_UPIR)
				ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.UPIR)));
			else if (sprIndex >= SPR_UGQR0 && sprIndex <= SPR_UGQR7)
				ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.UGQR) + sizeof(PPCInterpreter_t::spr.UGQR[0]) * (sprIndex - SPR_UGQR0)));
			else
				ecd_assert_suspicious();
		}
		else if (name >= PPCREC_NAME_TEMPORARY && name < PPCREC_NAME_TEMPORARY + 4)
		{
			ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, temporaryGPR_reg) + sizeof(uint32) * (name - PPCREC_NAME_TEMPORARY)));
		}
		else if (name == PPCREC_NAME_XER_CA)
		{
			ldrb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, xer_ca)));
		}
		else if (name == PPCREC_NAME_XER_SO)
		{
			ldrb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, xer_so)));
		}
		else if (name == PPCREC_NAME_XER_OV)
		{
			ldrb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, xer_ov)));
		}
		else if (name >= PPCREC_NAME_CR && name <= PPCREC_NAME_CR_LAST)
		{
			ldrb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, cr) + (name - PPCREC_NAME_CR)));
		}
		else if (name == PPCREC_NAME_CPU_MEMRES_EA)
		{
			ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservedMemAddr)));
		}
		else if (name == PPCREC_NAME_CPU_MEMRES_VAL)
		{
			ldr(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservedMemValue)));
		}
		else
		{
			ecd_assert_suspicious();
		}
	}
	else if (imlInstruction->op_r_name.regR.GetBaseFormat() == IMLRegFormat::F64)
	{
		auto imlRegR = imlInstruction->op_r_name.regR;

		if (name >= PPCREC_NAME_FPR_HALF && name < (PPCREC_NAME_FPR_HALF + 64))
		{
			uint32 regIndex = (name - PPCREC_NAME_FPR_HALF) / 2;
			uint32 pairIndex = (name - PPCREC_NAME_FPR_HALF) % 2;
			uint32 offset = offsetof(PPCInterpreter_t, fpr) + sizeof(FPR_t) * regIndex + (pairIndex ? sizeof(double) : 0);
			ldr(fpReg<DReg>(imlRegR), AdrUimm(HCPU_REG, offset));
		}
		else if (name >= PPCREC_NAME_TEMPORARY_FPR0 && name < (PPCREC_NAME_TEMPORARY_FPR0 + 8))
		{
			ldr(fpReg<QReg>(imlRegR), AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, temporaryFPR) + sizeof(FPR_t) * (name - PPCREC_NAME_TEMPORARY_FPR0)));
		}
		else if (name >= PPCREC_NAME_FPR_SINGLE && name < PPCREC_NAME_FPR_SINGLE + 72)
		{
			ldr(fpReg<SReg>(imlRegR), AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, recompilerSingles) + sizeof(float) * (name - PPCREC_NAME_FPR_SINGLE)));
		}
		else
		{
			ecd_assert_suspicious();
		}
	}
	else
	{
		ecd_assert_suspicious();
	}
}

void AArch64GenContext_t::name_r(IMLInstruction* imlInstruction)
{
	uint32 name = imlInstruction->op_r_name.name;

	if (imlInstruction->op_r_name.regR.GetBaseFormat() == IMLRegFormat::I64)
	{
		XReg regRXReg = gpReg<XReg>(imlInstruction->op_r_name.regR);
		WReg regR = aliasAs<WReg>(regRXReg);
		if (name >= PPCREC_NAME_R0 && name < PPCREC_NAME_R0 + 32)
		{
			str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, gpr) + sizeof(uint32) * (name - PPCREC_NAME_R0)));
		}
		else if (name >= PPCREC_NAME_SPR0 && name < PPCREC_NAME_SPR0 + 1024)
		{
			uint32 sprIndex = (name - PPCREC_NAME_SPR0);
			if (sprIndex == SPR_LR)
				str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.LR)));
			else if (sprIndex == SPR_CTR)
				str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.CTR)));
			else if (sprIndex == SPR_XER)
				str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.XER)));
			else if (sprIndex >= SPR_UGQR0 && sprIndex <= SPR_UGQR7)
				str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.UGQR) + sizeof(PPCInterpreter_t::spr.UGQR[0]) * (sprIndex - SPR_UGQR0)));
			else
				ecd_assert_suspicious();
		}
		else if (name >= PPCREC_NAME_TEMPORARY && name < PPCREC_NAME_TEMPORARY + 4)
		{
			str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, temporaryGPR_reg) + sizeof(uint32) * (name - PPCREC_NAME_TEMPORARY)));
		}
		else if (name == PPCREC_NAME_XER_CA)
		{
			strb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, xer_ca)));
		}
		else if (name == PPCREC_NAME_XER_SO)
		{
			strb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, xer_so)));
		}
		else if (name == PPCREC_NAME_XER_OV)
		{
			strb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, xer_ov)));
		}
		else if (name >= PPCREC_NAME_CR && name <= PPCREC_NAME_CR_LAST)
		{
			strb(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, cr) + (name - PPCREC_NAME_CR)));
		}
		else if (name == PPCREC_NAME_CPU_MEMRES_EA)
		{
			str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservedMemAddr)));
		}
		else if (name == PPCREC_NAME_CPU_MEMRES_VAL)
		{
			str(regR, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservedMemValue)));
		}
		else
		{
			ecd_assert_suspicious();
		}
	}
	else if (imlInstruction->op_r_name.regR.GetBaseFormat() == IMLRegFormat::F64)
	{
		auto imlRegR = imlInstruction->op_r_name.regR;
		if (name >= PPCREC_NAME_FPR_HALF && name < (PPCREC_NAME_FPR_HALF + 64))
		{
			uint32 regIndex = (name - PPCREC_NAME_FPR_HALF) / 2;
			uint32 pairIndex = (name - PPCREC_NAME_FPR_HALF) % 2;
			sint32 offset = offsetof(PPCInterpreter_t, fpr) + sizeof(FPR_t) * regIndex + pairIndex * sizeof(double);
			str(fpReg<DReg>(imlRegR), AdrUimm(HCPU_REG, offset));
		}
		else if (name >= PPCREC_NAME_TEMPORARY_FPR0 && name < (PPCREC_NAME_TEMPORARY_FPR0 + 8))
		{
			str(fpReg<QReg>(imlRegR), AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, temporaryFPR) + sizeof(FPR_t) * (name - PPCREC_NAME_TEMPORARY_FPR0)));
		}
		else if (name >= PPCREC_NAME_FPR_SINGLE && name < PPCREC_NAME_FPR_SINGLE + 72)
		{
			str(fpReg<SReg>(imlRegR), AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, recompilerSingles) + sizeof(float) * (name - PPCREC_NAME_FPR_SINGLE)));
		}
		else
		{
			ecd_assert_suspicious();
		}
	}
	else
	{
		ecd_assert_suspicious();
	}
}

// place and size of a register in the guest state, if LDP and STP can do something with it
static bool statePlace(IMLName name, uint32& offset, uint32& size)
{
	if (name >= PPCREC_NAME_R0 && name < PPCREC_NAME_R0 + 32)
	{
		size = sizeof(uint32);
		offset = offsetof(PPCInterpreter_t, gpr) + size * (name - PPCREC_NAME_R0);
		return true;
	}
	if (name >= PPCREC_NAME_FPR_HALF && name < PPCREC_NAME_FPR_HALF + 64)
	{
		size = sizeof(double);
		offset = offsetof(PPCInterpreter_t, fpr) + size * (name - PPCREC_NAME_FPR_HALF);
		return true;
	}
	return false;
}

bool PPCRecompilerAArch64_canPair(IMLName a, IMLName b)
{
	uint32 offsetA, offsetB, sizeA, sizeB;
	if (!statePlace(a, offsetA, sizeA) || !statePlace(b, offsetB, sizeB) || sizeA != sizeB)
		return false;
	const uint32 low = std::min(offsetA, offsetB), high = std::max(offsetA, offsetB);
	return high - low == sizeA && low % sizeA == 0 && low / sizeA <= 63;
}

// both registers of two IML instructions in a row, if they are neighbours
bool AArch64GenContext_t::statePair(const IMLInstruction& first, const IMLInstruction& second)
{
	const bool isLoad = first.type == IMLType::R_NAME;
	if (second.type != first.type || !PPCRecompilerAArch64_canPair(first.op_r_name.name, second.op_r_name.name))
		return false;
	const bool inOrder = first.op_r_name.name < second.op_r_name.name;
	const auto& low = inOrder ? first.op_r_name : second.op_r_name;
	const auto& high = inOrder ? second.op_r_name : first.op_r_name;
	if (isLoad && low.regR == high.regR)
		return false;
	uint32 offset, size;
	statePlace(low.name, offset, size);
	const AdrImm adr(HCPU_REG, (sint32)offset);
	if (low.regR.GetBaseFormat() == IMLRegFormat::F64)
	{
		if (isLoad)
			ldp(fpReg<DReg>(low.regR), fpReg<DReg>(high.regR), adr);
		else
			stp(fpReg<DReg>(low.regR), fpReg<DReg>(high.regR), adr);
		return true;
	}
	const WReg lowReg = aliasAs<WReg>(gpReg<XReg>(low.regR)), highReg = aliasAs<WReg>(gpReg<XReg>(high.regR));
	if (isLoad)
		ldp(lowReg, highReg, adr);
	else
		stp(lowReg, highReg, adr);
	return true;
}

bool AArch64GenContext_t::r_r(IMLInstruction* imlInstruction)
{
	WReg regR = gpReg<WReg>(imlInstruction->op_r_r.regR);
	WReg regA = gpReg<WReg>(imlInstruction->op_r_r.regA);

	if (imlInstruction->operation == IMLOperation::OP_ASSIGN)
	{
		if (regR.getIdx() != regA.getIdx())
			mov(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_ENDIAN_SWAP)
	{
		rev(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_ASSIGN_S8_TO_S32)
	{
		sxtb(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_ASSIGN_S16_TO_S32)
	{
		sxth(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_NOT)
	{
		mvn(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_NEG)
	{
		neg(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_CNTLZW)
	{
		clz(regR, regA);
	}
	else
	{
		ecdLog_log(LogType::Recompiler, "PPCRecompilerAArch64Gen_imlInstruction_r_r(): Unsupported operation {:x}", static_cast<uint32>(imlInstruction->operation));
		return false;
	}
	return true;
}

bool AArch64GenContext_t::r_s32(IMLInstruction* imlInstruction)
{
	sint32 imm32 = imlInstruction->op_r_immS32.immS32;
	WReg reg = gpReg<WReg>(imlInstruction->op_r_immS32.regR);

	if (imlInstruction->operation == IMLOperation::OP_ASSIGN)
	{
		mov(reg, imm32);
	}
	else if (imlInstruction->operation == IMLOperation::OP_READ_CR_BITS)
	{
		appendCRBits(reg, nullptr, (uint32)imm32);
	}
	else if (imlInstruction->operation == IMLOperation::OP_LEFT_ROTATE)
	{
		ror(reg, reg, 32 - (imm32 & 0x1f));
	}
	else
	{
		ecdLog_log(LogType::Recompiler, "PPCRecompilerAArch64Gen_imlInstruction_r_s32(): Unsupported operation {:x}", static_cast<uint32>(imlInstruction->operation));
		return false;
	}
	return true;
}

bool AArch64GenContext_t::r_r_s32(IMLInstruction* imlInstruction, const IMLInstruction* nextInstruction)
{
	WReg regR = gpReg<WReg>(imlInstruction->op_r_r_s32.regR);
	WReg regA = gpReg<WReg>(imlInstruction->op_r_r_s32.regA);
	sint32 immS32 = imlInstruction->op_r_r_s32.immS32;

	static const bool s_jitBitImm = PerfLog::Tunable("jit_bit_imm", 1) != 0;
	static const bool s_jitAndsFlags = PerfLog::Tunable("jit_ands_flags", 1) != 0;
	if (imlInstruction->operation == IMLOperation::OP_ADD)
	{
		addImm32(regR, regA, immS32, TEMP_GPR1.WReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SUB)
	{
		subImm32(regR, regA, immS32, TEMP_GPR1.WReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_AND)
	{
		if (s_jitBitImm)
		{
			if (immS32 == 0)
				mov(regR, 0); // not wzr: this mov would take register 31 for the stack pointer
			else if (immS32 == -1)
			{
				if (regR.getIdx() != regA.getIdx())
					mov(regR, regA);
			}
			else if (s_jitAndsFlags && nextIsSignedZeroCompare(nextInstruction, imlInstruction->op_r_r_s32.regR))
			{
				ands_imm(regR, regA, (uint32)immS32, TEMP_GPR1.WReg);
				m_flagsBoolCount = 0;
				m_lastCmp = {getSize(), regR.getIdx(), 0, 0, true, true};
			}
			else
				and_imm(regR, regA, (uint32)immS32, TEMP_GPR1.WReg);
		}
		else
		{
			mov(TEMP_GPR1.WReg, immS32);
			and_(regR, regA, TEMP_GPR1.WReg);
		}
	}
	else if (imlInstruction->operation == IMLOperation::OP_OR)
	{
		if (s_jitBitImm)
		{
			if (immS32 == 0)
			{
				if (regR.getIdx() != regA.getIdx())
					mov(regR, regA);
			}
			else if (immS32 == -1)
				mov(regR, -1);
			else
				orr_imm(regR, regA, (uint32)immS32, TEMP_GPR1.WReg);
		}
		else
		{
			mov(TEMP_GPR1.WReg, immS32);
			orr(regR, regA, TEMP_GPR1.WReg);
		}
	}
	else if (imlInstruction->operation == IMLOperation::OP_XOR)
	{
		if (s_jitBitImm)
		{
			if (immS32 == 0)
			{
				if (regR.getIdx() != regA.getIdx())
					mov(regR, regA);
			}
			else if (immS32 == -1)
				mvn(regR, regA);
			else
				eor_imm(regR, regA, (uint32)immS32, TEMP_GPR1.WReg);
		}
		else
		{
			mov(TEMP_GPR1.WReg, immS32);
			eor(regR, regA, TEMP_GPR1.WReg);
		}
	}
	else if (imlInstruction->operation == IMLOperation::OP_MULTIPLY_SIGNED)
	{
		if (s_jitBitImm && immS32 == 0)
			mov(regR, 0); // not wzr: this mov would take register 31 for the stack pointer
		else if (s_jitBitImm && immS32 == 1)
		{
			if (regR.getIdx() != regA.getIdx())
				mov(regR, regA);
		}
		else if (s_jitBitImm && immS32 == -1)
			neg(regR, regA);
		else if (s_jitBitImm && immS32 > 1 && (((uint32)immS32 & ((uint32)immS32 - 1)) == 0))
			lsl(regR, regA, std::countr_zero((uint32)immS32));
		else
		{
			mov(TEMP_GPR1.WReg, immS32);
			mul(regR, regA, TEMP_GPR1.WReg);
		}
	}
	else if (imlInstruction->operation == IMLOperation::OP_LEFT_SHIFT)
	{
		lsl(regR, regA, (uint32)immS32 & 0x1f);
	}
	else if (imlInstruction->operation == IMLOperation::OP_RIGHT_SHIFT_U)
	{
		lsr(regR, regA, (uint32)immS32 & 0x1f);
	}
	else if (imlInstruction->operation == IMLOperation::OP_RIGHT_SHIFT_S)
	{
		asr(regR, regA, (uint32)immS32 & 0x1f);
	}
	else if (imlInstruction->operation == IMLOperation::OP_LEFT_ROTATE)
	{
		ror(regR, regA, 32 - ((uint32)immS32 & 0x1f));
	}
	else if (imlInstruction->operation == IMLOperation::OP_UBFX)
	{
		ubfx(regR, regA, (uint32)immS32 & 0x1f, ((uint32)immS32 >> 8) & 0x3f);
	}
	else if (imlInstruction->operation == IMLOperation::OP_UBFIZ)
	{
		ubfiz(regR, regA, (uint32)immS32 & 0x1f, ((uint32)immS32 >> 8) & 0x3f);
	}
	else if (imlInstruction->operation == IMLOperation::OP_APPEND_CR_BITS)
	{
		appendCRBits(regR, &regA, (uint32)immS32);
	}
	else
	{
		ecdLog_log(LogType::Recompiler, "PPCRecompilerAArch64Gen_imlInstruction_r_r_s32(): Unsupported operation {:x}", static_cast<uint32>(imlInstruction->operation));
		ecd_assert_suspicious();
		return false;
	}
	return true;
}

bool AArch64GenContext_t::r_r_s32_carry(IMLInstruction* imlInstruction)
{
	WReg regR = gpReg<WReg>(imlInstruction->op_r_r_s32_carry.regR);
	WReg regA = gpReg<WReg>(imlInstruction->op_r_r_s32_carry.regA);
	WReg regCarry = gpReg<WReg>(imlInstruction->op_r_r_s32_carry.regCarry);

	sint32 immS32 = imlInstruction->op_r_r_s32_carry.immS32;
	static const bool s_jitCarryOps = PerfLog::Tunable("jit_carry_ops", 1) != 0;
	if (imlInstruction->operation == IMLOperation::OP_ADD)
	{
		if (s_jitCarryOps && immS32 < 0 && fitsAddSubImm(0u - (uint32)immS32))
		{
			// For k in [1..4095] (or k << 12), a + (2^32 - k) carries iff (uint32)a >= k, identical to subs a, #k
			uint32 k = 0u - (uint32)immS32;
			subs(regR, regA, k < 0x1000 ? k : (k >> 12), k < 0x1000 ? 0 : 12);
		}
		else
		{
			adds_imm(regR, regA, immS32, TEMP_GPR1.WReg);
		}
		cset(regCarry, Cond::CS);
	}
	else if (imlInstruction->operation == IMLOperation::OP_ADD_WITH_CARRY)
	{
		if (s_jitCarryOps && immS32 == 0)
		{
			cmp(regCarry, 1);
			adcs(regR, regA, wzr);
		}
		else
		{
			mov(TEMP_GPR1.WReg, immS32);
			cmp(regCarry, 1);
			adcs(regR, regA, TEMP_GPR1.WReg);
		}
		cset(regCarry, Cond::CS);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SUB_FROM_IMM)
	{
		// imm - regA = imm + ~regA + 1, carry = ((uint32)imm >= (uint32)regA)
		if (immS32 == 0)
		{
			negs(regR, regA);
		}
		else
		{
			mov(TEMP_GPR1.WReg, immS32);
			subs(regR, TEMP_GPR1.WReg, regA);
		}
		cset(regCarry, Cond::CS);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SUB_FROM_IMM_WITH_CARRY)
	{
		// imm + ~regA + regCarry
		if (immS32 == 0)
		{
			cmp(regCarry, 1);
			sbcs(regR, wzr, regA);
		}
		else
		{
			mov(TEMP_GPR1.WReg, immS32);
			cmp(regCarry, 1);
			sbcs(regR, TEMP_GPR1.WReg, regA);
		}
		cset(regCarry, Cond::CS);
	}
	else
	{
		ecd_assert_suspicious();
		return false;
	}

	return true;
}

bool AArch64GenContext_t::r_r_r(IMLInstruction* imlInstruction, const IMLInstruction* nextInstruction)
{
	WReg regResult = gpReg<WReg>(imlInstruction->op_r_r_r.regR);
	XReg reg64Result = aliasAs<XReg>(regResult);
	WReg regOperand1 = gpReg<WReg>(imlInstruction->op_r_r_r.regA);
	WReg regOperand2 = gpReg<WReg>(imlInstruction->op_r_r_r.regB);
	static const bool s_jitAndsFlags = PerfLog::Tunable("jit_ands_flags", 1) != 0;
	static const bool s_jitDivCold = PerfLog::Tunable("jit_div_cold", 1) != 0;

	if (imlInstruction->operation == IMLOperation::OP_ADD)
	{
		add(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_APPEND_BIT)
	{
		orr(regResult, regOperand2, regOperand1, ShMod::LSL, 1);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SUB)
	{
		sub(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_OR)
	{
		orr(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_AND)
	{
		if (s_jitAndsFlags && nextIsSignedZeroCompare(nextInstruction, imlInstruction->op_r_r_r.regR))
		{
			ands(regResult, regOperand1, regOperand2);
			m_flagsBoolCount = 0;
			m_lastCmp = {getSize(), regResult.getIdx(), 0, 0, true, true};
		}
		else
		{
			and_(regResult, regOperand1, regOperand2);
		}
	}
	else if (imlInstruction->operation == IMLOperation::OP_XOR)
	{
		eor(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_ANDC)
	{
		if (s_jitAndsFlags && nextIsSignedZeroCompare(nextInstruction, imlInstruction->op_r_r_r.regR))
		{
			bics(regResult, regOperand1, regOperand2);
			m_flagsBoolCount = 0;
			m_lastCmp = {getSize(), regResult.getIdx(), 0, 0, true, true};
		}
		else
		{
			bic(regResult, regOperand1, regOperand2);
		}
	}
	else if (imlInstruction->operation == IMLOperation::OP_ORC)
	{
		orn(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_EQV)
	{
		eon(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_MULTIPLY_SIGNED)
	{
		mul(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SLW)
	{
		tst(regOperand2, 32);
		lsl(regResult, regOperand1, regOperand2);
		csel(regResult, regResult, wzr, Cond::EQ);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SRW)
	{
		tst(regOperand2, 32);
		lsr(regResult, regOperand1, regOperand2);
		csel(regResult, regResult, wzr, Cond::EQ);
	}
	else if (imlInstruction->operation == IMLOperation::OP_LEFT_ROTATE)
	{
		neg(TEMP_GPR1.WReg, regOperand2);
		ror(regResult, regOperand1, TEMP_GPR1.WReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_RIGHT_SHIFT_S)
	{
		asr(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_RIGHT_SHIFT_U)
	{
		lsr(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_LEFT_SHIFT)
	{
		lsl(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_DIVIDE_SIGNED)
	{
		// sdiv returns 0 for a zero divisor and 0x80000000 on overflow, divw gives the dividend sign and -1
		if (s_jitDivCold)
		{
			Label divisorZero;
			Label checkOverflow;
			Label divide;
			Label done;
			cbz(regOperand2, divisorZero);
			cmn(regOperand2, 1);
			beq(checkOverflow);
			L(divide);
			sdiv(regResult, regOperand1, regOperand2);
			L(done);
			addColdCode([this, divisorZero, checkOverflow, divide, done, regResult, regOperand1]() mutable
			{
				L(divisorZero);
				asr(regResult, regOperand1, 31);
				b(done);
				L(checkOverflow);
				mov(TEMP_GPR1.WReg, 0x80000000);
				cmp(regOperand1, TEMP_GPR1.WReg);
				bne(divide);
				mov(regResult, 0xFFFFFFFF);
				b(done);
			});
		}
		else
		{
			Label divisorZero;
			Label overflow;
			Label divide;
			Label done;
			cbz(regOperand2, divisorZero);
			cmn(regOperand2, 1);
			bne(divide);
			mov(TEMP_GPR1.WReg, 0x80000000);
			cmp(regOperand1, TEMP_GPR1.WReg);
			beq(overflow);
			L(divide);
			sdiv(regResult, regOperand1, regOperand2);
			b(done);
			L(divisorZero);
			asr(regResult, regOperand1, 31);
			b(done);
			L(overflow);
			mov(regResult, 0xFFFFFFFF);
			L(done);
		}
	}
	else if (imlInstruction->operation == IMLOperation::OP_DIVIDE_UNSIGNED)
	{
		udiv(regResult, regOperand1, regOperand2);
	}
	else if (imlInstruction->operation == IMLOperation::OP_MULTIPLY_HIGH_SIGNED)
	{
		smull(reg64Result, regOperand1, regOperand2);
		lsr(reg64Result, reg64Result, 32);
	}
	else if (imlInstruction->operation == IMLOperation::OP_MULTIPLY_HIGH_UNSIGNED)
	{
		umull(reg64Result, regOperand1, regOperand2);
		lsr(reg64Result, reg64Result, 32);
	}
	else
	{
		ecdLog_log(LogType::Recompiler, "PPCRecompilerAArch64Gen_imlInstruction_r_r_r(): Unsupported operation {:x}", static_cast<uint32>(imlInstruction->operation));
		return false;
	}
	return true;
}

bool AArch64GenContext_t::r_r_r_carry(IMLInstruction* imlInstruction)
{
	WReg regR = gpReg<WReg>(imlInstruction->op_r_r_r_carry.regR);
	WReg regA = gpReg<WReg>(imlInstruction->op_r_r_r_carry.regA);
	WReg regB = gpReg<WReg>(imlInstruction->op_r_r_r_carry.regB);
	WReg regCarry = gpReg<WReg>(imlInstruction->op_r_r_r_carry.regCarry);

	if (imlInstruction->operation == IMLOperation::OP_ADD)
	{
		adds(regR, regA, regB);
		cset(regCarry, Cond::CS);
	}
	else if (imlInstruction->operation == IMLOperation::OP_ADD_WITH_CARRY)
	{
		cmp(regCarry, 1);
		adcs(regR, regA, regB);
		cset(regCarry, Cond::CS);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SUB)
	{
		subs(regR, regA, regB);
		cset(regCarry, Cond::CS);
	}
	else if (imlInstruction->operation == IMLOperation::OP_SUB_WITH_CARRY)
	{
		cmp(regCarry, 1);
		sbcs(regR, regA, regB);
		cset(regCarry, Cond::CS);
	}
	else
	{
		ecd_assert_suspicious();
		return false;
	}

	return true;
}

Cond ImlCondToArm64Cond(IMLCondition condition)
{
	switch (condition)
	{
	case IMLCondition::EQ:
		return Cond::EQ;
	case IMLCondition::NEQ:
		return Cond::NE;
	case IMLCondition::UNSIGNED_GT:
		return Cond::HI;
	case IMLCondition::UNSIGNED_LT:
		return Cond::LO;
	case IMLCondition::SIGNED_GT:
		return Cond::GT;
	case IMLCondition::SIGNED_LT:
		return Cond::LT;
	default:
	{
		ecd_assert_suspicious();
		return Cond::EQ;
	}
	}
}

void AArch64GenContext_t::compare(IMLInstruction* imlInstruction)
{
	WReg regR = gpReg<WReg>(imlInstruction->op_compare.regR);
	WReg regA = gpReg<WReg>(imlInstruction->op_compare.regA);
	WReg regB = gpReg<WReg>(imlInstruction->op_compare.regB);
	Cond cond = ImlCondToArm64Cond(imlInstruction->op_compare.cond);
	// PPC compares set lt, gt and eq with three IML compares of the same operands: when nothing was
	// emitted since the previous cmp and its cset did not overwrite an operand, the flags still hold
	bool flagsReused = m_lastCmp.end == getSize() && !m_lastCmp.isImm && m_lastCmp.a == regA.getIdx() && m_lastCmp.b == regB.getIdx();
	if (!flagsReused)
		cmp(regA, regB);
	flagsBoolSet(regR.getIdx(), cond, flagsReused);
	if (!imlInstruction->op_compare.onlyForBranch || !isResultInFlagsEnough(*imlInstruction, imlInstruction->op_compare.regR))
		cset(regR, cond);
	if (regR.getIdx() != regA.getIdx() && regR.getIdx() != regB.getIdx())
		m_lastCmp = {getSize(), regA.getIdx(), regB.getIdx(), 0, false, false};
	else
		m_lastCmp.end = SIZE_MAX;
	m_lastFprCmp.end = SIZE_MAX;
}

void AArch64GenContext_t::compare_s32(IMLInstruction* imlInstruction)
{
	WReg regR = gpReg<WReg>(imlInstruction->op_compare.regR);
	WReg regA = gpReg<WReg>(imlInstruction->op_compare.regA);
	sint32 imm = imlInstruction->op_compare_s32.immS32;
	auto cond = ImlCondToArm64Cond(imlInstruction->op_compare.cond);
	bool flagsReused = m_lastCmp.end == getSize() && m_lastCmp.isImm && m_lastCmp.a == regA.getIdx() && m_lastCmp.imm == imm &&
		(!m_lastCmp.signedZeroOnly || (cond != Cond::HI && cond != Cond::LO));
	const bool signedZeroOnly = flagsReused && m_lastCmp.signedZeroOnly;
	static const bool s_zeroBranches = PerfLog::Tunable("jit_zero_branches", 1) != 0;
	if (!flagsReused && s_zeroBranches && imm == 0 && (cond == Cond::EQ || cond == Cond::NE) && imlInstruction->op_compare_s32.onlyForBranch)
	{
		flagsBoolSet(regR.getIdx(), cond, false);
		if (isResultInFlagsEnough(*imlInstruction, imlInstruction->op_compare_s32.regR, imlInstruction->op_compare_s32.regA))
		{
			m_zeroTest = {regA.getIdx(), cond == Cond::EQ};
			m_flagsBoolCount = 0;
			m_lastCmp.end = SIZE_MAX;
			m_lastFprCmp.end = SIZE_MAX;
			return;
		}
	}
	if (!flagsReused)
		cmpImm32(regA, imm, TEMP_GPR1.WReg);
	flagsBoolSet(regR.getIdx(), cond, flagsReused);
	if (!imlInstruction->op_compare_s32.onlyForBranch || !isResultInFlagsEnough(*imlInstruction, imlInstruction->op_compare_s32.regR))
		cset(regR, cond);
	if (regR.getIdx() != regA.getIdx())
		m_lastCmp = {getSize(), regA.getIdx(), 0, imm, true, signedZeroOnly};
	else
		m_lastCmp.end = SIZE_MAX;
	m_lastFprCmp.end = SIZE_MAX;
}

void AArch64GenContext_t::cjump(IMLInstruction* imlInstruction, IMLSegment* imlSegment)
{
	if (m_zeroTest.reg != UINT32_MAX)
	{
		prepareJump(ConditionalRegJumpInfo{
			.target = imlSegment->nextSegmentBranchTaken,
			.regBool = WReg(m_zeroTest.reg),
			.mustBeTrue = imlInstruction->op_conditional_jump.mustBeTrue != m_zeroTest.isTrueIfZero,
			.isWholeReg = true,
		});
		m_flagsBoolCount = 0;
		return;
	}
	auto regBool = gpReg<WReg>(imlInstruction->op_conditional_jump.registerBool);
	const FlagsBool* fb = flagBranchEnabled() ? flagsBoolFind(regBool.getIdx()) : nullptr;
	prepareJump(ConditionalRegJumpInfo{
		.target = imlSegment->nextSegmentBranchTaken,
		.regBool = regBool,
		.mustBeTrue = imlInstruction->op_conditional_jump.mustBeTrue,
		.useFlags = fb != nullptr,
		.cond = fb ? fb->cond : Cond::EQ,
	});
	m_flagsBoolCount = 0;
}

void AArch64GenContext_t::jump(IMLSegment* imlSegment)
{
	jumpToSegment(imlSegment->nextSegmentBranchTaken);
}

void AArch64GenContext_t::conditionalJumpCycleCheck(IMLSegment* imlSegment)
{
	if (PPCRecompilerAArch64_cyclesInRegister())
	{
		prepareJump(NegativeRegValueJumpInfo{
			.target = imlSegment->nextSegmentBranchTaken,
			.regValue = CYCLES_REG.WReg,
		});
		return;
	}
	ldr(TEMP_GPR1.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, remainingCycles)));
	prepareJump(NegativeRegValueJumpInfo{
		.target = imlSegment->nextSegmentBranchTaken,
		.regValue = TEMP_GPR1.WReg,
	});
}

// A system function that the game imports but we do not have
static void PPCRecompiler_unknownHLE(PPCInterpreter_t* ppcInterpreter)
{
	ppcInterpreter->remainingCycles -= 500; // let subtract about 500 cycles for each HLE call
	ppcInterpreter->gpr[3] = 0;
	PPCInterpreter_nextInstruction(ppcInterpreter);
}

// Ends the segment with a call. The callee comes back to the instruction behind it, through the jump table.
void AArch64GenContext_t::callThrough(const XReg& target, uint32 guestReturnAddress)
{
	const auto next = m_entrySegments.find(guestReturnAddress);
	if (!returnPairs() || next == m_entrySegments.end() || m_returnOffsets.contains(guestReturnAddress))
	{
		br(target);
		return;
	}
	blr(target);
	m_returnOffsets.emplace(guestReturnAddress, (uint32)getSize());
	jumpToSegment(next->second);
}

// perf/tuning.txt jit_direct_links=0: every call goes through the jump table
static bool directLinks()
{
	static const bool s_on = PerfLog::Tunable("jit_direct_links", 1) != 0;
	return s_on;
}

// A call (with a return address) or a jump to a function that is known by address, see DirectLinks.h
void AArch64GenContext_t::jumpToFunction(uint32 target, uint32 guestReturnAddress)
{
	auto throughTable = [this, target]() {
		mov(TARGET.WReg, target * 2);
		ldr(TEMP_GPR1.XReg, AdrReg(PPC_REC_INSTANCE_REG, TARGET.XReg));
	};
	if (!directLinks())
	{
		throughTable();
		if (guestReturnAddress)
			callThrough(TEMP_GPR1.XReg, guestReturnAddress);
		else
			br(TEMP_GPR1.XReg);
		return;
	}
	const auto next = guestReturnAddress ? m_entrySegments.find(guestReturnAddress) : m_entrySegments.end();
	const bool comesBack = returnPairs() && next != m_entrySegments.end() && !m_returnOffsets.contains(guestReturnAddress);
	const size_t site = m_linkSites.size();
	m_linkSites.push_back({target, (uint32)getSize(), 0});
	Label stub;
	if (comesBack)
	{
		bl(stub);
		m_returnOffsets.emplace(guestReturnAddress, (uint32)getSize());
		jumpToSegment(next->second);
	}
	else
		b(stub);
	addColdCode([this, stub, site, throughTable]() mutable {
		L(stub);
		m_linkSites[site].stubOffset = (uint32)getSize();
		throughTable();
		br(TEMP_GPR1.XReg);
	});
}

// perf/tuning.txt jit_abi_poison=1: see IMLAbi_IsDeadAtReturn
void AArch64GenContext_t::poisonDeadRegisters(bool atCall)
{
	static const bool s_poison = PerfLog::Tunable("jit_abi_poison", 0) != 0;
	if (!s_poison)
		return;
	const auto isDead = atCall ? IMLAbi_IsDeadAtCall : IMLAbi_IsDeadAtReturn;
	mov(TEMP_GPR1.WReg, 1);
	for (uint32 i = 0; i < 32; i++)
	{
		if (isDead(PPCREC_NAME_CR + i))
			strb(TEMP_GPR1.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, cr) + i));
	}
	if (isDead(PPCREC_NAME_XER_CA))
		strb(TEMP_GPR1.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, xer_ca)));
	if (isDead(PPCREC_NAME_SPR0 + SPR_CTR))
	{
		mov(TEMP_GPR1.WReg, 0x7ff8dead);
		str(TEMP_GPR1.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.CTR)));
	}
}

bool AArch64GenContext_t::macro(IMLInstruction* imlInstruction)
{
	if (imlInstruction->operation == IMLOperation::MACRO_B_TO_REG)
	{
		WReg branchDstReg = gpReg<WReg>(imlInstruction->op_macro.paramReg);

		if (imlInstruction->op_macro.param || imlInstruction->op_macro.param2)
			poisonDeadRegisters(imlInstruction->op_macro.param != 0);
		lsl(TARGET.WReg, branchDstReg, 1);
		ldr(TEMP_GPR1.XReg, AdrReg(PPC_REC_INSTANCE_REG, TARGET.XReg));
		if (imlInstruction->op_macro.param) // bcctrl
			callThrough(TEMP_GPR1.XReg, imlInstruction->op_macro.param);
		else if (imlInstruction->op_macro.param2 && returnPairs()) // bclr
			ret(TEMP_GPR1.XReg);
		else
			br(TEMP_GPR1.XReg);
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_BL)
	{
		uint32 newLR = imlInstruction->op_macro.param + 4;

		poisonDeadRegisters(true);
		if (const sint32 home = PPCRecompilerAArch64_homeOf(PPCREC_NAME_SPR0 + SPR_LR); home >= 0)
			mov(WReg(home), newLR);
		else
		{
			mov(TEMP_GPR1.WReg, newLR);
			str(TEMP_GPR1.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, spr.LR)));
		}

		jumpToFunction(imlInstruction->op_macro.param2, newLR);
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_B_FAR)
	{
		jumpToFunction(imlInstruction->op_macro.param2, 0);
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_LEAVE)
	{
		uint32 currentInstructionAddress = imlInstruction->op_macro.param;
		ldr(TEMP_GPR1.XReg, AdrNoOfs(PPC_REC_INSTANCE_REG)); // the entry of address 0 leaves recompiled code
		mov(TARGET.WReg, currentInstructionAddress * 2);
		br(TEMP_GPR1.XReg);
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_DEBUGBREAK)
	{
		brk(0xf000);
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_RESERVE)
	{
		reservation_entry(gpReg<WReg>(imlInstruction->op_macro.paramReg));
		ldar(TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg)); // the load of the word stays behind it
		and_(TEMP_GPR2.WReg, TEMP_GPR2.WReg, ~1u);
		str(TEMP_GPR2.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservedMemVersion)));
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_BARRIER)
	{
		switch ((IMLBarrier)imlInstruction->op_macro.param)
		{
		case IMLBarrier::Full: dmb(ISH); break;
		case IMLBarrier::Stores: dmb(ISHST); break;
		case IMLBarrier::Loads: dmb(ISHLD); break;
		}
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_COUNT_CYCLES)
	{
		uint32 cycleCount = imlInstruction->op_macro.param;
		if (PPCRecompilerAArch64_cyclesInRegister())
		{
			sub_imm(CYCLES_REG.WReg, CYCLES_REG.WReg, cycleCount, TEMP_GPR1.WReg);
			return true;
		}
		AdrUimm adrCycles = AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, remainingCycles));
		ldr(TEMP_GPR1.WReg, adrCycles);
		sub_imm(TEMP_GPR1.WReg, TEMP_GPR1.WReg, cycleCount, TEMP_GPR2.WReg);
		str(TEMP_GPR1.WReg, adrCycles);
		return true;
	}
	else if (imlInstruction->operation == IMLOperation::MACRO_HLE)
	{
		uint32 ppcAddress = imlInstruction->op_macro.param;
		uint32 funcId = imlInstruction->op_macro.param2;
		Label cyclesLeftLabel;

		// update instruction pointer
		mov(TEMP_GPR1.WReg, ppcAddress);
		str(TEMP_GPR1.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, instructionPointer)));
		// set parameters
		if (PPCRecompilerAArch64_cyclesInRegister())
			str(CYCLES_REG.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, remainingCycles)));

		moveHomes(true);
		mov(x0, HCPU_REG);
		const HLECALL hleCall = funcId == 0xFFD0 ? PPCRecompiler_unknownHLE : PPCInterpreter_getHLECall(funcId);
		ecd_assert(hleCall != nullptr);
		static const bool s_count = PerfLog::Tunable("hle_stats", 0) != 0;
		if (s_count && funcId != 0xFFD0)
		{
			mov(w1, funcId);
			mov(TEMP_GPR1.XReg, (uint64)PPCInterpreter_countedHLECall);
		}
		else
			mov(TEMP_GPR1.XReg, (uint64)hleCall);
		blr(TEMP_GPR1.XReg);

		// the call can come back on another host thread, which runs the state of another core
		if (g_emucoredAppSlot)
		{
			mrs(TEMP_GPR1.XReg, 3, 3, 13, 0, 2); // tpidr_el0
			ldr(TEMP_GPR1.XReg, AdrUimm(TEMP_GPR1.XReg, EMUCORED_TLS_SLOT_APP * sizeof(void*)));
			ldr(HCPU_REG, AdrUimm(TEMP_GPR1.XReg, offsetof(EmuCoreDThreadData, interpreter)));
		}
		else
		{
			mov(TEMP_GPR1.XReg, (uint64)PPCInterpreter_getCurrentInstance);
			blr(TEMP_GPR1.XReg);
			mov(HCPU_REG, x0);
		}

		moveHomes(false);

		// check if cycles where decreased beyond zero, if yes -> leave recompiler
		if (PPCRecompilerAArch64_cyclesInRegister())
		{
			ldr(CYCLES_REG.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, remainingCycles)));
			tbz(CYCLES_REG.WReg, 31, cyclesLeftLabel); // check if negative
		}
		else
		{
			ldr(TEMP_GPR1.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, remainingCycles)));
			tbz(TEMP_GPR1.WReg, 31, cyclesLeftLabel); // check if negative
		}

		ldr(TEMP_GPR1.XReg, AdrNoOfs(PPC_REC_INSTANCE_REG));
		ldr(TARGET.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, instructionPointer)));
		lsl(TARGET.WReg, TARGET.WReg, 1);
		// branch to recompiler exit
		br(TEMP_GPR1.XReg);

		L(cyclesLeftLabel);
		// check if instruction pointer was changed
		ldr(TARGET.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, instructionPointer)));
		lsl(TARGET.WReg, TARGET.WReg, 1);
		ldr(TEMP_GPR1.XReg, AdrReg(PPC_REC_INSTANCE_REG, TARGET.XReg));
		// branch to [ppcRecompilerDirectJumpTable + PPCInterpreter_t::instructionPointer * 2]
		if (returnPairs())
			ret(TEMP_GPR1.XReg); // system functions return to their caller
		else
			br(TEMP_GPR1.XReg);
		return true;
	}
	else
	{
		ecdLog_log(LogType::Recompiler, "Unknown recompiler macro operation %d\n", static_cast<sint32>(imlInstruction->operation));
		ecd_assert_suspicious();
	}
	return false;
}

bool AArch64GenContext_t::load(IMLInstruction* imlInstruction)
{
	ecd_assert_debug(imlInstruction->op_storeLoad.registerData.GetRegFormat() == IMLRegFormat::I32);
	ecd_assert_debug(imlInstruction->op_storeLoad.registerMem.GetRegFormat() == IMLRegFormat::I32);
	if (isIndexed(*imlInstruction))
		ecd_assert_debug(imlInstruction->op_storeLoad.registerMem2.GetRegFormat() == IMLRegFormat::I32);

	const bool signExtend = imlInstruction->op_storeLoad.flags2.signExtend;
	const bool switchEndian = imlInstruction->op_storeLoad.flags2.swapEndian;
	const WReg dataReg = gpReg<WReg>(imlInstruction->op_storeLoad.registerData);

	if (imlInstruction->op_storeLoad.copyWidth == 32)
	{
		accessGuest(*imlInstruction, [&](const auto& adr) { ldr(dataReg, adr); });
		if (switchEndian)
			rev(dataReg, dataReg);
	}
	else if (imlInstruction->op_storeLoad.copyWidth == 16)
	{
		accessGuest(*imlInstruction, [&](const auto& adr) {
			if (signExtend && !switchEndian)
				ldrsh(dataReg, adr);
			else
				ldrh(dataReg, adr);
		});
		if (switchEndian && signExtend)
		{
			rev(dataReg, dataReg);
			asr(dataReg, dataReg, 16);
		}
		else if (switchEndian)
			rev16(dataReg, dataReg);
	}
	else if (imlInstruction->op_storeLoad.copyWidth == 8)
	{
		accessGuest(*imlInstruction, [&](const auto& adr) {
			if (signExtend)
				ldrsb(dataReg, adr);
			else
				ldrb(dataReg, adr);
		});
	}
	else
	{
		return false;
	}
	return true;
}

bool AArch64GenContext_t::store(IMLInstruction* imlInstruction)
{
	ecd_assert_debug(imlInstruction->op_storeLoad.registerData.GetRegFormat() == IMLRegFormat::I32);
	ecd_assert_debug(imlInstruction->op_storeLoad.registerMem.GetRegFormat() == IMLRegFormat::I32);
	if (isIndexed(*imlInstruction))
		ecd_assert_debug(imlInstruction->op_storeLoad.registerMem2.GetRegFormat() == IMLRegFormat::I32);

	const WReg dataReg = gpReg<WReg>(imlInstruction->op_storeLoad.registerData);
	const bool swapEndian = imlInstruction->op_storeLoad.flags2.swapEndian;
	const WReg storedReg = swapEndian && imlInstruction->op_storeLoad.copyWidth != 8 ? TEMP_GPR2.WReg : dataReg;

	if (imlInstruction->op_storeLoad.copyWidth == 32)
	{
		if (swapEndian)
			rev(storedReg, dataReg);
		accessGuest(*imlInstruction, [&](const auto& adr) { str(storedReg, adr); });
	}
	else if (imlInstruction->op_storeLoad.copyWidth == 16)
	{
		if (swapEndian)
			rev16(storedReg, dataReg);
		accessGuest(*imlInstruction, [&](const auto& adr) { strh(storedReg, adr); });
	}
	else if (imlInstruction->op_storeLoad.copyWidth == 8)
	{
		accessGuest(*imlInstruction, [&](const auto& adr) { strb(storedReg, adr); });
	}
	else
	{
		return false;
	}
	return true;
}

// TEMP_GPR1 = address of the version for a line, see PPCReservation.h. Keeps the flags, changes TEMP_GPR2
void AArch64GenContext_t::reservation_entry(const WReg& eaReg)
{
	ubfx(TEMP_GPR2.WReg, eaReg, PPCReservation::LINE_BITS, PPCReservation::INDEX_BITS);
	ldr(TEMP_GPR1.XReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservationEntries)));
	add(TEMP_GPR1.XReg, TEMP_GPR1.XReg, TEMP_GPR2.XReg, LSL, PPCReservation::ENTRY_BITS);
}

void AArch64GenContext_t::atomic_cmp_store(IMLInstruction* imlInstruction)
{
	const bool versions = PPCReservation::IsEnabled();
	const auto version = AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservedMemVersion));
	const auto scratch = AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, reservedMemScratch));
	WReg outReg = gpReg<WReg>(imlInstruction->op_atomic_compare_store.regBoolOut);
	WReg eaReg = gpReg<WReg>(imlInstruction->op_atomic_compare_store.regEA);
	WReg valReg = gpReg<WReg>(imlInstruction->op_atomic_compare_store.regWriteValue);
	WReg cmpValReg = gpReg<WReg>(imlInstruction->op_atomic_compare_store.regCompareValue);

	Label unaligned;
	Label done;
	Label stored;
	if (!versions)
		add(TEMP_GPR1.XReg, MEM_BASE_REG, eaReg, ExtMod::UXTW);
	// ECD: CASAL and LDAXR/STLXR fault (SIGBUS) on an address that is not 4 byte aligned, where x86's lock cmpxchg
	// just works. Sonic Lost World runs stwcx. on an odd address after the title screen: compare and store without
	// atomicity there, like the PC build effectively does
	tst(eaReg, 3);
	bne(unaligned);
	if (versions)
	{
		reservation_entry(eaReg);
		if (HasAtomics())
		{
			Label held;
			mov(TEMP_GPR2.WReg, 1);
			ldsetal(TEMP_GPR2.WReg, TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg));
			ldr(TEMP_GPR1.WReg, version);
			cmp(TEMP_GPR2.WReg, TEMP_GPR1.WReg);
			beq(held);
			// lost; give the line back unless it is another core's at the moment
			tbnz(TEMP_GPR2.WReg, 0, done);
			reservation_entry(eaReg);
			mov(TEMP_GPR2.WReg, 1);
			stclrl(TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg));
			b(done);
			L(held);
		}
		else
		{
			// one register more is needed: the value to store waits in memory
			Label again, lost, held;
			str(valReg, scratch);
			L(again);
			ldr(valReg, version);
			ldaxr(TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg));
			cmp(TEMP_GPR2.WReg, valReg);
			bne(lost);
			add(TEMP_GPR2.WReg, TEMP_GPR2.WReg, 1);
			stlxr(valReg, TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg));
			cbnz(valReg, again);
			ldr(valReg, scratch);
			b(held);
			L(lost);
			ldr(valReg, scratch);
			b(done);
			L(held);
		}
		add(TEMP_GPR1.XReg, MEM_BASE_REG, eaReg, ExtMod::UXTW);
	}
	if (HasAtomics())
	{
		mov(TEMP_GPR2.WReg, cmpValReg);
		casal(TEMP_GPR2.WReg, valReg, AdrNoOfs(TEMP_GPR1.XReg));
		cmp(TEMP_GPR2.WReg, cmpValReg);
	}
	else
	{
		Label storeFailed;
		L(storeFailed);
		ldaxr(TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg));
		cmp(TEMP_GPR2.WReg, cmpValReg);
		bne(stored);
		stlxr(TEMP_GPR2.WReg, valReg, AdrNoOfs(TEMP_GPR1.XReg));
		cbnz(TEMP_GPR2.WReg, storeFailed);
		// flags still EQ from the compare
	}
	L(stored);
	if (versions) // the next version, whether the word was as expected or not; the flags stay
	{
		reservation_entry(eaReg);
		ldr(TEMP_GPR2.WReg, version);
		add(TEMP_GPR2.WReg, TEMP_GPR2.WReg, 2);
		stlr(TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg));
	}
	b(done);
	L(unaligned);
	if (versions)
		add(TEMP_GPR1.XReg, MEM_BASE_REG, eaReg, ExtMod::UXTW);
	ldr(TEMP_GPR2.WReg, AdrNoOfs(TEMP_GPR1.XReg));
	cmp(TEMP_GPR2.WReg, cmpValReg);
	bne(done);
	str(valReg, AdrNoOfs(TEMP_GPR1.XReg));
	L(done);
	cset(outReg, Cond::EQ);
}

bool AArch64GenContext_t::fpr_load(IMLInstruction* imlInstruction)
{
	const IMLReg& dataReg = imlInstruction->op_storeLoad.registerData;
	SReg dataSReg = fpReg<SReg>(dataReg);
	DReg dataDReg = fpReg<DReg>(dataReg);
	const uint8 mode = imlInstruction->op_storeLoad.mode;
	const VReg8B dataBytes(dataSReg.getIdx());

	// the byte order is changed in the float register, a detour through a general purpose register takes longer
	if (mode == PPCREC_FPR_LD_MODE_SINGLE)
	{
		accessGuest(*imlInstruction, [&](const auto& adr) { ldr(dataSReg, adr); });
		if (imlInstruction->op_storeLoad.flags2.swapEndian)
			rev32(dataBytes, dataBytes);
		if (!imlInstruction->op_storeLoad.flags2.notExpanded)
			fcvt(dataDReg, dataSReg);
	}
	else if (mode == PPCREC_FPR_LD_MODE_DOUBLE)
	{
		accessGuest(*imlInstruction, [&](const auto& adr) { ldr(dataDReg, adr); });
		rev64(dataBytes, dataBytes);
	}
	else
	{
		return false;
	}
	return true;
}

// store to memory
bool AArch64GenContext_t::fpr_store(IMLInstruction* imlInstruction)
{
	const IMLReg& dataImlReg = imlInstruction->op_storeLoad.registerData;
	DReg dataDReg = fpReg<DReg>(dataImlReg);
	SReg dataSReg = fpReg<SReg>(dataImlReg);
	const VReg8B dataBytes(dataDReg.getIdx());
	const VReg8B swappedBytes(TEMP_FPR.SReg.getIdx());
	const auto storeSwappedSingle = [&] {
		accessGuest(*imlInstruction, [&](const auto& adr) { str(TEMP_FPR.SReg, adr); });
	};
	uint8 mode = imlInstruction->op_storeLoad.mode;

	if (mode == PPCREC_FPR_ST_MODE_SINGLE || mode == PPCREC_FPR_ST_MODE_SINGLE_FTZ)
	{
		if (imlInstruction->op_storeLoad.flags2.notExpanded)
		{
			// value is already in single format
			if (imlInstruction->op_storeLoad.flags2.swapEndian)
			{
				rev32(swappedBytes, dataBytes);
				storeSwappedSingle();
			}
			else
				accessGuest(*imlInstruction, [&](const auto& adr) { str(dataSReg, adr); });
		}
		else if (mode == PPCREC_FPR_ST_MODE_SINGLE_FTZ)
		{
			fcvt(TEMP_FPR.SReg, dataDReg);
			rev32(swappedBytes, swappedBytes);
			storeSwappedSingle();
		}
		else
		{
			// stfs truncates instead of rounding, so build the result directly
			Label denormal;
			Label done;
			fmov(TEMP_GPR2.XReg, dataDReg);
			ubfx(TEMP_GPR1.XReg, TEMP_GPR2.XReg, 52, 11);
			sub(TEMP_GPR1.WReg, TEMP_GPR1.WReg, 874);
			cmp(TEMP_GPR1.WReg, 23);
			blo(denormal);
			lsr(TEMP_GPR1.XReg, TEMP_GPR2.XReg, 62);
			ubfx(TEMP_GPR2.XReg, TEMP_GPR2.XReg, 29, 30);
			orr(TEMP_GPR2.WReg, TEMP_GPR2.WReg, TEMP_GPR1.WReg, ShMod::LSL, 30);
			L(done);
			addColdCode([this, denormal, done, dataDReg]() mutable
			{
				// scale denormals before extracting the mantissa
				L(denormal);
				mov(TEMP_GPR1.XReg, 0x4940000000000000ull); // 2^149
				fmov(TEMP_FPR.DReg, TEMP_GPR1.XReg);
				fmul(TEMP_FPR.DReg, TEMP_FPR.DReg, dataDReg);
				fabs(TEMP_FPR.DReg, TEMP_FPR.DReg);
				fcvtzs(TEMP_GPR1.WReg, TEMP_FPR.DReg);
				lsr(TEMP_GPR2.XReg, TEMP_GPR2.XReg, 63);
				orr(TEMP_GPR2.WReg, TEMP_GPR1.WReg, TEMP_GPR2.WReg, ShMod::LSL, 31);
				b(done);
			});
			rev(TEMP_GPR2.WReg, TEMP_GPR2.WReg);
			m_sharedBases[0].guest = NO_BASE; // TEMP_GPR1 is different now
			accessGuest(*imlInstruction, [&](const auto& adr) { str(TEMP_GPR2.WReg, adr); });
		}
	}
	else if (mode == PPCREC_FPR_ST_MODE_DOUBLE)
	{
		rev64(swappedBytes, dataBytes);
		accessGuest(*imlInstruction, [&](const auto& adr) { str(TEMP_FPR.DReg, adr); });
	}
	else if (mode == PPCREC_FPR_ST_MODE_UI32_FROM_PS0)
	{
		rev32(swappedBytes, dataBytes);
		storeSwappedSingle();
	}
	else
	{
		ecd_assert_suspicious();
		ecdLog_log(LogType::Recompiler, "PPCRecompilerAArch64Gen_imlInstruction_fpr_store(): Unsupported mode %d\n", mode);
		return false;
	}
	return true;
}

// FPR op FPR
void AArch64GenContext_t::fpr_r_r(IMLInstruction* imlInstruction)
{
	auto imlRegR = imlInstruction->op_fpr_r_r.regR;
	auto imlRegA = imlInstruction->op_fpr_r_r.regA;

	if (imlInstruction->operation == IMLOperation::OP_FPR_FLOAT_TO_INT)
	{
		if (isSingle(imlRegA))
			fcvtzs(gpReg<WReg>(imlRegR), fpReg<SReg>(imlRegA));
		else
			fcvtzs(gpReg<WReg>(imlRegR), fpReg<DReg>(imlRegA));
		return;
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_INT_TO_FLOAT)
	{
		if (isSingle(imlRegR))
			scvtf(fpReg<SReg>(imlRegR), gpReg<WReg>(imlRegA));
		else
			scvtf(fpReg<DReg>(imlRegR), gpReg<WReg>(imlRegA));
		return;
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_BITCAST_INT_TO_FLOAT)
	{
		if (isSingle(imlRegR))
		{
			fmov(fpReg<SReg>(imlRegR), gpReg<WReg>(imlRegA));
			return;
		}
		// exact operation depends on size of types. Floats are automatically promoted to double if the target is F64
		DReg regFprDReg = fpReg<DReg>(imlRegR);
		SReg regFprSReg = fpReg<SReg>(imlRegR);
		if (imlRegA.GetRegFormat() == IMLRegFormat::I32)
		{
			fmov(regFprSReg, gpReg<WReg>(imlRegA));
			// float to double
			fcvt(regFprDReg, regFprSReg);
		}
		else if (imlRegA.GetRegFormat() == IMLRegFormat::I64)
		{
			fmov(regFprDReg, gpReg<XReg>(imlRegA));
		}
		else
		{
			ecd_assert_unimplemented();
		}
		return;
	}

	DReg regR = fpReg<DReg>(imlRegR);
	DReg regA = fpReg<DReg>(imlRegA);

	if (imlInstruction->operation == IMLOperation::OP_FPR_EXPAND_F32_TO_F64)
	{
		fcvt(regR, fpReg<SReg>(imlRegA));
		return;
	}
	if (isSingle(imlRegR))
	{
		const SReg singleR = fpReg<SReg>(imlRegR), singleA = fpReg<SReg>(imlRegA);
		switch (imlInstruction->operation)
		{
		case IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM:
			fcvt(singleR, regA);
			break;
		case IMLOperation::OP_ENDIAN_SWAP:
			rev32(VReg8B(singleR.getIdx()), VReg8B(singleA.getIdx()));
			break;
		case IMLOperation::OP_FPR_ASSIGN:
			if (singleR.getIdx() != singleA.getIdx())
				fmov(singleR, singleA);
			break;
		case IMLOperation::OP_FPR_NEGATE:
			fneg(singleR, singleA);
			break;
		case IMLOperation::OP_FPR_ABS:
			fabs(singleR, singleA);
			break;
		case IMLOperation::OP_FPR_NEGATIVE_ABS:
			fabs(singleR, singleA);
			fneg(singleR, singleR);
			break;
		default:
			ecd_assert_suspicious();
			break;
		}
		return;
	}

	if (imlInstruction->operation == IMLOperation::OP_FPR_ASSIGN)
	{
		if (regR.getIdx() != regA.getIdx())
			fmov(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_MULTIPLY)
	{
		fmul(regR, regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_DIVIDE)
	{
		fdiv(regR, regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_ADD)
	{
		fadd(regR, regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_SUB)
	{
		fsub(regR, regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_FCTIWZ)
	{
		// values out of range become the nearest 32 bit integer; the upper word is undefined on the console
		fcvtzs(regR, regA);
		sqxtn(SReg(regR.getIdx()), regR);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_RECIP)
	{
		fmov(TEMP_FPR.DReg, 1.0);
		fdiv(regR, TEMP_FPR.DReg, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_RSQRT)
	{
		fsqrt(TEMP_FPR.DReg, regA);
		fmov(regR, 1.0);
		fdiv(regR, regR, TEMP_FPR.DReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_NEGATE)
	{
		fneg(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_ABS)
	{
		fabs(regR, regA);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_NEGATIVE_ABS)
	{
		fabs(regR, regA);
		fneg(regR, regR);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM)
	{
		SReg regRS = fpReg<SReg>(imlRegR);
		fcvt(regRS, regA);
		fcvt(regR, regRS);
	}
	else
	{
		ecd_assert_suspicious();
	}
}

void AArch64GenContext_t::fpr_r_r_r(IMLInstruction* imlInstruction)
{
	if (isSingle(imlInstruction->op_fpr_r_r_r.regR))
		fpr_r_r_r_sized<SReg>(imlInstruction);
	else
		fpr_r_r_r_sized<DReg>(imlInstruction);
}

template<typename T>
void AArch64GenContext_t::fpr_r_r_r_sized(IMLInstruction* imlInstruction)
{
	T regR = fpReg<T>(imlInstruction->op_fpr_r_r_r.regR);
	T regA = fpReg<T>(imlInstruction->op_fpr_r_r_r.regA);
	T regB = fpReg<T>(imlInstruction->op_fpr_r_r_r.regB);

	if (imlInstruction->operation == IMLOperation::OP_FPR_MULTIPLY)
	{
		fmul(regR, regA, regB);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_DIVIDE)
	{
		fdiv(regR, regA, regB);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_ADD)
	{
		fadd(regR, regA, regB);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_SUB)
	{
		fsub(regR, regA, regB);
	}
	else
	{
		ecd_assert_suspicious();
	}
}

/*
 * FPR = op (fprA, fprB, fprC)
 */
void AArch64GenContext_t::fpr_r_r_r_r(IMLInstruction* imlInstruction)
{
	if (isSingle(imlInstruction->op_fpr_r_r_r_r.regR))
		fpr_r_r_r_r_sized<SReg>(imlInstruction);
	else
		fpr_r_r_r_r_sized<DReg>(imlInstruction);
}

template<typename T>
void AArch64GenContext_t::fpr_r_r_r_r_sized(IMLInstruction* imlInstruction)
{
	T regR = fpReg<T>(imlInstruction->op_fpr_r_r_r_r.regR);
	T regA = fpReg<T>(imlInstruction->op_fpr_r_r_r_r.regA);
	T regB = fpReg<T>(imlInstruction->op_fpr_r_r_r_r.regB);
	T regC = fpReg<T>(imlInstruction->op_fpr_r_r_r_r.regC);

	if (imlInstruction->operation == IMLOperation::OP_FPR_SELECT)
	{
		// the condition can have another size than the values
		if (isSingle(imlInstruction->op_fpr_r_r_r_r.regA))
			fcmp(fpReg<SReg>(imlInstruction->op_fpr_r_r_r_r.regA), 0.0);
		else
			fcmp(fpReg<DReg>(imlInstruction->op_fpr_r_r_r_r.regA), 0.0);
		fcsel(regR, regC, regB, Cond::GE);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_FMADD)
	{
		fmadd(regR, regA, regC, regB); // B + A*C
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_FMSUB)
	{
		fnmsub(regR, regA, regC, regB); // A*C - B
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_FNMADD)
	{
		// negate after the fused op so an exact zero becomes -0 like on Espresso
		fmadd(regR, regA, regC, regB);
		fneg(regR, regR);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_FNMSUB)
	{
		fnmsub(regR, regA, regC, regB);
		fneg(regR, regR);
	}
	else
	{
		ecd_assert_suspicious();
	}
}

void AArch64GenContext_t::fpr_r(IMLInstruction* imlInstruction)
{
	DReg regRDReg = fpReg<DReg>(imlInstruction->op_fpr_r.regR);
	SReg regRSReg = fpReg<SReg>(imlInstruction->op_fpr_r.regR);

	if (imlInstruction->operation == IMLOperation::OP_FPR_NEGATE)
	{
		fneg(regRDReg, regRDReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_LOAD_ONE)
	{
		if (isSingle(imlInstruction->op_fpr_r.regR))
			fmov(regRSReg, 1.0);
		else
			fmov(regRDReg, 1.0);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_ABS)
	{
		fabs(regRDReg, regRDReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_NEGATIVE_ABS)
	{
		fabs(regRDReg, regRDReg);
		fneg(regRDReg, regRDReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM)
	{
		// convert to 32bit single
		fcvt(regRSReg, regRDReg);
		// convert back to 64bit double
		fcvt(regRDReg, regRSReg);
	}
	else if (imlInstruction->operation == IMLOperation::OP_FPR_EXPAND_F32_TO_F64)
	{
		// convert bottom to 64bit double
		fcvt(regRDReg, regRSReg);
	}
	else
	{
		ecd_assert_unimplemented();
	}
}

Cond ImlFPCondToArm64Cond(IMLCondition cond)
{
	switch (cond)
	{
	case IMLCondition::UNORDERED_GT:
		return Cond::GT;
	case IMLCondition::UNORDERED_LT:
		return Cond::MI;
	case IMLCondition::UNORDERED_EQ:
		return Cond::EQ;
	case IMLCondition::UNORDERED_U:
		return Cond::VS;
	default:
	{
		ecd_assert_suspicious();
		return Cond::EQ;
	}
	}
}

void AArch64GenContext_t::fpr_compare(IMLInstruction* imlInstruction)
{
	static const bool s_fprCmpReuse = PerfLog::Tunable("jit_fpr_cmp_reuse", 1) != 0;
	WReg regR = gpReg<WReg>(imlInstruction->op_fpr_compare.regR);
	DReg regA = fpReg<DReg>(imlInstruction->op_fpr_compare.regA);
	DReg regB = fpReg<DReg>(imlInstruction->op_fpr_compare.regB);
	auto cond = ImlFPCondToArm64Cond(imlInstruction->op_fpr_compare.cond);
	const bool areSingles = isSingle(imlInstruction->op_fpr_compare.regA);
	bool flagsReused = s_fprCmpReuse && m_lastFprCmp.end == getSize() && m_lastFprCmp.a == regA.getIdx() && m_lastFprCmp.b == regB.getIdx() && m_lastFprCmp.areSingles == areSingles;
	if (!flagsReused && areSingles)
		fcmp(fpReg<SReg>(imlInstruction->op_fpr_compare.regA), fpReg<SReg>(imlInstruction->op_fpr_compare.regB));
	else if (!flagsReused)
		fcmp(regA, regB);
	if (s_fprCmpReuse)
		flagsBoolSet(regR.getIdx(), cond, flagsReused);
	if (!s_fprCmpReuse || !imlInstruction->op_fpr_compare.onlyForBranch || !isResultInFlagsEnough(*imlInstruction, imlInstruction->op_fpr_compare.regR))
		cset(regR, cond);
	if (s_fprCmpReuse)
	{
		m_lastFprCmp = {getSize(), regA.getIdx(), regB.getIdx(), areSingles};
	}
	else
	{
		m_flagsBoolCount = 0;
		m_lastFprCmp.end = SIZE_MAX;
	}
	m_lastCmp.end = SIZE_MAX;
}

void AArch64GenContext_t::call_imm(IMLInstruction* imlInstruction)
{
	const IMLReg result = imlInstruction->op_call_imm.regReturn;
	const bool isResultInX0 = result.IsValid() && result.GetBaseFormat() == IMLRegFormat::I64;
	for (uint32 i = 0; i < 18; i += 2)
		stp(XReg(i), XReg(i + 1), AdrImm(sp, FRAME_GPRS + i * 8));
	mov(TEMP_GPR1.XReg, imlInstruction->op_call_imm.callAddress);
	blr(TEMP_GPR1.XReg);
	if (isResultInX0)
	{
		mov(w0, w0); // the upper half may be anything
		ldr(x1, AdrUimm(sp, FRAME_GPRS + 8));
	}
	for (uint32 i = isResultInX0 ? 2 : 0; i < 18; i += 2)
		ldp(XReg(i), XReg(i + 1), AdrImm(sp, FRAME_GPRS + i * 8));
}

static bool PPCRecompiler_generateAArch64CodeWithJumpSlots(struct PPCRecFunction_t* PPCRecFunction, struct ppcImlGenContext_t* ppcImlGenContext, size_t jumpSlots, bool& jumpsOutOfReach);
static bool PPCRecompiler_generateAArch64CodeInner(struct PPCRecFunction_t* PPCRecFunction, struct ppcImlGenContext_t* ppcImlGenContext);

// xbyak throws on operands it can't encode (an immediate or offset out of range). Losing one function to the interpreter
// is better than the uncaught exception aborting the process (Ninja Gaiden 3: Razor's Edge, right after boot)
bool PPCRecompiler_generateAArch64Code(struct PPCRecFunction_t* PPCRecFunction, struct ppcImlGenContext_t* ppcImlGenContext)
{
	try
	{
		return PPCRecompiler_generateAArch64CodeInner(PPCRecFunction, ppcImlGenContext);
	}
	catch (const std::exception& e)
	{
		static std::atomic<uint32> s_logged = 0;
		if (s_logged.fetch_add(1) < 20)
			ecdLog_log(LogType::Force, "Recompiler: AArch64 code generation for {:08x} failed ({}), function stays interpreted", PPCRecFunction->ppcAddress, e.what());
		return false;
	}
}

static bool PPCRecompiler_generateAArch64CodeInner(struct PPCRecFunction_t* PPCRecFunction, struct ppcImlGenContext_t* ppcImlGenContext)
{
	static const bool s_singleSlotJumps = PerfLog::Tunable("jit_short_jumps", 1) != 0;
	bool jumpsOutOfReach = false;
	if (s_singleSlotJumps)
	{
		if (PPCRecompiler_generateAArch64CodeWithJumpSlots(PPCRecFunction, ppcImlGenContext, 1, jumpsOutOfReach))
			return true;
		if (!jumpsOutOfReach)
			return false;
	}
	return PPCRecompiler_generateAArch64CodeWithJumpSlots(PPCRecFunction, ppcImlGenContext, AArch64GenContext_t::MAX_JUMP_INSTR_COUNT, jumpsOutOfReach);
}

static bool PPCRecompiler_generateAArch64CodeWithJumpSlots(struct PPCRecFunction_t* PPCRecFunction, struct ppcImlGenContext_t* ppcImlGenContext, size_t jumpSlots, bool& jumpsOutOfReach)
{
	AArch64Allocator allocator;
	AArch64GenContext_t aarch64GenContext{&allocator};
	aarch64GenContext.m_jumpSlots = jumpSlots;
	static const bool s_guestPairs = PerfLog::Tunable("jit_guest_pairs", 1) != 0;
	jumpsOutOfReach = false;

	for (IMLSegment* segIt : ppcImlGenContext->segmentList2)
		if (segIt->isEnterable)
			aarch64GenContext.m_entrySegments.emplace(segIt->enterPPCAddress, segIt);

	// generate iml instruction code
	bool codeGenerationFailed = false;
	const auto& segments = ppcImlGenContext->segmentList2;
	const std::vector<uint32> freeGprs = AArch64GenContext_t::findFreeGprs(segments);
	for (size_t segmentIndex = 0; segmentIndex < segments.size(); segmentIndex++)
	{
		if (codeGenerationFailed)
			break;
		IMLSegment* const segIt = segments[segmentIndex];
		aarch64GenContext.m_followingSegment = nullptr;
		for (size_t next = segmentIndex + 1; next < segments.size() && !aarch64GenContext.m_followingSegment; next++)
		{
			if (!segments[next]->imlList.empty())
				aarch64GenContext.m_followingSegment = segments[next];
		}
		aarch64GenContext.flushColdCodeIfFar();
		segIt->x64Offset = aarch64GenContext.getSize();

		aarch64GenContext.storeSegmentStart(segIt);
		aarch64GenContext.setFreeGprs(freeGprs[segmentIndex]);
		aarch64GenContext.m_segmentEnd = segIt->imlList.data() + segIt->imlList.size();
		const IMLInstruction* previousInstruction = nullptr;
		size_t previousCodeStart = aarch64GenContext.getSize();

		for (size_t i = 0; i < segIt->imlList.size(); i++)
		{
			IMLInstruction* imlInstruction = segIt->imlList.data() + i;
			if (imlInstruction->type != IMLType::COMPARE && imlInstruction->type != IMLType::COMPARE_S32 && imlInstruction->type != IMLType::FPR_COMPARE && imlInstruction->type != IMLType::CONDITIONAL_JUMP)
			{
				aarch64GenContext.m_lastCmp.end = SIZE_MAX;
				aarch64GenContext.m_lastFprCmp.end = SIZE_MAX;
				aarch64GenContext.flagsBoolTrackBefore(imlInstruction);
			}
			aarch64GenContext.checkSharedBase(previousInstruction ? *previousInstruction : *imlInstruction, previousCodeStart);
			previousInstruction = imlInstruction;
			previousCodeStart = aarch64GenContext.getSize();
			if ((imlInstruction->type == IMLType::R_NAME || imlInstruction->type == IMLType::NAME_R) && i + 1 < segIt->imlList.size() &&
				aarch64GenContext.statePair(*imlInstruction, imlInstruction[1]))
			{
				i++;
				aarch64GenContext.flagsBoolTrackBefore(imlInstruction + 1);
			}
			else if (s_guestPairs && i + 1 < segIt->imlList.size() && aarch64GenContext.guestPair(*imlInstruction, imlInstruction[1]))
			{
				i++;
				aarch64GenContext.flagsBoolTrackBefore(imlInstruction + 1);
			}
			else if (imlInstruction->type == IMLType::R_NAME)
			{
				aarch64GenContext.r_name(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::NAME_R)
			{
				aarch64GenContext.name_r(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::R_R)
			{
				if (!aarch64GenContext.r_r(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::R_S32)
			{
				if (!aarch64GenContext.r_s32(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::R_R_S32)
			{
				const IMLInstruction* nextInst = (i + 1 < segIt->imlList.size()) ? (segIt->imlList.data() + i + 1) : nullptr;
				if (!aarch64GenContext.r_r_s32(imlInstruction, nextInst))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::R_R_S32_CARRY)
			{
				if (!aarch64GenContext.r_r_s32_carry(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::R_R_R)
			{
				const IMLInstruction* nextInst = (i + 1 < segIt->imlList.size()) ? (segIt->imlList.data() + i + 1) : nullptr;
				if (!aarch64GenContext.r_r_r(imlInstruction, nextInst))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::R_R_R_CARRY)
			{
				if (!aarch64GenContext.r_r_r_carry(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::COMPARE)
			{
				aarch64GenContext.compare(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::COMPARE_S32)
			{
				aarch64GenContext.compare_s32(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::CONDITIONAL_JUMP)
			{
				aarch64GenContext.cjump(imlInstruction, segIt);
			}
			else if (imlInstruction->type == IMLType::JUMP)
			{
				aarch64GenContext.jump(segIt);
			}
			else if (imlInstruction->type == IMLType::CJUMP_CYCLE_CHECK)
			{
				aarch64GenContext.conditionalJumpCycleCheck(segIt);
			}
			else if (imlInstruction->type == IMLType::MACRO)
			{
				if (!aarch64GenContext.macro(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::LOAD)
			{
				if (!aarch64GenContext.load(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::LOAD_INDEXED)
			{
				if (!aarch64GenContext.load(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::STORE)
			{
				if (!aarch64GenContext.store(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::STORE_INDEXED)
			{
				if (!aarch64GenContext.store(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::ATOMIC_CMP_STORE)
			{
				aarch64GenContext.atomic_cmp_store(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::CALL_IMM)
			{
				aarch64GenContext.call_imm(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::NO_OP)
			{
				// no op
			}
			else if (imlInstruction->type == IMLType::FPR_LOAD)
			{
				if (!aarch64GenContext.fpr_load(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::FPR_LOAD_INDEXED)
			{
				if (!aarch64GenContext.fpr_load(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::FPR_STORE)
			{
				if (!aarch64GenContext.fpr_store(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::FPR_STORE_INDEXED)
			{
				if (!aarch64GenContext.fpr_store(imlInstruction))
					codeGenerationFailed = true;
			}
			else if (imlInstruction->type == IMLType::FPR_R_R)
			{
				aarch64GenContext.fpr_r_r(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::FPR_R_R_R)
			{
				aarch64GenContext.fpr_r_r_r(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::FPR_R_R_R_R)
			{
				aarch64GenContext.fpr_r_r_r_r(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::FPR_R)
			{
				aarch64GenContext.fpr_r(imlInstruction);
			}
			else if (imlInstruction->type == IMLType::FPR_COMPARE)
			{
				aarch64GenContext.fpr_compare(imlInstruction);
			}
			else
			{
				codeGenerationFailed = true;
				ecd_assert_suspicious();
				ecdLog_log(LogType::Recompiler, "PPCRecompiler_generateAArch64Code(): Unsupported iml type {}", static_cast<uint32>(imlInstruction->type));
			}
		}
	}

	// handle failed code generation
	if (codeGenerationFailed)
	{
		return false;
	}

	for (size_t i = 0; i < aarch64GenContext.m_coldCode.size(); i++)
		aarch64GenContext.m_coldCode[i]();

	const size_t codeSize = aarch64GenContext.getSize();
	if (!aarch64GenContext.processAllJumps())
	{
		jumpsOutOfReach = true;
		if (jumpSlots >= AArch64GenContext_t::MAX_JUMP_INSTR_COUNT)
			ecdLog_log(LogType::Recompiler, "PPCRecompiler_generateAArch64Code(): some jumps exceeded the +/-128MB offset.");
		return false;
	}
	aarch64GenContext.setSize(codeSize);
	for (auto [address, offset] : aarch64GenContext.m_returnOffsets)
		aarch64GenContext.m_entrySegments[address]->x64Offset = offset;

	// resolve the jumps, keep the buffer writable and try to move the code into the arena
	aarch64GenContext.ready(CodeArray::PROTECT_RW);
	if (void* packed = JitCodeArena::Put(aarch64GenContext.getCode<const void*>(), codeSize))
	{
		PPCRecFunction->x86Code = packed;
		PPCRecFunction->x86Size = codeSize;
		EmuCoreDLinks::Translated(packed, std::move(aarch64GenContext.m_linkSites));
		return true; // the temporary buffer is freed by the CodeGenerator destructor
	}
	aarch64GenContext.setProtectMode(CodeArray::PROTECT_RE);

	// set code
	PPCRecFunction->x86Code = aarch64GenContext.getCode<void*>();
	PPCRecFunction->x86Size = aarch64GenContext.getMaxSize();
	// set free disabled to skip freeing the code from the CodeGenerator destructor
	allocator.setFreeDisabled(true);
	return true;
}

void PPCRecompiler_cleanupAArch64Code(void* code, size_t size)
{
	AArch64Allocator allocator;
	if (allocator.useProtect())
		CodeArray::protect(code, size, CodeArray::PROTECT_RW);
	allocator.free(static_cast<uint32*>(code));
}

void AArch64GenContext_t::enterRecompilerCode()
{
	Label exit;
	static_assert(FRAME_SIZE % 16 == 0);
	sub(sp, sp, FRAME_SIZE);
	adr(x9, exit);
	str(x9, AdrUimm(sp, FRAME_EXIT));
	mov(x9, sp);

	stp(x19, x20, AdrPostImm(x9, 16));
	stp(x21, x22, AdrPostImm(x9, 16));
	stp(x23, x24, AdrPostImm(x9, 16));
	stp(x25, x26, AdrPostImm(x9, 16));
	stp(x27, x28, AdrPostImm(x9, 16));
	stp(x29, x30, AdrPostImm(x9, 16));
	st4((v8.d - v11.d)[0], AdrPostImm(x9, 32));
	st4((v12.d - v15.d)[0], AdrPostImm(x9, 32));
	mov(HCPU_REG, x1); // call argument 2
	mov(PPC_REC_INSTANCE_REG, (uint64)ppcRecompilerInstanceData);
	mov(MEM_BASE_REG, (uint64)memory_base);
	if (PPCRecompilerAArch64_cyclesInRegister())
		ldr(CYCLES_REG.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, remainingCycles)));

	moveHomes(false);

	// branch to recFunc
	br(x0); // call argument 1

	L(exit);
	mov(x9, sp);
	ldp(x19, x20, AdrPostImm(x9, 16));
	ldp(x21, x22, AdrPostImm(x9, 16));
	ldp(x23, x24, AdrPostImm(x9, 16));
	ldp(x25, x26, AdrPostImm(x9, 16));
	ldp(x27, x28, AdrPostImm(x9, 16));
	ldp(x29, x30, AdrPostImm(x9, 16));
	ld4((v8.d - v11.d)[0], AdrPostImm(x9, 32));
	ld4((v12.d - v15.d)[0], AdrPostImm(x9, 32));

	add(sp, sp, FRAME_SIZE);

	ret();
}

void AArch64GenContext_t::leaveRecompilerCode()
{
	moveHomes(true);
	lsr(TARGET.WReg, TARGET.WReg, 1);
	str(TARGET.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, instructionPointer)));
	if (PPCRecompilerAArch64_cyclesInRegister())
		str(CYCLES_REG.WReg, AdrUimm(HCPU_REG, offsetof(PPCInterpreter_t, remainingCycles)));
	ldr(TEMP_GPR1.XReg, AdrUimm(sp, FRAME_EXIT));
	br(TEMP_GPR1.XReg);
}

bool initializedInterfaceFunctions = false;
AArch64GenContext_t enterRecompilerCode_ctx{};

AArch64GenContext_t leaveRecompilerCode_unvisited_ctx{};
AArch64GenContext_t leaveRecompilerCode_visited_ctx{};

void PPCRecompilerAArch64Gen_reportInterfaceFunctionsToPerfLog()
{
	if (!initializedInterfaceFunctions)
		return;
	PerfLog::JitGlue(enterRecompilerCode_ctx.getCode<const void*>(), (uint32)enterRecompilerCode_ctx.getSize(), "enterRecompilerCode");
	PerfLog::JitGlue(leaveRecompilerCode_unvisited_ctx.getCode<const void*>(), (uint32)leaveRecompilerCode_unvisited_ctx.getSize(), "leaveRecompilerCode_unvisited");
	PerfLog::JitGlue(leaveRecompilerCode_visited_ctx.getCode<const void*>(), (uint32)leaveRecompilerCode_visited_ctx.getSize(), "leaveRecompilerCode_visited");
}
void PPCRecompilerAArch64Gen_generateRecompilerInterfaceFunctions()
{
	if (initializedInterfaceFunctions)
		return;
	initializedInterfaceFunctions = true;

	enterRecompilerCode_ctx.enterRecompilerCode();
	enterRecompilerCode_ctx.readyRE();
	PPCRecompiler_enterRecompilerCode = enterRecompilerCode_ctx.getCode<decltype(PPCRecompiler_enterRecompilerCode)>();

	leaveRecompilerCode_unvisited_ctx.leaveRecompilerCode();
	leaveRecompilerCode_unvisited_ctx.readyRE();
	PPCRecompiler_leaveRecompilerCode_unvisited = leaveRecompilerCode_unvisited_ctx.getCode<decltype(PPCRecompiler_leaveRecompilerCode_unvisited)>();

	leaveRecompilerCode_visited_ctx.leaveRecompilerCode();
	leaveRecompilerCode_visited_ctx.readyRE();
	PPCRecompiler_leaveRecompilerCode_visited = leaveRecompilerCode_visited_ctx.getCode<decltype(PPCRecompiler_leaveRecompilerCode_visited)>();
}
