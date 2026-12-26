// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 EmuCore Team
//
// Runs after the register allocation, on host registers.
//
// The allocator splits long ranges and connects the pieces through the guest state: it stores a register and loads the
// same name a few instructions later, often while another host register still holds the value. This pass follows which
// host registers and which names hold the same value, along all paths of the function. A load of a value that is still
// around becomes a move or nothing, a store of what the state already holds is left out, and instructions read the first
// holder of a value rather than a copy. Then everything nobody reads any more is removed: copies, and stores that are
// overwritten before anything outside of this code can see the state.
#include "Cafe/HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "../PPCRecompiler.h"
#include "../PPCRecompilerIml.h"
#include "../BackendAArch64/BackendAArch64.h"
#include "IML.h"

#include <boost/dynamic_bitset.hpp>

namespace
{
	constexpr uint32 REG_COUNT = IMLArchAArch64::PHYSREG_FPR_BASE + IMLArchAArch64::PHYSREG_FPR_COUNT;
	static_assert(REG_COUNT <= 64);
	constexpr uint8 NONE = 0xFF;
	constexpr uint32 MAX_ROUNDS = 12;

	// host and guest code outside of the function may look at the state or at home registers, or change them
	bool IsBarrier(const IMLInstruction& inst)
	{
		return inst.type == IMLType::CALL_IMM || inst.type == IMLType::ATOMIC_CMP_STORE || (inst.type == IMLType::MACRO && inst.operation != IMLOperation::MACRO_COUNT_CYCLES);
	}

	class ReusePass
	{
	public:
		ReusePass(ppcImlGenContext_t& context, uint64 homes) : m_context(context), m_segments(context.segmentList2), m_homes(homes) {}

		void Run()
		{
			m_context.UpdateSegmentIndices();
			NumberNames();
			ReuseValues();
			RemoveDead();
		}

	private:
		// --- names

		void NumberNames()
		{
			for (const IMLSegment* seg : m_segments)
			{
				for (const IMLInstruction& inst : seg->imlList)
				{
					if (inst.type != IMLType::R_NAME && inst.type != IMLType::NAME_R)
						continue;
					const IMLName name = inst.op_r_name.name;
					if (!m_indexOf.try_emplace(name, (uint32)m_isPrivate.size()).second)
						continue;
					m_isPrivate.push_back((name >= PPCREC_NAME_TEMPORARY && name < PPCREC_NAME_R0) || (name >= PPCREC_NAME_TEMPORARY_FPR0 && name < PPCREC_NAME_XER_CA));
				}
			}
			m_nameCount = m_isPrivate.size();
		}

		uint32 IndexOf(const IMLInstruction& inst) const
		{
			return m_indexOf.find(inst.op_r_name.name)->second;
		}

		// --- which registers and names hold the same value

		// REG_COUNT entries: the register this one is a copy of. Then an entry for each name: the register that holds its value
		using Facts = std::vector<uint8>;

		void ReuseValues()
		{
			const Facts nothing(REG_COUNT + m_nameCount, NONE);
			std::vector<Facts> out(m_segments.size());
			std::vector<bool> isVisited(m_segments.size(), false);
			const auto collect = [&](const IMLSegment* seg) {
				if (seg->isEnterable || seg->list_prevSegments.empty())
				{
					m_facts = nothing;
					return;
				}
				bool isFirst = true;
				for (const IMLSegment* prev : seg->list_prevSegments)
				{
					if (!isVisited[prev->momentaryIndex])
						continue;
					const Facts& facts = out[prev->momentaryIndex];
					if (isFirst)
						m_facts = facts;
					else
					{
						for (size_t i = 0; i < m_facts.size(); i++)
							if (m_facts[i] != facts[i])
								m_facts[i] = NONE;
					}
					isFirst = false;
				}
				if (isFirst)
					m_facts = nothing;
			};
			bool isSettled = false;
			for (uint32 round = 0; round < MAX_ROUNDS && !isSettled; round++)
			{
				isSettled = true;
				for (IMLSegment* seg : m_segments)
				{
					collect(seg);
					for (const IMLInstruction& inst : seg->imlList)
					{
						IMLInstruction copy = inst;
						Follow(copy);
					}
					Facts& last = out[seg->momentaryIndex];
					if (isVisited[seg->momentaryIndex] && last == m_facts)
						continue;
					last = m_facts;
					isVisited[seg->momentaryIndex] = true;
					isSettled = false;
				}
			}
			std::vector<Facts> in(m_segments.size());
			for (IMLSegment* seg : m_segments)
			{
				if (isSettled)
					collect(seg);
				else
					m_facts = nothing;
				in[seg->momentaryIndex] = m_facts;
			}
			for (IMLSegment* seg : m_segments)
			{
				m_facts = in[seg->momentaryIndex];
				for (IMLInstruction& inst : seg->imlList)
				{
					if (!Follow(inst))
						inst.make_no_op();
				}
			}
		}

		uint8 Holder(IMLReg reg) const
		{
			const uint8 first = m_facts[reg.GetRegID()];
			return first == NONE ? (uint8)reg.GetRegID() : first;
		}

		void Reuse(IMLReg& reg) const
		{
			if (reg.IsValid())
				reg.SetRegID(Holder(reg));
		}

		void Overwrite(IMLReg reg)
		{
			const uint8 id = (uint8)reg.GetRegID();
			uint8 next = NONE; // takes over what is known about the value
			for (uint32 i = 0; i < REG_COUNT; i++)
			{
				if (m_facts[i] != id)
					continue;
				if (next == NONE)
				{
					next = (uint8)i;
					m_facts[i] = NONE;
				}
				else
					m_facts[i] = next;
			}
			for (size_t i = REG_COUNT; i < m_facts.size(); i++)
				if (m_facts[i] == id)
					m_facts[i] = next;
			m_facts[id] = NONE;
		}

		static bool IsCopy(const IMLInstruction& inst)
		{
			if (inst.type == IMLType::R_R && inst.operation == IMLOperation::OP_ASSIGN)
				return inst.op_r_r.regR.GetRegFormat() == inst.op_r_r.regA.GetRegFormat();
			if (inst.type == IMLType::FPR_R_R && inst.operation == IMLOperation::OP_FPR_ASSIGN)
				return inst.op_fpr_r_r.regR.GetRegFormat() == inst.op_fpr_r_r.regA.GetRegFormat();
			return false;
		}

		// false: the instruction changes nothing
		bool Follow(IMLInstruction& inst)
		{
			if (IsBarrier(inst))
			{
				std::fill(m_facts.begin(), m_facts.end(), NONE);
				return true;
			}
			ReuseOperands(inst);
			if (inst.type == IMLType::NAME_R)
			{
				uint8& holder = m_facts[REG_COUNT + IndexOf(inst)];
				const uint8 reg = Holder(inst.op_r_name.regR);
				if (holder == reg)
					return false;
				holder = reg;
				return true;
			}
			if (inst.type == IMLType::R_NAME)
			{
				const IMLReg reg = inst.op_r_name.regR;
				const uint32 index = REG_COUNT + IndexOf(inst);
				const uint8 holder = m_facts[index];
				if (holder == NONE)
				{
					Overwrite(reg);
					m_facts[index] = (uint8)reg.GetRegID();
					return true;
				}
				if (holder == Holder(reg))
					return false;
				IMLReg source = reg;
				source.SetRegID(holder);
				if (reg.GetBaseFormat() == IMLRegFormat::F64)
					inst.make_fpr_r_r(IMLOperation::OP_FPR_ASSIGN, reg, source);
				else
					inst.make_r_r(IMLOperation::OP_ASSIGN, reg, source);
			}
			if (IsCopy(inst))
			{
				const IMLReg reg = inst.type == IMLType::R_R ? inst.op_r_r.regR : inst.op_fpr_r_r.regR;
				const IMLReg source = inst.type == IMLType::R_R ? inst.op_r_r.regA : inst.op_fpr_r_r.regA;
				if (Holder(source) == Holder(reg))
					return false;
				Overwrite(reg);
				m_facts[reg.GetRegID()] = Holder(source);
				return true;
			}
			IMLUsedRegisters used;
			inst.CheckRegisterUsage(&used);
			used.ForEachWrittenGPR([&](IMLReg reg) { Overwrite(reg); });
			return true;
		}

		void ReuseOperands(IMLInstruction& inst) const
		{
			switch (inst.type)
			{
			case IMLType::NAME_R:
				Reuse(inst.op_r_name.regR);
				break;
			case IMLType::R_R:
				Reuse(inst.op_r_r.regA);
				break;
			case IMLType::R_R_S32:
				Reuse(inst.op_r_r_s32.regA);
				break;
			case IMLType::R_R_S32_CARRY:
				Reuse(inst.op_r_r_s32_carry.regA);
				break;
			case IMLType::R_R_R:
				Reuse(inst.op_r_r_r.regA);
				Reuse(inst.op_r_r_r.regB);
				break;
			case IMLType::R_R_R_CARRY:
				Reuse(inst.op_r_r_r_carry.regA);
				Reuse(inst.op_r_r_r_carry.regB);
				break;
			case IMLType::COMPARE:
				Reuse(inst.op_compare.regA);
				Reuse(inst.op_compare.regB);
				break;
			case IMLType::COMPARE_S32:
				Reuse(inst.op_compare_s32.regA);
				break;
			case IMLType::STORE:
			case IMLType::STORE_INDEXED:
			case IMLType::FPR_STORE:
			case IMLType::FPR_STORE_INDEXED:
				Reuse(inst.op_storeLoad.registerData);
				[[fallthrough]];
			case IMLType::LOAD:
			case IMLType::LOAD_INDEXED:
			case IMLType::FPR_LOAD:
			case IMLType::FPR_LOAD_INDEXED:
				Reuse(inst.op_storeLoad.registerMem);
				if (inst.type == IMLType::STORE_INDEXED || inst.type == IMLType::FPR_STORE_INDEXED || inst.type == IMLType::LOAD_INDEXED || inst.type == IMLType::FPR_LOAD_INDEXED)
					Reuse(inst.op_storeLoad.registerMem2);
				break;
			case IMLType::FPR_R_R:
				Reuse(inst.op_fpr_r_r.regA);
				break;
			case IMLType::FPR_R_R_R:
				Reuse(inst.op_fpr_r_r_r.regA);
				Reuse(inst.op_fpr_r_r_r.regB);
				break;
			case IMLType::FPR_R_R_R_R:
				Reuse(inst.op_fpr_r_r_r_r.regA);
				Reuse(inst.op_fpr_r_r_r_r.regB);
				Reuse(inst.op_fpr_r_r_r_r.regC);
				break;
			case IMLType::FPR_COMPARE:
				Reuse(inst.op_fpr_compare.regA);
				Reuse(inst.op_fpr_compare.regB);
				break;
			default:
				break;
			}
		}

		// --- what nobody reads

		struct Live
		{
			uint64 regs{};
			boost::dynamic_bitset<uint64> names;

			bool operator==(const Live&) const = default;
		};

		void RemoveDead()
		{
			Live everything;
			everything.regs = m_homes;
			everything.names.resize(m_nameCount);
			for (size_t i = 0; i < m_nameCount; i++)
				everything.names[i] = !m_isPrivate[i];
			Live nothing;
			nothing.names.resize(m_nameCount);
			std::vector<Live> atStart(m_segments.size(), nothing);
			const auto collect = [&](IMLSegment* seg) {
				Live live = nothing;
				IMLSegment* const taken = seg->GetBranchTaken();
				IMLSegment* const notTaken = seg->GetBranchNotTaken();
				if (seg->nextSegmentIsUncertain || (!taken && !notTaken))
					live = everything;
				for (const IMLSegment* next : {taken, notTaken})
				{
					if (!next)
						continue;
					live.regs |= atStart[next->momentaryIndex].regs;
					live.names |= atStart[next->momentaryIndex].names;
				}
				return live;
			};
			bool isChanged = true;
			while (isChanged)
			{
				isChanged = false;
				for (size_t i = m_segments.size(); i-- > 0;)
				{
					Live live = collect(m_segments[i]);
					const auto& list = m_segments[i]->imlList;
					for (size_t k = list.size(); k-- > 0;)
						Uncover(list[k], live, everything);
					if (live == atStart[i])
						continue;
					atStart[i] = std::move(live);
					isChanged = true;
				}
			}
			for (IMLSegment* seg : m_segments)
			{
				Live live = collect(seg);
				for (size_t k = seg->imlList.size(); k-- > 0;)
				{
					if (!Uncover(seg->imlList[k], live, everything))
						seg->imlList[k].make_no_op();
				}
				std::erase_if(seg->imlList, [](const IMLInstruction& inst) { return inst.type == IMLType::NO_OP; });
				if (seg->imlList.empty())
					seg->imlList.emplace_back().make_no_op();
			}
		}

		// from what is needed after the instruction to what is needed before it. False: nobody needs what it does
		bool Uncover(const IMLInstruction& inst, Live& live, const Live& everything) const
		{
			if (inst.type == IMLType::NO_OP)
				return true;
			if (inst.type == IMLType::NAME_R)
			{
				const uint32 index = IndexOf(inst);
				if (!live.names[index])
					return false;
				live.names[index] = false;
				live.regs |= Bit(inst.op_r_name.regR);
				return true;
			}
			if (inst.type == IMLType::R_NAME)
			{
				if (!(live.regs & Bit(inst.op_r_name.regR)))
					return false;
				live.regs &= ~Bit(inst.op_r_name.regR);
				live.names[IndexOf(inst)] = true;
				return true;
			}
			IMLUsedRegisters used;
			inst.CheckRegisterUsage(&used);
			uint64 written = 0;
			used.ForEachWrittenGPR([&](IMLReg reg) { written |= Bit(reg); });
			if (!inst.HasSideEffects() && (written & live.regs) == 0)
				return false;
			live.regs &= ~written;
			used.ForEachReadGPR([&](IMLReg reg) { live.regs |= Bit(reg); });
			if (IsBarrier(inst))
			{
				live.regs |= m_homes;
				live.names |= everything.names;
			}
			return true;
		}

		static uint64 Bit(IMLReg reg)
		{
			return uint64(1) << reg.GetRegID();
		}

		ppcImlGenContext_t& m_context;
		std::vector<IMLSegment*>& m_segments;
		const uint64 m_homes;
		std::unordered_map<IMLName, uint32> m_indexOf;
		std::vector<bool> m_isPrivate; // names only this function knows
		size_t m_nameCount{};
		Facts m_facts;
	};
}

void IMLOptimizer_ReuseRegisters(ppcImlGenContext_t& ppcImlGenContext, uint64 homes)
{
	ReusePass(ppcImlGenContext, homes).Run();
}
