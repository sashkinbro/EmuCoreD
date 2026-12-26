// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 EmuCore Team
//
// Keeps single precision values single.
//
// The console holds every float register as a double. Games calculate almost only with singles, so each value that came
// from memory was widened, each result rounded and widened again, and each value on its way to memory narrowed. Here
// every half of a float register gets a second virtual register that holds the value as a single. A value that is known
// to be single lives there, and the double is only made where something needs it: an operation on doubles, or the code
// outside of the function, which finds doubles in the guest state.
//
// One operation on singles gives the same bits as the operation on doubles followed by the rounding, because a double has
// more than twice the digits (2 * 24 + 2 <= 53). For multiply-add it is closer to the console: rounded once, not twice.
//
// A loop can also be entered at its start, when the time slice has ended there before. The guest state then holds what the
// loop itself has left, so what is single on all other ways is single there as well, and that entry only narrows it. Without
// this nothing would be known to be single in any loop.
#include "Cafe/HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "../PPCRecompiler.h"
#include "../PPCRecompilerIml.h"
#include "IML.h"

bool IMLSingles_IsOn()
{
	static const bool s_on = IMLAbi_IsOn() && PerfLog::Tunable("jit_singles", 1) != 0;
	return s_on;
}

namespace
{
	using SlotBits = unsigned __int128;
	constexpr sint32 GUEST_SLOTS = 64; // ps0 and ps1 of every register, ps1 is odd
	constexpr sint32 SLOT_COUNT = GUEST_SLOTS + 8; // and the temporaries

	constexpr SlotBits Bit(sint32 slot)
	{
		return SlotBits(1) << slot;
	}

	// what is known about the values at one place of the code. At least one of single and wide is set for each slot
	struct State
	{
		SlotBits single; // the value is a single, in the second register
		SlotBits wide;	 // the double is in the usual register
		SlotBits likePs0; // ps1 only: the same single as ps0, and only ps0 has it

		bool operator==(const State&) const = default;
	};

	class SinglesPass
	{
	public:
		explicit SinglesPass(ppcImlGenContext_t& context) : m_context(context), m_segments(context.segmentList2) {}

		void Run()
		{
			MapRegisters();
			if (!IsWorthIt())
				return;
			IMLOptimizer_ComputeRegisterNeeds(m_context, m_needs); // also numbers the segments
			FindTrustedEntries();
			for (sint32 slot = 0; slot < SLOT_COUNT; slot++)
			{
				if (m_wide[slot].IsValid())
					m_narrow[slot] = AsSingle(PPCRecompilerImlGen_LookupReg(&m_context, PPCREC_NAME_FPR_SINGLE + slot, IMLRegFormat::F64));
			}
			m_in.assign(m_segments.size(), State{});
			m_out.assign(m_segments.size(), State{~SlotBits(0), ~SlotBits(0), ~SlotBits(0)});
			Settle(true);  // which values are single everywhere
			Settle(false); // where the doubles are, with that known
			m_isRewriting = true;
			for (size_t i = 0; i < m_segments.size(); i++)
				Rewrite(i);
		}

	private:
		static IMLReg AsSingle(IMLReg reg)
		{
			return IMLReg(IMLRegFormat::F64, IMLRegFormat::F32, 0, reg.GetRegID());
		}

		void MapRegisters()
		{
			m_slotOf.assign((size_t)m_context.GetMaxRegId() + 1, -1);
			for (const auto& [name, reg] : m_context.mappedRegs)
			{
				sint32 slot = -1;
				if (name >= PPCREC_NAME_FPR_HALF && name < PPCREC_NAME_FPR_HALF + GUEST_SLOTS)
					slot = name - PPCREC_NAME_FPR_HALF;
				else if (name >= PPCREC_NAME_TEMPORARY_FPR0 && name < PPCREC_NAME_TEMPORARY_FPR0 + SLOT_COUNT - GUEST_SLOTS)
					slot = GUEST_SLOTS + name - PPCREC_NAME_TEMPORARY_FPR0;
				if (slot < 0)
					continue;
				m_slotOf[reg.GetRegID()] = (sint8)slot;
				m_wide[slot] = reg;
			}
		}

		// something has to make a single
		bool IsWorthIt() const
		{
			for (const IMLSegment* seg : m_segments)
			{
				for (const IMLInstruction& inst : seg->imlList)
				{
					if ((inst.type == IMLType::FPR_LOAD || inst.type == IMLType::FPR_LOAD_INDEXED) && inst.op_storeLoad.mode == PPCREC_FPR_LD_MODE_SINGLE)
						return true;
					if ((inst.type == IMLType::FPR_R || inst.type == IMLType::FPR_R_R) &&
						(inst.operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM || inst.operation == IMLOperation::OP_FPR_LOAD_ONE))
						return true;
				}
			}
			return false;
		}

		// The entries behind which a loop goes on. The start of a loop may also be the target of a jump table, which nobody
		// sees here, or be reached by nothing else: then its entry is one like any other
		void FindTrustedEntries()
		{
			static const bool s_on = PerfLog::Tunable("jit_loop_singles", 1) != 0;
			m_isTrustedEntry.assign(m_segments.size(), false);
			if (!s_on)
				return;
			std::vector<const IMLSegment*> open;
			std::vector<bool> isReached(m_segments.size(), false);
			for (const IMLSegment* seg : m_segments)
			{
				if (!seg->imlList.empty())
				{
					const IMLInstruction& last = seg->imlList.back();
					if (last.type == IMLType::MACRO && last.operation == IMLOperation::MACRO_B_TO_REG && last.op_macro.param == 0 && last.op_macro.param2 == 0)
						return;
				}
				if (seg->isResumeEntry || (!seg->isEnterable && !seg->list_prevSegments.empty()))
					continue;
				isReached[seg->momentaryIndex] = true;
				open.push_back(seg);
			}
			while (!open.empty())
			{
				const IMLSegment* seg = open.back();
				open.pop_back();
				for (const IMLSegment* next : {seg->nextSegmentBranchNotTaken, seg->nextSegmentBranchTaken})
				{
					if (!next || isReached[next->momentaryIndex])
						continue;
					isReached[next->momentaryIndex] = true;
					open.push_back(next);
				}
			}
			for (const IMLSegment* seg : m_segments)
				m_isTrustedEntry[seg->momentaryIndex] = seg->isResumeEntry && seg->nextSegmentBranchTaken && isReached[seg->nextSegmentBranchTaken->momentaryIndex];
		}

		sint32 SlotOf(IMLReg reg) const
		{
			if (!reg.IsValid() || reg.GetBaseFormat() != IMLRegFormat::F64 || reg.GetRegID() >= m_slotOf.size())
				return -1;
			return m_slotOf[reg.GetRegID()];
		}

		void Settle(bool singlesOnly)
		{
			m_isVisited.assign(m_segments.size(), false);
			bool isChanged = true;
			while (isChanged)
			{
				isChanged = false;
				for (size_t i = 0; i < m_segments.size(); i++)
				{
					const IMLSegment* seg = m_segments[i];
					State in{0, ~SlotBits(0), 0};
					if (!seg->isEnterable && !seg->list_prevSegments.empty())
					{
						in = {~SlotBits(0), ~SlotBits(0), ~SlotBits(0)};
						for (const IMLSegment* prev : seg->list_prevSegments)
						{
							if (m_isTrustedEntry[prev->momentaryIndex])
								continue;
							const State& out = m_out[prev->momentaryIndex];
							in.single &= out.single;
							in.wide &= out.wide;
							in.likePs0 &= out.likePs0;
						}
						if (!singlesOnly)
							in.single = m_in[i].single;
						in.wide |= ~in.single; // the segments before this one widen it
						in.likePs0 &= in.single;
					}
					if (m_isVisited[i] && in == m_in[i])
						continue;
					m_isVisited[i] = true;
					m_state = in;
					for (size_t k = 0; k < seg->imlList.size(); k++)
						Step(*seg, k, seg->imlList[k]);
					m_in[i] = in;
					if (singlesOnly) // the rest is not final yet
						m_state.wide = m_state.likePs0 = ~SlotBits(0);
					if (m_state == m_out[i])
						continue;
					m_out[i] = m_state;
					isChanged = true;
				}
			}
		}

		void Rewrite(size_t index)
		{
			IMLSegment* seg = m_segments[index];
			m_new.clear();
			m_state = m_in[index];
			const size_t count = seg->imlList.size();
			const bool hasSuffix = seg->HasSuffixInstruction();
			for (size_t k = 0; k < count; k++)
			{
				if (hasSuffix && k + 1 == count)
					PrepareExits(*seg);
				IMLInstruction inst = seg->imlList[k];
				Step(*seg, k, inst);
				if (inst.type != IMLType::NO_OP)
					m_new.push_back(inst);
			}
			if (!hasSuffix)
				PrepareExits(*seg);
			if (m_new.empty())
				Emit().make_no_op();
			seg->imlList.assign(m_new.begin(), m_new.end());
		}

		// the code after this segment finds each value where it looks for it
		void PrepareExits(const IMLSegment& seg)
		{
			const auto widen = [&](SlotBits slots, const IMLRASegmentRegisterBits& needs, size_t row) {
				slots &= m_state.single & ~m_state.wide;
				for (sint32 slot = 0; slots >> slot; slot++)
				{
					if ((slots & Bit(slot)) && m_wide[slot].IsValid() && needs.Has(row, m_wide[slot].GetRegID()))
						NeedWide(slot);
				}
			};
			const auto connect = [&](const IMLSegment* next) {
				if (!next)
					return;
				const State& in = m_in[next->momentaryIndex];
				widen(~in.single, m_needs.atStart, next->momentaryIndex);
				if (m_isTrustedEntry[seg.momentaryIndex])
				{
					for (sint32 slot = 0; slot < GUEST_SLOTS; slot++)
					{
						// where ps1 is like ps0, the loop reads ps0 for both
						const bool forPs1 = (slot & 1) == 0 && (in.likePs0 & Bit(slot + 1)) && IsNeeded(next, slot + 1);
						const bool isLikePs0 = (slot & 1) != 0 && (in.likePs0 & Bit(slot));
						if ((in.single & Bit(slot)) == 0 || isLikePs0 || !(IsNeeded(next, slot) || forPs1))
							continue;
						Emit().make_fpr_r_r(IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM, m_narrow[slot], m_wide[IsNeeded(next, slot) ? slot : slot + 1]); // only what is needed is in the guest state
					}
					return;
				}
				const SlotBits alone = in.single & ~in.likePs0 & m_state.likePs0;
				for (sint32 slot = 1; alone >> slot; slot += 2)
				{
					if ((alone & Bit(slot)) && m_wide[slot].IsValid() && m_needs.atStart.Has(next->momentaryIndex, m_wide[slot].GetRegID()))
						SeparateFromPs0(slot);
				}
			};
			if (seg.nextSegmentIsUncertain || (!seg.nextSegmentBranchNotTaken && !seg.nextSegmentBranchTaken))
				widen(~SlotBits(0), m_needs.atEnd, seg.momentaryIndex);
			connect(seg.nextSegmentBranchNotTaken);
			connect(seg.nextSegmentBranchTaken);
		}

		bool IsNeeded(const IMLSegment* next, sint32 slot) const
		{
			return m_wide[slot].IsValid() && m_needs.atStart.Has(next->momentaryIndex, m_wide[slot].GetRegID());
		}

		bool IsSingle(IMLReg reg) const
		{
			const sint32 slot = SlotOf(reg);
			return slot >= 0 && (m_state.single & Bit(slot));
		}

		// the register to read a single from
		IMLReg SingleOf(IMLReg reg) const
		{
			const sint32 slot = SlotOf(reg);
			return m_narrow[(m_state.likePs0 & Bit(slot)) ? slot - 1 : slot];
		}

		IMLInstruction& Emit()
		{
			if (!m_isRewriting)
				return m_scratch;
			return m_new.emplace_back();
		}

		void NeedWide(sint32 slot)
		{
			if (m_state.wide & Bit(slot))
				return;
			if ((m_state.likePs0 & Bit(slot)) && (m_state.wide & Bit(slot - 1)))
				Emit().make_fpr_r_r(IMLOperation::OP_FPR_ASSIGN, m_wide[slot], m_wide[slot - 1]);
			else
				Emit().make_fpr_r_r(IMLOperation::OP_FPR_EXPAND_F32_TO_F64, m_wide[slot], SingleOf(m_wide[slot]));
			m_state.wide |= Bit(slot);
		}

		void NeedWide(IMLReg reg)
		{
			if (const sint32 slot = SlotOf(reg); slot >= 0)
				NeedWide(slot);
		}

		void SeparateFromPs0(sint32 slot)
		{
			if ((m_state.likePs0 & Bit(slot)) == 0)
				return;
			Emit().make_fpr_r_r(IMLOperation::OP_FPR_ASSIGN, m_narrow[slot], m_narrow[slot - 1]);
			m_state.likePs0 &= ~Bit(slot);
		}

		// the instruction gives this register a new value. What it reads has to be settled already
		void BeforeWrite(sint32 slot)
		{
			if (slot < GUEST_SLOTS && (slot & 1) == 0)
				SeparateFromPs0(slot + 1);
			m_state.likePs0 &= ~Bit(slot);
		}

		IMLReg WriteSingle(IMLReg reg)
		{
			const sint32 slot = SlotOf(reg);
			BeforeWrite(slot);
			m_state.single |= Bit(slot);
			m_state.wide &= ~Bit(slot);
			return m_narrow[slot];
		}

		void WriteWide(IMLReg reg)
		{
			const sint32 slot = SlotOf(reg);
			if (slot < 0)
				return;
			BeforeWrite(slot);
			m_state.single &= ~Bit(slot);
			m_state.wide |= Bit(slot);
		}

		// true if the result is rounded to a single before anything looks at it
		static bool IsRoundedAfter(const IMLSegment& seg, size_t index, IMLReg reg)
		{
			const IMLRegID id = reg.GetRegID();
			for (size_t i = index + 1; i < seg.imlList.size() && i < index + 12; i++)
			{
				const IMLInstruction& inst = seg.imlList[i];
				if (inst.type == IMLType::FPR_R && inst.operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM && inst.op_fpr_r.regR.GetRegID() == id)
					return true;
				IMLUsedRegisters used;
				inst.CheckRegisterUsage(&used);
				bool isUsed = false;
				used.ForEachAccessedGPR([&](IMLReg other, bool) { isUsed |= other.GetRegID() == id; });
				if (isUsed)
					return false;
			}
			return false;
		}

		void Copy(IMLInstruction& inst, IMLReg to, IMLReg from)
		{
			const sint32 toSlot = SlotOf(to), fromSlot = SlotOf(from);
			if (toSlot == fromSlot)
			{
				inst.make_no_op();
				return;
			}
			if (toSlot < GUEST_SLOTS && (toSlot & 1) != 0 && fromSlot == toSlot - 1)
			{
				m_state.single |= Bit(toSlot);
				m_state.wide &= ~Bit(toSlot);
				m_state.likePs0 |= Bit(toSlot);
				inst.make_no_op();
				return;
			}
			const IMLReg source = SingleOf(from);
			if (source == m_narrow[toSlot]) // ps0 = ps1, which is the same already
			{
				m_state.single |= Bit(toSlot);
				inst.make_no_op();
				return;
			}
			inst.make_fpr_r_r(IMLOperation::OP_FPR_ASSIGN, WriteSingle(to), source);
		}

		// Follows one instruction and turns it into the version for singles where possible. Only the first pass over the code
		// decides what is single, so that must not depend on wide or likePs0.
		void Step(const IMLSegment& seg, size_t index, const IMLInstruction& original)
		{
			m_scratchInst = original;
			Step(seg, index, m_scratchInst);
		}

		void Step(const IMLSegment& seg, size_t index, IMLInstruction& inst)
		{
			using enum IMLOperation;
			switch (inst.type)
			{
			case IMLType::FPR_LOAD:
			case IMLType::FPR_LOAD_INDEXED:
				if (inst.op_storeLoad.mode == PPCREC_FPR_LD_MODE_SINGLE && SlotOf(inst.op_storeLoad.registerData) >= 0)
				{
					inst.op_storeLoad.registerData = WriteSingle(inst.op_storeLoad.registerData);
					inst.op_storeLoad.flags2.notExpanded = true;
					return;
				}
				break;
			case IMLType::FPR_STORE:
			case IMLType::FPR_STORE_INDEXED:
				if ((inst.op_storeLoad.mode == PPCREC_FPR_ST_MODE_SINGLE || inst.op_storeLoad.mode == PPCREC_FPR_ST_MODE_SINGLE_FTZ) && IsSingle(inst.op_storeLoad.registerData))
				{
					inst.op_storeLoad.registerData = SingleOf(inst.op_storeLoad.registerData);
					inst.op_storeLoad.flags2.notExpanded = true;
					return;
				}
				break;
			case IMLType::FPR_COMPARE:
				if (IsSingle(inst.op_fpr_compare.regA) && IsSingle(inst.op_fpr_compare.regB))
				{
					inst.op_fpr_compare.regA = SingleOf(inst.op_fpr_compare.regA);
					inst.op_fpr_compare.regB = SingleOf(inst.op_fpr_compare.regB);
					return;
				}
				break;
			case IMLType::FPR_R:
			{
				const IMLReg reg = inst.op_fpr_r.regR;
				if (SlotOf(reg) < 0)
					break;
				if (inst.operation == OP_FPR_LOAD_ONE)
				{
					inst.op_fpr_r.regR = WriteSingle(reg);
					return;
				}
				if (inst.operation == OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM)
				{
					if (IsSingle(reg))
						inst.make_no_op();
					else
						inst.make_fpr_r_r(OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM, WriteSingle(reg), reg);
					return;
				}
				if (IsSingle(reg) && (inst.operation == OP_FPR_NEGATE || inst.operation == OP_FPR_ABS || inst.operation == OP_FPR_NEGATIVE_ABS))
				{
					const IMLOperation operation = inst.operation;
					const IMLReg source = SingleOf(reg);
					inst.make_fpr_r_r(operation, WriteSingle(reg), source);
					return;
				}
				break;
			}
			case IMLType::FPR_R_R:
				if (StepTwo(seg, index, inst))
					return;
				break;
			case IMLType::FPR_R_R_R:
			{
				auto& op = inst.op_fpr_r_r_r;
				if (IsSingle(op.regA) && IsSingle(op.regB) && IsRoundedAfter(seg, index, op.regR))
				{
					op.regA = SingleOf(op.regA);
					op.regB = SingleOf(op.regB);
					op.regR = WriteSingle(op.regR);
					return;
				}
				break;
			}
			case IMLType::FPR_R_R_R_R:
			{
				auto& op = inst.op_fpr_r_r_r_r;
				const bool isSelect = inst.operation == OP_FPR_SELECT;
				const bool isConditionSingle = IsSingle(op.regA);
				if (IsSingle(op.regB) && IsSingle(op.regC) && (isSelect || (isConditionSingle && IsRoundedAfter(seg, index, op.regR))))
				{
					if (isConditionSingle)
						op.regA = SingleOf(op.regA);
					op.regB = SingleOf(op.regB);
					op.regC = SingleOf(op.regC);
					op.regR = WriteSingle(op.regR);
					return;
				}
				if (isSelect && isConditionSingle)
				{
					op.regA = SingleOf(op.regA);
					NeedWide(op.regB);
					NeedWide(op.regC);
					WriteWide(op.regR);
					return;
				}
				break;
			}
			default:
				break;
			}
			// works with doubles, or not with floats at all
			IMLUsedRegisters used;
			inst.CheckRegisterUsage(&used);
			used.ForEachReadGPR([&](IMLReg reg) { NeedWide(reg); });
			used.ForEachWrittenGPR([&](IMLReg reg) { WriteWide(reg); });
		}

		bool StepTwo(const IMLSegment& seg, size_t index, IMLInstruction& inst)
		{
			using enum IMLOperation;
			const IMLOperation operation = inst.operation;
			const IMLReg regR = inst.op_fpr_r_r.regR, regA = inst.op_fpr_r_r.regA;
			switch (operation)
			{
			case OP_FPR_ASSIGN:
				if (!IsSingle(regA))
					return false;
				Copy(inst, regR, regA);
				return true;
			case OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM:
				if (IsSingle(regA))
					Copy(inst, regR, regA);
				else
					inst.make_fpr_r_r(operation, WriteSingle(regR), regA);
				return true;
			case OP_FPR_NEGATE:
			case OP_FPR_ABS:
			case OP_FPR_NEGATIVE_ABS:
			{
				if (!IsSingle(regA))
					return false;
				const IMLReg source = SingleOf(regA);
				inst.make_fpr_r_r(operation, WriteSingle(regR), source);
				return true;
			}
			case OP_FPR_ADD:
			case OP_FPR_SUB:
			case OP_FPR_MULTIPLY:
			case OP_FPR_DIVIDE:
			{
				if (!IsSingle(regR) || !IsSingle(regA) || !IsRoundedAfter(seg, index, regR))
					return false;
				const IMLReg first = SingleOf(regR), second = SingleOf(regA);
				inst.make_fpr_r_r_r(operation, WriteSingle(regR), first, second);
				return true;
			}
			case OP_FPR_FLOAT_TO_INT:
				if (!IsSingle(regA))
					return false;
				inst.op_fpr_r_r.regA = SingleOf(regA);
				return true;
			case OP_FPR_INT_TO_FLOAT:
				if (!IsRoundedAfter(seg, index, regR))
					return false;
				inst.op_fpr_r_r.regR = WriteSingle(regR);
				return true;
			case OP_FPR_BITCAST_INT_TO_FLOAT:
				if (regA.GetRegFormat() != IMLRegFormat::I32)
					return false;
				inst.op_fpr_r_r.regR = WriteSingle(regR);
				return true;
			default:
				return false;
			}
		}

		ppcImlGenContext_t& m_context;
		std::vector<IMLSegment*>& m_segments;
		std::vector<sint8> m_slotOf; // by register id
		IMLReg m_wide[SLOT_COUNT];
		IMLReg m_narrow[SLOT_COUNT];
		IMLRegisterNeeds m_needs;
		std::vector<State> m_in, m_out;
		State m_state{};
		std::vector<bool> m_isVisited, m_isTrustedEntry;
		bool m_isRewriting{};
		std::vector<IMLInstruction> m_new;
		IMLInstruction m_scratch, m_scratchInst;
	};
} // namespace

void IMLOptimizer_KeepSingles(ppcImlGenContext_t& ppcImlGenContext)
{
	SinglesPass(ppcImlGenContext).Run();
}

// A single that is loaded only to be stored somewhere else keeps the byte order of the console on the way
void IMLOptimizer_CopySinglesAsTheyAre(ppcImlGenContext_t& ppcImlGenContext)
{
	constexpr size_t MAX_DISTANCE = 48;
	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
	{
		auto& list = seg->imlList;
		for (size_t i = 0; i < list.size(); i++)
		{
			if ((list[i].type != IMLType::FPR_LOAD && list[i].type != IMLType::FPR_LOAD_INDEXED) || !list[i].op_storeLoad.flags2.notExpanded || !list[i].op_storeLoad.flags2.swapEndian)
				continue;
			const IMLReg reg = list[i].op_storeLoad.registerData;
			size_t storeCount = 0, end = i + 1;
			bool isReplaced = false;
			for (; end < list.size() && end < i + MAX_DISTANCE; end++)
			{
				const IMLInstruction& inst = list[end];
				if (inst.IsSuffixInstruction())
					break;
				if ((inst.type == IMLType::FPR_STORE || inst.type == IMLType::FPR_STORE_INDEXED) && inst.op_storeLoad.registerData == reg)
				{
					storeCount++;
					continue;
				}
				IMLUsedRegisters used;
				inst.CheckRegisterUsage(&used);
				bool isRead = false;
				used.ForEachReadGPR([&](IMLReg other) { isRead |= other.GetRegID() == reg.GetRegID(); });
				if (isRead)
					break;
				isReplaced = used.IsWrittenByRegId(reg.GetRegID());
				if (isReplaced)
					break;
			}
			if (storeCount == 0)
				continue;
			list[i].op_storeLoad.flags2.swapEndian = false;
			for (size_t k = i + 1; k < end; k++)
			{
				if ((list[k].type == IMLType::FPR_STORE || list[k].type == IMLType::FPR_STORE_INDEXED) && list[k].op_storeLoad.registerData == reg)
					list[k].op_storeLoad.flags2.swapEndian = false;
			}
			if (isReplaced)
				continue;
			// what comes later wants the usual order
			IMLInstruction swap;
			swap.make_fpr_r_r(IMLOperation::OP_ENDIAN_SWAP, reg, reg);
			list.insert(list.begin() + end, swap);
		}
	}
}
