#include "Cafe/HW/Espresso/Interpreter/PPCInterpreterInternal.h"
#include "Cafe/HW/Espresso/Recompiler/IML/IML.h"
#include "Cafe/HW/Espresso/Recompiler/BackendAArch64/BackendAArch64.h"
#include "Cafe/HW/Espresso/Recompiler/IML/IMLInstruction.h"
#include "Cafe/HW/Latte/Core/LattePerfLog.h"

#include "../PPCRecompiler.h"
#include "../PPCRecompilerIml.h"

#include "Common/FileStream.h"

#include <boost/container/static_vector.hpp>
#include <boost/container/small_vector.hpp>
#include <boost/dynamic_bitset.hpp>

IMLReg _FPRRegFromID(IMLRegID regId)
{
	return IMLReg(IMLRegFormat::F64, IMLRegFormat::F64, 0, regId);
}

void PPCRecompiler_optimizeDirectFloatCopiesScanForward(ppcImlGenContext_t* ppcImlGenContext, IMLSegment* imlSegment, sint32 imlIndexLoad, IMLReg fprReg)
{
	IMLRegID fprIndex = fprReg.GetRegID();

	IMLInstruction* imlInstructionLoad = imlSegment->imlList.data() + imlIndexLoad;
	if (imlInstructionLoad->op_storeLoad.flags2.notExpanded)
		return;
	boost::container::static_vector<sint32, 4> trackedMoves; // only track up to 4 copies
	IMLUsedRegisters registersUsed;
	sint32 scanRangeEnd = std::min<sint32>(imlIndexLoad + 25, imlSegment->imlList.size()); // don't scan too far (saves performance and also the chances we can merge the load+store become low at high distances)
	bool foundMatch = false;
	sint32 lastStore = -1;
	for (sint32 i = imlIndexLoad + 1; i < scanRangeEnd; i++)
	{
		IMLInstruction* imlInstruction = imlSegment->imlList.data() + i;
		if (imlInstruction->IsSuffixInstruction())
			break;
		// check if FPR is stored
		if ((imlInstruction->type == IMLType::FPR_STORE || imlInstruction->type == IMLType::FPR_STORE_INDEXED) &&
			(imlInstruction->op_storeLoad.mode == PPCREC_FPR_ST_MODE_SINGLE || imlInstruction->op_storeLoad.mode == PPCREC_FPR_ST_MODE_SINGLE_FTZ))
		{
			if (imlInstruction->op_storeLoad.registerData.GetRegID() == fprIndex)
			{
				if (foundMatch == false)
				{
					// flag the load-single instruction as "don't expand" (leave single value as-is)
					imlInstructionLoad->op_storeLoad.flags2.notExpanded = true;
				}
				// also set the flag for the store instruction
				IMLInstruction* imlInstructionStore = imlInstruction;
				imlInstructionStore->op_storeLoad.flags2.notExpanded = true;

				foundMatch = true;
				lastStore = i + 1;

				continue;
			}
		}
		// if the FPR is copied then keep track of it. We can expand the copies instead of the original
		if (imlInstruction->type == IMLType::FPR_R_R && imlInstruction->operation == IMLOperation::OP_FPR_ASSIGN && imlInstruction->op_fpr_r_r.regA.GetRegID() == fprIndex)
		{
			if (imlInstruction->op_fpr_r_r.regR.GetRegID() == fprIndex)
			{
				// unexpected no-op
				break;
			}
			if (trackedMoves.size() >= trackedMoves.capacity())
			{
				// we cant track any more moves, expand here
				lastStore = i;
				break;
			}
			trackedMoves.push_back(i);
			continue;
		}
		// check if FPR is overwritten
		imlInstruction->CheckRegisterUsage(&registersUsed);
		if (registersUsed.writtenGPR1.IsValidAndSameRegID(fprIndex) || registersUsed.writtenGPR2.IsValidAndSameRegID(fprIndex))
			break;
		if (registersUsed.readGPR1.IsValidAndSameRegID(fprIndex))
			break;
		if (registersUsed.readGPR2.IsValidAndSameRegID(fprIndex))
			break;
		if (registersUsed.readGPR3.IsValidAndSameRegID(fprIndex))
			break;
		if (registersUsed.readGPR4.IsValidAndSameRegID(fprIndex))
			break;
	}

	if (foundMatch)
	{
		// insert expand instructions for each target register of a move
		sint32 positionBias = 0;
		for (auto& trackedMove : trackedMoves)
		{
			sint32 realPosition = trackedMove + positionBias;
			IMLInstruction* imlMoveInstruction = imlSegment->imlList.data() + realPosition;
			if (realPosition >= lastStore)
				break; // expand is inserted before this move
			else
				lastStore++;

			ecd_assert_debug(imlMoveInstruction->type == IMLType::FPR_R_R && imlMoveInstruction->op_fpr_r_r.regA.GetRegID() == fprIndex);
			ecd_assert_debug(imlMoveInstruction->op_fpr_r_r.regA.GetRegFormat() == IMLRegFormat::F64);
			auto dstReg = imlMoveInstruction->op_fpr_r_r.regR;
			IMLInstruction* newExpand = PPCRecompiler_insertInstruction(imlSegment, realPosition+1); // one after the move
			newExpand->make_fpr_r(IMLOperation::OP_FPR_EXPAND_F32_TO_F64, dstReg);
			positionBias++;
		}
		// insert expand instruction after store
		IMLInstruction* newExpand = PPCRecompiler_insertInstruction(imlSegment, lastStore);
		newExpand->make_fpr_r(IMLOperation::OP_FPR_EXPAND_F32_TO_F64, _FPRRegFromID(fprIndex));
	}
}

/*
* Scans for patterns:
* <Load sp float into register f>
* <Random unrelated instructions>
* <Store sp float from register f>
* For these patterns the store and load is modified to work with un-extended values (float remains as float, no double conversion)
* The float->double extension is then executed later
* Advantages:
* Keeps denormals and other special float values intact
* Slightly improves performance
*/
void IMLOptimizer_OptimizeDirectFloatCopies(ppcImlGenContext_t* ppcImlGenContext)
{
	for (IMLSegment* segIt : ppcImlGenContext->segmentList2)
	{
		for (sint32 i = 0; i < segIt->imlList.size(); i++)
		{
			IMLInstruction* imlInstruction = segIt->imlList.data() + i;
			if (imlInstruction->type == IMLType::FPR_LOAD && imlInstruction->op_storeLoad.mode == PPCREC_FPR_LD_MODE_SINGLE)
			{
				PPCRecompiler_optimizeDirectFloatCopiesScanForward(ppcImlGenContext, segIt, i, imlInstruction->op_storeLoad.registerData);
			}
			else if (imlInstruction->type == IMLType::FPR_LOAD_INDEXED && imlInstruction->op_storeLoad.mode == PPCREC_FPR_LD_MODE_SINGLE)
			{
				PPCRecompiler_optimizeDirectFloatCopiesScanForward(ppcImlGenContext, segIt, i, imlInstruction->op_storeLoad.registerData);
			}
		}
	}
}

void PPCRecompiler_optimizeDirectIntegerCopiesScanForward(ppcImlGenContext_t* ppcImlGenContext, IMLSegment* imlSegment, sint32 imlIndexLoad, IMLReg gprReg)
{
	ecd_assert_debug(gprReg.GetBaseFormat() == IMLRegFormat::I64); // todo - proper handling required for non-standard sizes
	ecd_assert_debug(gprReg.GetRegFormat() == IMLRegFormat::I32);

	IMLRegID gprIndex = gprReg.GetRegID();
	IMLInstruction* imlInstructionLoad = imlSegment->imlList.data() + imlIndexLoad;
	if ( imlInstructionLoad->op_storeLoad.flags2.swapEndian == false )
		return;
	bool foundMatch = false;
	IMLUsedRegisters registersUsed;
	sint32 scanRangeEnd = std::min<sint32>(imlIndexLoad + 25, imlSegment->imlList.size()); // don't scan too far (saves performance and also the chances we can merge the load+store become low at high distances)
	sint32 i = imlIndexLoad + 1;
	for (; i < scanRangeEnd; i++)
	{
		IMLInstruction* imlInstruction = imlSegment->imlList.data() + i;
		if (imlInstruction->IsSuffixInstruction())
			break;
		// check if GPR is stored
		if ((imlInstruction->type == IMLType::STORE && imlInstruction->op_storeLoad.copyWidth == 32 ) )
		{
			if (imlInstruction->op_storeLoad.registerMem.GetRegID() == gprIndex)
				break;
			if (imlInstruction->op_storeLoad.registerData.GetRegID() == gprIndex)
			{
				IMLInstruction* imlInstructionStore = imlInstruction;
				if (foundMatch == false)
				{
					// switch the endian swap flag for the load instruction
					imlInstructionLoad->op_storeLoad.flags2.swapEndian = !imlInstructionLoad->op_storeLoad.flags2.swapEndian;
					foundMatch = true;
				}
				// switch the endian swap flag for the store instruction
				imlInstructionStore->op_storeLoad.flags2.swapEndian = !imlInstructionStore->op_storeLoad.flags2.swapEndian;
				// keep scanning
				continue;
			}
		}
		// check if GPR is accessed
		imlInstruction->CheckRegisterUsage(&registersUsed);
		if (registersUsed.readGPR1.IsValidAndSameRegID(gprIndex) ||
			registersUsed.readGPR2.IsValidAndSameRegID(gprIndex) ||
			registersUsed.readGPR3.IsValidAndSameRegID(gprIndex))
		{
			break;
		}
		if (registersUsed.IsBaseGPRWritten(gprReg))
			return; // GPR overwritten, we don't need to byte swap anymore
	}
	if (foundMatch)
	{
		PPCRecompiler_insertInstruction(imlSegment, i)->make_r_r(IMLOperation::OP_ENDIAN_SWAP, gprReg, gprReg);
	}
}

/*
* Scans for patterns:
* <Load sp integer into register r>
* <Random unrelated instructions>
* <Store sp integer from register r>
* For these patterns the store and load is modified to work with non-swapped values
* The big_endian->little_endian conversion is then executed later
* Advantages:
* Slightly improves performance
*/
void IMLOptimizer_OptimizeDirectIntegerCopies(ppcImlGenContext_t* ppcImlGenContext)
{
	for (IMLSegment* segIt : ppcImlGenContext->segmentList2)
	{
		for (sint32 i = 0; i < segIt->imlList.size(); i++)
		{
			IMLInstruction* imlInstruction = segIt->imlList.data() + i;
			if (imlInstruction->type == IMLType::LOAD && imlInstruction->op_storeLoad.copyWidth == 32 && imlInstruction->op_storeLoad.flags2.swapEndian )
			{
				PPCRecompiler_optimizeDirectIntegerCopiesScanForward(ppcImlGenContext, segIt, i, imlInstruction->op_storeLoad.registerData);
			}
		}
	}
}

IMLName PPCRecompilerImlGen_GetRegName(ppcImlGenContext_t* ppcImlGenContext, IMLReg reg);

sint32 _getGQRIndexFromRegister(ppcImlGenContext_t* ppcImlGenContext, IMLReg gqrReg)
{
	if (gqrReg.IsInvalid())
		return -1;
	sint32 namedReg = PPCRecompilerImlGen_GetRegName(ppcImlGenContext, gqrReg);
	if (namedReg >= (PPCREC_NAME_SPR0 + SPR_UGQR0) && namedReg <= (PPCREC_NAME_SPR0 + SPR_UGQR7))
	{
		return namedReg - (PPCREC_NAME_SPR0 + SPR_UGQR0);
	}
	else
	{
		ecd_assert_suspicious();
	}
	return -1;
}

bool PPCRecompiler_isUGQRValueKnown(ppcImlGenContext_t* ppcImlGenContext, sint32 gqrIndex, uint32& gqrValue)
{
	// the default configuration is:
	// UGQR0 = 0x00000000
	// UGQR2 = 0x00040004
	// UGQR3 = 0x00050005
	// UGQR4 = 0x00060006
	// UGQR5 = 0x00070007
	// but games are free to modify UGQR2 to UGQR7 it seems.
	// no game modifies UGQR0 so it's safe enough to optimize for the default value
	// Ideally we would do some kind of runtime tracking and second recompilation to create fast paths for PSQ_L/PSQ_ST but thats todo
	if (gqrIndex == 0)
		gqrValue = 0x00000000;
	else
		return false;
	return true;
}

bool IMLAbi_IsOn()
{
	static const bool s_on = PerfLog::Tunable("jit_abi", 1) != 0;
	return s_on;
}

static bool IMLAbi_IsVolatileFlag(IMLName name)
{
	if (name == PPCREC_NAME_XER_CA || name == PPCREC_NAME_SPR0 + SPR_CTR)
		return true;
	const uint32 crField = (name - PPCREC_NAME_CR) / 4;
	return name >= PPCREC_NAME_CR && name <= PPCREC_NAME_CR_LAST && (crField < 2 || crField > 4);
}

// used within one PowerPC instruction only
static bool IMLAbi_IsTemporary(IMLName name)
{
	return (name >= PPCREC_NAME_TEMPORARY && name < PPCREC_NAME_R0) || (name >= PPCREC_NAME_TEMPORARY_FPR0 && name < PPCREC_NAME_XER_CA);
}

bool IMLAbi_IsDeadAtReturn(IMLName name)
{
	return IMLAbi_IsOn() && IMLAbi_IsVolatileFlag(name);
}

bool IMLAbi_IsDeadAtCall(IMLName name)
{
	if (name >= PPCREC_NAME_CR + 4 && name < PPCREC_NAME_CR + 8) // tells functions with variable arguments about floats
		return false;
	if (name == PPCREC_NAME_SPR0 + SPR_CTR) // holds the target of a call through a pointer
		return false;
	return IMLAbi_IsOn() && IMLAbi_IsVolatileFlag(name);
}

// analyses register dependencies across the entire function
// per segment this will generate information about which registers need to be preserved and which ones don't (e.g. are overwritten)
class IMLOptimizerRegIOAnalysis
{
  public:
	IMLOptimizerRegIOAnalysis(ppcImlGenContext_t& ppcImlGenContext) : m_segmentList(ppcImlGenContext.segmentList2), m_maxRegId(ppcImlGenContext.GetMaxRegId())
	{
		m_regWritten.Init(m_segmentList.size(), (size_t)m_maxRegId + 1);
		m_regNeeded.Init(m_segmentList.size(), (size_t)m_maxRegId + 1);
		m_neededAtExit.Init(EXIT_KIND_COUNT, (size_t)m_maxRegId + 1);
		m_deadAtCall.Init(1, (size_t)m_maxRegId + 1);
		for (const auto& [name, reg] : ppcImlGenContext.mappedRegs)
		{
			if (IMLAbi_IsOn() && IMLAbi_IsTemporary(name))
				continue;
			m_neededAtExit.Set(EXIT_OTHER, reg.GetRegID());
			if (!IMLAbi_IsDeadAtReturn(name))
				m_neededAtExit.Set(EXIT_RETURN, reg.GetRegID());
			if (IMLAbi_IsDeadAtCall(name))
				m_deadAtCall.Set(0, reg.GetRegID());
			else
				m_neededAtExit.Set(EXIT_CALL, reg.GetRegID());
		}
	}

	// calculate which registers are imported (read-before-written) per segment
	// then in a second step propagate the dependencies across linked segments
	void ComputeDepedencies()
	{
		uint32 index = 0;
		for(auto& seg : m_segmentList)
		{
			seg->momentaryIndex = index;
			for(auto& instr : seg->imlList)
			{
				IMLUsedRegisters registerUsage;
				instr.CheckRegisterUsage(&registerUsage);
				// registers are considered imported if they are read before being written in this seg
				registerUsage.ForEachReadGPR([&](IMLReg gprReg) {
					IMLRegID gprId = gprReg.GetRegID();
					if (!m_regWritten.Has(index, gprId))
						m_regNeeded.Set(index, gprId);
				});
				registerUsage.ForEachWrittenGPR([&](IMLReg gprReg) {
					m_regWritten.Set(index, gprReg.GetRegID());
				});
			}
			index++;
		}
		KeepFlagsAcrossCalls();
		// for every exit segment, import the registers which the code outside may read
		for(auto& seg : m_segmentList)
		{
			if (!seg->nextSegmentIsUncertain)
				continue;
			if(seg->deadCodeEliminationHintSeg)
				continue;
			const uint64* exitNeeds = m_neededAtExit.Row(GetExitKind(*seg));
			const uint64* written = m_regWritten.Row(seg->momentaryIndex);
			uint64* needed = m_regNeeded.Row(seg->momentaryIndex);
			for (size_t w = 0; w < m_regNeeded.WordCount(); w++)
				needed[w] |= exitNeeds[w] & ~written[w];
		}
		Broadcast(m_regNeeded);
	}

	// regsNeeded has one row
	void GetRegistersNeededAtEndOfSegment(IMLSegment& seg, IMLRASegmentRegisterBits& regsNeeded)
	{
		regsNeeded.Init(1, (size_t)m_maxRegId + 1);
		auto addNeededBy = [&](const IMLSegment* nextSeg) {
			const uint64* next = m_regNeeded.Row(nextSeg->momentaryIndex);
			for(size_t w = 0; w < regsNeeded.WordCount(); w++)
				regsNeeded.Row(0)[w] |= next[w];
		};
		if(seg.nextSegmentIsUncertain)
		{
			if(seg.deadCodeEliminationHintSeg)
			{
				addNeededBy(seg.deadCodeEliminationHintSeg);
			}
			else
			{
				const uint64* exitNeeds = m_neededAtExit.Row(GetExitKind(seg));
				for(size_t w = 0; w < regsNeeded.WordCount(); w++)
					regsNeeded.Row(0)[w] |= exitNeeds[w];
			}
			return;
		}
		if(seg.nextSegmentBranchTaken)
			addNeededBy(seg.nextSegmentBranchTaken);
		if(seg.nextSegmentBranchNotTaken)
			addNeededBy(seg.nextSegmentBranchNotTaken);
	}

	const uint64* GetRegistersNeededAtStartOfSegment(const IMLSegment& seg) const
	{
		return m_regNeeded.Row(seg.momentaryIndex);
	}

  private:
	enum ExitKind { EXIT_OTHER, EXIT_RETURN, EXIT_CALL, EXIT_KIND_COUNT };

	static ExitKind GetExitKind(IMLSegment& seg)
	{
		const IMLInstruction* inst = seg.imlList.empty() ? nullptr : seg.GetLastInstruction();
		if (!inst || inst->type != IMLType::MACRO)
			return EXIT_OTHER;
		if (inst->operation == IMLOperation::MACRO_BL || (inst->operation == IMLOperation::MACRO_B_TO_REG && inst->op_macro.param != 0))
			return EXIT_CALL;
		if (inst->operation == IMLOperation::MACRO_B_TO_REG && inst->op_macro.param2 != 0)
			return EXIT_RETURN;
		return EXIT_OTHER;
	}

	// broadcast dependencies across segment chains. Backwards, because that is the way they travel
	void Broadcast(IMLRASegmentRegisterBits& regNeeded)
	{
		std::vector<uint8> needsUpdate(m_segmentList.size(), 1);
		bool anyUpdate = true;
		while(anyUpdate)
		{
			anyUpdate = false;
			for(size_t segId = m_segmentList.size(); segId-- > 0;)
			{
				if (!needsUpdate[segId])
					continue;
				needsUpdate[segId] = 0;
				// forward the needed registers to earlier segments, unless the register is written there
				auto forwardTo = [&](IMLSegment* prevSeg) {
					const uint64* cur = regNeeded.Row(segId);
					uint64* prev = regNeeded.Row(prevSeg->momentaryIndex);
					const uint64* prevWritten = m_regWritten.Row(prevSeg->momentaryIndex);
					uint64 added = 0;
					for(size_t w = 0; w < regNeeded.WordCount(); w++)
					{
						const uint64 add = cur[w] & ~prevWritten[w] & ~prev[w];
						prev[w] |= add;
						added |= add;
					}
					if(added)
					{
						needsUpdate[prevSeg->momentaryIndex] = 1;
						anyUpdate = true;
					}
				};
				for(auto& prevSeg : m_segmentList[segId]->list_prevSegments)
					forwardTo(prevSeg);
				// same for hint links
				for(auto& prevSeg : m_segmentList[segId]->list_deadCodeHintBy)
					forwardTo(prevSeg);
			}
		}
	}

	// A function can count on what it calls: the C library of Green Hills sets cr0.eq, calls the stub of a system call and looks
	// at the bit afterwards (without it time() fails, and FIFA 13 has no date). So a flag that is read where a call comes back,
	// and which the code up to there does not set again, stays alive over the calls of this function.
	void KeepFlagsAcrossCalls()
	{
		const uint64* flags = m_deadAtCall.Row(0);
		const size_t words = m_deadAtCall.WordCount();
		IMLRASegmentRegisterBits read;
		for (size_t i = 0; i < m_segmentList.size(); i++)
			for (size_t w = 0; w < words; w++)
				if (const uint64 found = m_regNeeded.Row(i)[w] & flags[w])
				{
					if (!read.WordCount())
						read.Init(m_segmentList.size(), (size_t)m_maxRegId + 1);
					read.Row(i)[w] = found;
				}
		if (!read.WordCount())
			return;
		Broadcast(read);
		for (size_t i = 0; i < m_segmentList.size(); i++)
			if (m_segmentList[i]->isEnterable)
				for (size_t w = 0; w < words; w++)
					m_neededAtExit.Row(EXIT_CALL)[w] |= read.Row(i)[w];
	}

	std::span<IMLSegment*> m_segmentList;
	uint32 m_maxRegId;
	IMLRASegmentRegisterBits m_neededAtExit; // a row for each ExitKind
	IMLRASegmentRegisterBits m_deadAtCall; // one row: IMLAbi_IsDeadAtCall

	IMLRASegmentRegisterBits m_regWritten; // registers which are modified in the segment
	IMLRASegmentRegisterBits m_regNeeded; // registers whose value at the start of the segment is read in it or in a later one
};

// scan backwards starting from index and return the index of the first found instruction which writes to the given register (by id)
sint32 IMLUtil_FindInstructionWhichWritesRegister(IMLSegment& seg, sint32 startIndex, IMLReg reg, sint32 maxScanDistance = -1)
{
	sint32 endIndex = std::max<sint32>(startIndex - maxScanDistance, 0);
	for (sint32 i = startIndex; i >= endIndex; i--)
	{
		IMLInstruction& imlInstruction = seg.imlList[i];
		IMLUsedRegisters registersUsed;
		imlInstruction.CheckRegisterUsage(&registersUsed);
		if (registersUsed.IsBaseGPRWritten(reg))
			return i;
	}
	return -1;
}

// returns true if the instruction can safely be moved while keeping ordering constraints and data dependencies intact
// initialIndex is inclusive, targetIndex is exclusive
bool IMLUtil_CanMoveInstructionTo(IMLSegment& seg, sint32 initialIndex, sint32 targetIndex)
{
	boost::container::static_vector<IMLRegID, 8> regsWritten;
	boost::container::static_vector<IMLRegID, 8> regsRead;
	// get list of read and written registers
	IMLUsedRegisters registersUsed;
	seg.imlList[initialIndex].CheckRegisterUsage(&registersUsed);
	registersUsed.ForEachAccessedGPR([&](IMLReg reg, bool isWritten) {
		if (isWritten)
			regsWritten.push_back(reg.GetRegID());
		else
			regsRead.push_back(reg.GetRegID());
	});
	// check all the instructions inbetween
	if(initialIndex < targetIndex)
	{
		sint32 scanStartIndex = initialIndex+1; // +1 to skip the moving instruction itself
		sint32 scanEndIndex = targetIndex;
		for (sint32 i = scanStartIndex; i < scanEndIndex; i++)
		{
			IMLUsedRegisters registersUsed;
			seg.imlList[i].CheckRegisterUsage(&registersUsed);
			// in order to be able to move an instruction past another instruction, any of the read registers must not be modified (written)
			// and any of it's written registers must not be read
			bool canMove = true;
			registersUsed.ForEachAccessedGPR([&](IMLReg reg, bool isWritten) {
				IMLRegID regId = reg.GetRegID();
				if (!isWritten)
					canMove = canMove && std::find(regsWritten.begin(), regsWritten.end(), regId) == regsWritten.end();
				else
					canMove = canMove && std::find(regsRead.begin(), regsRead.end(), regId) == regsRead.end();
			});
			if(!canMove)
				return false;
		}
	}
	else
	{
		ecd_assert_unimplemented(); // backwards scan is todo
		return false;
	}
	return true;
}

sint32 IMLUtil_CountRegisterReadsInRange(IMLSegment& seg, sint32 scanStartIndex, sint32 scanEndIndex, IMLRegID regId)
{
	ecd_assert_debug(scanStartIndex <= scanEndIndex);
	ecd_assert_debug(scanEndIndex < seg.imlList.size());
	sint32 count = 0;
	for (sint32 i = scanStartIndex; i <= scanEndIndex; i++)
	{
		IMLUsedRegisters registersUsed;
		seg.imlList[i].CheckRegisterUsage(&registersUsed);
		registersUsed.ForEachReadGPR([&](IMLReg reg) {
			if (reg.GetRegID() == regId)
				count++;
		});
	}
	return count;
}

// move instruction from one index to another
// instruction will be inserted before the instruction at targetIndex
// returns the new instruction index of the moved instruction
sint32 IMLUtil_MoveInstructionTo(IMLSegment& seg, sint32 initialIndex, sint32 targetIndex)
{
	ecd_assert_debug(initialIndex != targetIndex);
	IMLInstruction temp = seg.imlList[initialIndex];
	if (initialIndex < targetIndex)
	{
		ecd_assert_debug(targetIndex > 0);
		targetIndex--;
		for(size_t i=initialIndex; i<targetIndex; i++)
			seg.imlList[i] = seg.imlList[i+1];
		seg.imlList[targetIndex] = temp;
		return targetIndex;
	}
	else
	{
		ecd_assert_unimplemented(); // testing needed
		std::copy(seg.imlList.begin() + targetIndex, seg.imlList.begin() + initialIndex, seg.imlList.begin() + targetIndex + 1);
		seg.imlList[targetIndex] = temp;
		return targetIndex;
	}
}

// x86 specific
bool IMLOptimizerX86_ModifiesEFlags(IMLInstruction& inst)
{
	// this is a very conservative implementation. There are more cases but this is good enough for now
	if(inst.type == IMLType::NAME_R || inst.type == IMLType::R_NAME)
		return false;
	if((inst.type == IMLType::R_R || inst.type == IMLType::R_S32) && inst.operation == IMLOperation::OP_ASSIGN)
		return false;
	return true; // if we dont know for sure, assume it does
}

void IMLOptimizer_RemoveDeadCodeFromSegment(IMLOptimizerRegIOAnalysis& regIoAnalysis, IMLSegment& seg)
{
	// algorithm works like this:
	// Calculate which registers need to be preserved at the end of each segment
	// Then for each segment:
	// - Iterate instructions backwards
	// - Maintain a list of registers which are read at a later point (initially this is the list from the first step)
	// - If an instruction only modifies registers which are not in the read list and has no side effects, then it is dead code and can be replaced with a no-op

	static thread_local IMLRASegmentRegisterBits regsNeeded; // this keeps the memory
	regIoAnalysis.GetRegistersNeededAtEndOfSegment(seg, regsNeeded);

	// start with suffix instruction
	if(seg.HasSuffixInstruction())
	{
		IMLInstruction& imlInstruction = seg.imlList[seg.GetSuffixInstructionIndex()];
		IMLUsedRegisters registersUsed;
		imlInstruction.CheckRegisterUsage(&registersUsed);
		registersUsed.ForEachWrittenGPR([&](IMLReg reg) {
			regsNeeded.Clear(0, reg.GetRegID());
		});
		registersUsed.ForEachReadGPR([&](IMLReg reg) {
			regsNeeded.Set(0, reg.GetRegID());
		});
	}
	// iterate instructions backwards
	for (sint32 i = seg.imlList.size() - (seg.HasSuffixInstruction() ? 2:1); i >= 0; i--)
	{
		IMLInstruction& imlInstruction = seg.imlList[i];
		IMLUsedRegisters registersUsed;
		imlInstruction.CheckRegisterUsage(&registersUsed);
		// register read -> remove from overwritten list
		// register written -> add to overwritten list

		// check if this instruction only writes registers which will never be read
		bool onlyWritesRedundantRegisters = true;
		registersUsed.ForEachWrittenGPR([&](IMLReg reg) {
			if (regsNeeded.Has(0, reg.GetRegID()))
				onlyWritesRedundantRegisters = false;
		});
		// check if any of the written registers are read after this point
		registersUsed.ForEachWrittenGPR([&](IMLReg reg) {
			regsNeeded.Clear(0, reg.GetRegID());
		});
		registersUsed.ForEachReadGPR([&](IMLReg reg) {
			regsNeeded.Set(0, reg.GetRegID());
		});
		if(!imlInstruction.HasSideEffects() && onlyWritesRedundantRegisters)
		{
			imlInstruction.make_no_op();
		}
	}
}

void IMLOptimizer_StandardOptimizationPassForSegment(IMLOptimizerRegIOAnalysis& regIoAnalysis, IMLSegment& seg)
{
	IMLOptimizer_RemoveDeadCodeFromSegment(regIoAnalysis, seg);

}

void IMLOptimizer_StandardOptimizationPass(ppcImlGenContext_t& ppcImlGenContext)
{
	IMLOptimizerRegIOAnalysis regIoAnalysis(ppcImlGenContext);
	regIoAnalysis.ComputeDepedencies();
	for (IMLSegment* segIt : ppcImlGenContext.segmentList2)
	{
		IMLOptimizer_StandardOptimizationPassForSegment(regIoAnalysis, *segIt);
	}
}

void IMLOptimizer_ComputeRegisterNeeds(ppcImlGenContext_t& ppcImlGenContext, IMLRegisterNeeds& needs)
{
	const auto& segments = ppcImlGenContext.segmentList2;
	const size_t regCount = (size_t)ppcImlGenContext.GetMaxRegId() + 1;
	IMLOptimizerRegIOAnalysis regIoAnalysis(ppcImlGenContext);
	regIoAnalysis.ComputeDepedencies();
	needs.atStart.Init(segments.size(), regCount);
	needs.atEnd.Init(segments.size(), regCount);
	IMLRASegmentRegisterBits atEnd;
	for (size_t i = 0; i < segments.size(); i++)
	{
		std::copy_n(regIoAnalysis.GetRegistersNeededAtStartOfSegment(*segments[i]), needs.atStart.WordCount(), needs.atStart.Row(i));
		regIoAnalysis.GetRegistersNeededAtEndOfSegment(*segments[i], atEnd);
		std::copy_n(atEnd.Row(0), needs.atEnd.WordCount(), needs.atEnd.Row(i));
	}
}

// The cores of the console show each other their loads and stores in the order of the program, and games rely on it where
// they pass work around: write the job, then the number of jobs; read the number, then the job. An ARM core may read the
// job first (Bayonetta called an empty one in one start of eight). Such code lives next to lwarx/stwcx., so only functions
// with those pay for it. The stack belongs to one thread and is left out. What a loaded address leads to is in order anyway,
// and so one barrier behind the last load of a segment does: the order matters once a branch has looked at the values.
void IMLOptimizer_OrderSharedAccesses(ppcImlGenContext_t& ppcImlGenContext)
{
	const auto stack = ppcImlGenContext.mappedRegs.find(PPCREC_NAME_R0 + 1);
	const auto isShared = [&](const IMLInstruction& inst) {
		return stack == ppcImlGenContext.mappedRegs.end() || inst.op_storeLoad.registerMem.GetRegID() != stack->second.GetRegID();
	};
	const auto barrier = [](IMLSegment* seg, size_t index, IMLBarrier kind) {
		PPCRecompiler_insertInstruction(seg, (sint32)index)->make_macro(IMLOperation::MACRO_BARRIER, (uint32)kind, 0, 0, IMLREG_INVALID);
	};
	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
	{
		bool isLoadOpen = false, isStoreOpen = true; // a store of the segment before may still be on its way
		for (size_t i = seg->imlList.size(); i-- > 0 && !isLoadOpen;)
		{
			const IMLInstruction& inst = seg->imlList[i];
			if (inst.type == IMLType::MACRO && inst.operation == IMLOperation::MACRO_BARRIER && (IMLBarrier)inst.op_macro.param != IMLBarrier::Stores)
				break;
			if (inst.type != IMLType::LOAD && inst.type != IMLType::LOAD_INDEXED && inst.type != IMLType::FPR_LOAD && inst.type != IMLType::FPR_LOAD_INDEXED)
				continue;
			if ((isLoadOpen = isShared(inst)))
				barrier(seg, i + 1, IMLBarrier::Loads);
		}
		for (size_t i = 0; i < seg->imlList.size(); i++)
		{
			const IMLInstruction& inst = seg->imlList[i];
			if (inst.type == IMLType::MACRO && inst.operation == IMLOperation::MACRO_BARRIER && (IMLBarrier)inst.op_macro.param != IMLBarrier::Loads)
				isStoreOpen = false;
			if (inst.type != IMLType::STORE && inst.type != IMLType::STORE_INDEXED && inst.type != IMLType::FPR_STORE && inst.type != IMLType::FPR_STORE_INDEXED)
				continue;
			if (!isShared(inst))
				continue;
			if (isStoreOpen)
				barrier(seg, i++, IMLBarrier::Stores);
			isStoreOpen = true;
		}
	}
}

// Finds the compares whose result only decides the branch at the end of their segment. The backend then branches on the
// flags and need not write the result anywhere.
void IMLOptimizer_MarkBranchCompares(ppcImlGenContext_t& ppcImlGenContext)
{
	IMLOptimizerRegIOAnalysis regIoAnalysis(ppcImlGenContext);
	regIoAnalysis.ComputeDepedencies();
	IMLRASegmentRegisterBits atEnd;
	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
	{
		if (seg->imlList.empty() || seg->GetLastInstruction()->type != IMLType::CONDITIONAL_JUMP)
			continue;
		const IMLRegID regBool = seg->GetLastInstruction()->op_conditional_jump.registerBool.GetRegID();
		regIoAnalysis.GetRegistersNeededAtEndOfSegment(*seg, atEnd);
		if (atEnd.Has(0, regBool))
			continue;
		for (size_t i = seg->imlList.size() - 1; i-- > 0;)
		{
			IMLInstruction& inst = seg->imlList[i];
			IMLUsedRegisters used;
			inst.CheckRegisterUsage(&used);
			bool isRead = false, isWritten = false;
			used.ForEachReadGPR([&](IMLReg reg) { isRead |= reg.GetRegID() == regBool; });
			used.ForEachWrittenGPR([&](IMLReg reg) { isWritten |= reg.GetRegID() == regBool; });
			if (isWritten && inst.type == IMLType::COMPARE)
				inst.op_compare.onlyForBranch = true;
			else if (isWritten && inst.type == IMLType::COMPARE_S32)
				inst.op_compare_s32.onlyForBranch = true;
			else if (isWritten && inst.type == IMLType::FPR_COMPARE)
				inst.op_fpr_compare.onlyForBranch = true;
			if (isRead || isWritten)
				break;
		}
	}
}

// mfcr. Most games only want one bit of it, and most of the other bits are never touched by the function: those are read
// from the state eight at a time.
void IMLOptimizer_ExpandCRReads(ppcImlGenContext_t& ppcImlGenContext)
{
	const auto isCRRead = [](const IMLInstruction& inst) { return inst.type == IMLType::R_S32 && inst.operation == IMLOperation::OP_READ_CR; };
	bool hasAny = false;
	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
		hasAny |= std::any_of(seg->imlList.begin(), seg->imlList.end(), isCRRead);
	if (!hasAny)
		return;
	const auto crReg = [&](uint32 bit) { return PPCRecompilerImlGen_LookupReg(&ppcImlGenContext, PPCREC_NAME_CR + bit, IMLRegFormat::I32); };
	std::array<IMLRegID, 32> crRegIds;
	for (uint32 bit = 0; bit < 32; bit++)
		crRegIds[bit] = crReg(bit).GetRegID();
	const auto crBitOf = [&](IMLRegID id) -> sint32 {
		const auto it = std::find(crRegIds.begin(), crRegIds.end(), id);
		return it == crRegIds.end() ? -1 : (sint32)(it - crRegIds.begin());
	};
	const auto bitsWrittenBy = [&](const IMLInstruction& inst) {
		uint32 bits = 0;
		IMLUsedRegisters used;
		inst.CheckRegisterUsage(&used);
		used.ForEachWrittenGPR([&](IMLReg reg) {
			if (const sint32 bit = crBitOf(reg.GetRegID()); bit >= 0)
				bits |= 1u << bit;
		});
		return bits;
	};
	// a bit no instruction of the function writes is always up to date in the state
	uint32 written = 0;
	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
		for (const IMLInstruction& inst : seg->imlList)
			written |= bitsWrittenBy(inst);

	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
	{
		for (size_t i = 0; i < seg->imlList.size(); i++)
		{
			if (!isCRRead(seg->imlList[i]))
				continue;
			const IMLReg regD = seg->imlList[i].op_r_immS32.regR;
			// a single bit taken out of it comes straight from that bit. If nothing else reads the register, it is not read at all
			// If the bit has changed since, as after a compare that the game's compiler moved up, a copy of it is made here.
			// Compilers write "a and b" as two compares with an mfcr behind each and take both bits afterwards: the copy of the
			// first still has to be read then, so the second needs another register. With one for both, FIFA 13 mixed up its
			// conditions, the assistant referees ran to the ball and the goalkeeper of the practice arena stood behind the shooter.
			struct Copy
			{
				IMLReg reg;
				sint32 bit;
			};
			boost::container::static_vector<Copy, 4> copies;
			const auto copyOf = [&](sint32 bit) {
				const auto known = std::find_if(copies.begin(), copies.end(), [&](const Copy& copy) { return copy.bit == bit; });
				if (known != copies.end())
					return known->reg;
				for (uint32 k = 0; k < 4; k++)
				{
					const IMLReg reg = PPCRecompilerImlGen_LookupReg(&ppcImlGenContext, PPCREC_NAME_TEMPORARY + 4 + k, IMLRegFormat::I32);
					if (std::any_of(copies.begin(), copies.end(), [&](const Copy& copy) { return copy.reg == reg; }))
						continue;
					// nothing that comes later may use it, it would be a bit of an earlier mfcr
					const bool isUsed = std::any_of(seg->imlList.begin() + i + 1, seg->imlList.end(), [&](const IMLInstruction& inst) {
						IMLUsedRegisters used;
						inst.CheckRegisterUsage(&used);
						bool found = false;
						used.ForEachAccessedGPR([&](IMLReg other, bool) { found |= other.GetRegID() == reg.GetRegID(); });
						return found;
					});
					if (isUsed)
						continue;
					copies.push_back({reg, bit});
					return reg;
				}
				return IMLREG_INVALID;
			};
			uint32 changed = 0;
			for (size_t j = i + 1; j < seg->imlList.size(); j++)
			{
				IMLInstruction& inst = seg->imlList[j];
				if (inst.type == IMLType::R_R_S32 && inst.operation == IMLOperation::OP_UBFX && inst.op_r_r_s32.regA == regD && ((uint32)inst.op_r_r_s32.immS32 >> 8) == 1)
				{
					const uint32 bit = 31 - ((uint32)inst.op_r_r_s32.immS32 & 0x1f);
					if (!(changed & (1u << bit)))
						inst.make_r_r(IMLOperation::OP_ASSIGN, inst.op_r_r_s32.regR, crReg(bit));
					else if (const IMLReg regCopy = copyOf((sint32)bit); regCopy.IsValid())
						inst.make_r_r(IMLOperation::OP_ASSIGN, inst.op_r_r_s32.regR, regCopy);
				}
				changed |= bitsWrittenBy(inst);
				IMLUsedRegisters used;
				inst.CheckRegisterUsage(&used);
				bool isOverwritten = false;
				used.ForEachWrittenGPR([&](IMLReg reg) { isOverwritten |= reg.GetRegID() == regD.GetRegID(); });
				if (isOverwritten)
					break;
			}
			std::vector<IMLInstruction> code;
			for (const Copy& copy : copies)
				code.emplace_back().make_r_r(IMLOperation::OP_ASSIGN, copy.reg, crReg((uint32)copy.bit));
			for (uint32 bit = 0; bit < 32;)
			{
				IMLInstruction& inst = code.emplace_back();
				uint32 end = bit;
				while (bit % 4 == 0 && end < 32 && !(written & (0xfu << end)))
					end += 4;
				if (end != bit)
				{
					const sint32 run = (sint32)(bit | (end - bit) << 8);
					if (bit == 0)
						inst.make_r_s32(IMLOperation::OP_READ_CR_BITS, regD, run);
					else
						inst.make_r_r_s32(IMLOperation::OP_APPEND_CR_BITS, regD, regD, run);
					bit = end;
					continue;
				}
				if (bit == 0)
					inst.make_r_r(IMLOperation::OP_ASSIGN, regD, crReg(bit));
				else
					inst.make_r_r_r(IMLOperation::OP_APPEND_BIT, regD, regD, crReg(bit));
				bit++;
			}
			seg->imlList.erase(seg->imlList.begin() + i);
			seg->imlList.insert(seg->imlList.begin() + i, code.begin(), code.end());
			i += code.size() - 1;
		}
	}
}

// Every block of the guest code counts its own cycles, which is one instruction out of twenty. Here the counts move to the few
// places that the code cannot go on forever without: the entry of a function counts for everything it can reach, also behind
// the calls it makes, the head of a loop for one round, and the way out of a loop for what follows. Where the code branches,
// the average of both sides is taken. The game cannot tell a few cycles more or less: a system function takes a flat 500.
void IMLOptimizer_JoinCycleCounts(ppcImlGenContext_t& ppcImlGenContext)
{
	constexpr size_t MAX_LOOP_WORK = 4'000'000; // loops * blocks, for the few functions that are huge
	auto& segments = ppcImlGenContext.segmentList2;
	ppcImlGenContext.UpdateSegmentIndices();
	const size_t count = segments.size();
	constexpr uint32 NONE = UINT32_MAX;

	std::unordered_map<uint32, uint32> afterCall; // by guest address
	for (size_t i = 0; i < count; i++)
	{
		if (segments[i]->isEnterable && segments[i]->isAfterCall)
			afterCall.emplace(segments[i]->enterPPCAddress, (uint32)i);
	}
	// where each block goes on, a call goes on behind it
	std::vector<std::array<uint32, 2>> next(count, {NONE, NONE});
	std::vector<std::vector<uint32>> previous(count);
	std::vector<uint32> cycles(count, 0);
	for (size_t i = 0; i < count; i++)
	{
		IMLSegment* seg = segments[i];
		if (seg->nextSegmentBranchNotTaken)
			next[i][0] = seg->nextSegmentBranchNotTaken->momentaryIndex;
		if (seg->nextSegmentBranchTaken)
			next[i][1] = seg->nextSegmentBranchTaken->momentaryIndex;
		for (const IMLInstruction& inst : seg->imlList)
		{
			if (inst.type != IMLType::MACRO)
				continue;
			if (inst.operation == IMLOperation::MACRO_COUNT_CYCLES)
				cycles[i] += inst.op_macro.param;
			uint32 returnAddress = 0;
			if (inst.operation == IMLOperation::MACRO_BL)
				returnAddress = inst.op_macro.param + 4;
			else if (inst.operation == IMLOperation::MACRO_B_TO_REG)
				returnAddress = inst.op_macro.param;
			if (const auto it = afterCall.find(returnAddress); returnAddress && it != afterCall.end())
				next[i][0] = it->second;
		}
		for (uint32 to : next[i])
		{
			if (to != NONE)
				previous[to].push_back((uint32)i);
		}
	}

	std::vector<uint8> counts(count, 0);
	for (size_t i = 0; i < count; i++)
	{
		if (segments[i]->isEnterable && !segments[i]->isAfterCall && !segments[i]->isResumeEntry)
			counts[i] = 1;
		for (uint32 to : next[i])
		{
			if (to != NONE && to <= i) // every round trip has a way back like this
				counts[to] = 2;
		}
	}
	size_t loopWork = 0;
	std::vector<uint8> isInLoop;
	std::vector<uint32> open;
	for (size_t head = 0; head < count; head++)
	{
		if (counts[head] != 2)
			continue;
		loopWork += count;
		if (loopWork > MAX_LOOP_WORK)
			return;
		isInLoop.assign(count, 0);
		isInLoop[head] = 1;
		open.clear();
		for (uint32 from : previous[head])
		{
			if (from >= head && !isInLoop[from])
				isInLoop[from] = 1, open.push_back(from);
		}
		while (!open.empty())
		{
			const uint32 at = open.back();
			open.pop_back();
			for (uint32 from : previous[at])
			{
				if (!isInLoop[from])
					isInLoop[from] = 1, open.push_back(from);
			}
		}
		for (size_t i = 0; i < count; i++)
		{
			for (uint32 to : next[i])
			{
				if (isInLoop[i] && to != NONE && !isInLoop[to] && counts[to] == 0)
					counts[to] = 1;
			}
		}
	}
	// what none of them reaches counts for itself
	std::vector<uint8> isReached(count, 0);
	const auto reachFrom = [&](size_t start) {
		open.assign(1, (uint32)start);
		isReached[start] = 1;
		while (!open.empty())
		{
			const uint32 at = open.back();
			open.pop_back();
			for (uint32 to : next[at])
			{
				if (to != NONE && !isReached[to])
					isReached[to] = 1, open.push_back(to);
			}
		}
	};
	for (size_t i = 0; i < count; i++)
	{
		if (counts[i] && !isReached[i])
			reachFrom(i);
	}
	for (size_t i = 0; i < count; i++)
	{
		if (!isReached[i])
			counts[i] = 1, reachFrom(i);
	}

	// from the end to the start: all ways that remain lead forward
	std::vector<uint32> total(count, 0);
	for (size_t i = count; i-- > 0;)
	{
		uint32 sides = 0, sum = 0;
		for (uint32 to : next[i])
		{
			if (to == NONE)
				continue;
			sides++;
			if (!counts[to])
				sum += total[to];
		}
		total[i] = cycles[i] + (sides ? (sum + sides - 1) / sides : 0);
	}
	for (size_t i = 0; i < count; i++)
	{
		auto& list = segments[i]->imlList;
		IMLInstruction* place = nullptr;
		for (IMLInstruction& inst : list)
		{
			if (inst.type != IMLType::MACRO || inst.operation != IMLOperation::MACRO_COUNT_CYCLES)
				continue;
			if (counts[i] && total[i] && !place)
				place = &inst;
			else
				inst.make_no_op();
		}
		if (!counts[i] || !total[i])
			continue;
		if (!place)
			place = &*list.insert(list.begin(), IMLInstruction{});
		place->make_macro(IMLOperation::MACRO_COUNT_CYCLES, total[i], 0, 0, IMLREG_INVALID);
	}
}

// Neighbouring words of the guest memory, read or written with the same register. The backend does both with one
// instruction, see AArch64GenContext_t::guestPair
bool IMLOptimizer_CanPairGuestAccesses(const IMLInstruction& a, const IMLInstruction& b)
{
	if (a.type != b.type)
		return false;
	const auto& x = a.op_storeLoad;
	const auto& y = b.op_storeLoad;
	sint32 size = 4;
	const bool isLoad = a.type == IMLType::LOAD || a.type == IMLType::FPR_LOAD;
	if (a.type == IMLType::LOAD || a.type == IMLType::STORE)
	{
		if (x.copyWidth != 32 || y.copyWidth != 32)
			return false;
	}
	else if (a.type == IMLType::FPR_LOAD || a.type == IMLType::FPR_STORE)
	{
		if (x.mode != y.mode && (!x.flags2.notExpanded || !y.flags2.notExpanded))
			return false;
		if (x.mode == (isLoad ? (uint8)PPCREC_FPR_LD_MODE_DOUBLE : (uint8)PPCREC_FPR_ST_MODE_DOUBLE))
			size = 8;
		else if (!x.flags2.notExpanded || !y.flags2.notExpanded)
			return false;
	}
	else
		return false;
	if (x.registerMem != y.registerMem || x.flags2.swapEndian != y.flags2.swapEndian)
		return false;
	if (isLoad && (x.registerData == y.registerData || x.registerData == x.registerMem))
		return false;
	const sint32 low = std::min(x.immS32, y.immS32);
	return std::max(x.immS32, y.immS32) - low == size && low >= -256 && low < 256 - size && low % size == 0;
}

void IMLOptimizer_PairGuestAccesses(ppcImlGenContext_t& ppcImlGenContext)
{
	constexpr size_t MAX_DISTANCE = 12;
	const auto isLoad = [](const IMLInstruction& inst) {
		return inst.type == IMLType::LOAD || inst.type == IMLType::LOAD_INDEXED || inst.type == IMLType::FPR_LOAD || inst.type == IMLType::FPR_LOAD_INDEXED;
	};
	const auto isStore = [](const IMLInstruction& inst) {
		return inst.type == IMLType::STORE || inst.type == IMLType::STORE_INDEXED || inst.type == IMLType::FPR_STORE || inst.type == IMLType::FPR_STORE_INDEXED;
	};
	const auto isBarrier = [](const IMLInstruction& inst) {
		return inst.type == IMLType::CALL_IMM || inst.type == IMLType::ATOMIC_CMP_STORE || inst.IsSuffixInstruction() || (inst.type == IMLType::MACRO && inst.operation != IMLOperation::MACRO_COUNT_CYCLES);
	};
	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
	{
		auto& list = seg->imlList;
		for (size_t i = 0; i + 1 < list.size(); i++)
		{
			const IMLType type = list[i].type;
			const bool isLoadPair = type == IMLType::LOAD || type == IMLType::FPR_LOAD;
			if (!isLoadPair && type != IMLType::STORE && type != IMLType::FPR_STORE)
				continue;
			uint64 touched = 0, written = 0; // by the instructions in between, one bit for each physical register
			for (size_t j = i + 1; j < list.size() && j <= i + MAX_DISTANCE; j++)
			{
				const IMLInstruction inst = list[j];
				if (isBarrier(inst))
					break;
				if (IMLOptimizer_CanPairGuestAccesses(list[i], inst))
				{
					const uint64 base = uint64(1) << inst.op_storeLoad.registerMem.GetRegID(), data = uint64(1) << inst.op_storeLoad.registerData.GetRegID();
					if ((written & base) == 0 && ((isLoadPair ? touched : written) & data) == 0)
					{
						std::rotate(list.begin() + i + 1, list.begin() + j, list.begin() + j + 1);
						i++; // the pair is complete
						break;
					}
				}
				if (isStore(inst) || (!isLoadPair && isLoad(inst)))
					break; // may be the same memory
				IMLUsedRegisters used;
				inst.CheckRegisterUsage(&used);
				used.ForEachAccessedGPR([&](IMLReg reg, bool) { touched |= uint64(1) << reg.GetRegID(); });
				used.ForEachWrittenGPR([&](IMLReg reg) { written |= uint64(1) << reg.GetRegID(); });
			}
		}
	}
}

// Moves loads and stores of the guest state next to the one of the neighbouring register where nothing stands in the way,
// so that the backend can do both with one instruction.
void IMLOptimizer_PairStateAccesses(ppcImlGenContext_t& ppcImlGenContext)
{
	constexpr size_t MAX_DISTANCE = 32;
	const auto isBarrier = [](const IMLInstruction& inst) {
		return inst.type == IMLType::CALL_IMM || inst.type == IMLType::ATOMIC_CMP_STORE || inst.type == IMLType::JUMP || inst.type == IMLType::CONDITIONAL_JUMP ||
			inst.type == IMLType::CJUMP_CYCLE_CHECK || (inst.type == IMLType::MACRO && inst.operation != IMLOperation::MACRO_COUNT_CYCLES);
	};
	const auto isStateAccess = [](const IMLInstruction& inst) { return inst.type == IMLType::R_NAME || inst.type == IMLType::NAME_R; };
	std::vector<uint8> paired;
	for (IMLSegment* seg : ppcImlGenContext.segmentList2)
	{
		auto& list = seg->imlList;
		paired.assign(list.size(), 0);
		for (size_t i = 0; i + 1 < list.size(); i++)
		{
			const IMLInstruction first = list[i];
			if (!isStateAccess(first) || paired[i])
				continue;
			const bool isStore = first.type == IMLType::NAME_R;
			uint64 touched = 0; // by the instructions in between, one bit for each physical register
			uint64 written = 0;
			boost::container::small_vector<IMLName, 16> stored, accessed;
			for (size_t j = i + 1; j < list.size() && j <= i + MAX_DISTANCE; j++)
			{
				const IMLInstruction inst = list[j];
				if (isBarrier(inst))
					break;
				if (inst.type == first.type && !paired[j] && PPCRecompilerAArch64_canPair(first.op_r_name.name, inst.op_r_name.name))
				{
					const uint64 regBit = uint64(1) << inst.op_r_name.regR.GetRegID();
					if (isStore)
					{
						// the first one waits until here
						if ((written >> first.op_r_name.regR.GetRegID() & 1) == 0 && std::find(accessed.begin(), accessed.end(), first.op_r_name.name) == accessed.end())
						{
							std::rotate(list.begin() + i, list.begin() + i + 1, list.begin() + j);
							std::rotate(paired.begin() + i, paired.begin() + i + 1, paired.begin() + j);
							paired[j - 1] = paired[j] = 1;
							if (j > i + 1)
								i--; // something else is at this place now
							break;
						}
					}
					else if ((touched & regBit) == 0 && inst.op_r_name.regR != first.op_r_name.regR && std::find(stored.begin(), stored.end(), inst.op_r_name.name) == stored.end())
					{
						std::rotate(list.begin() + i + 1, list.begin() + j, list.begin() + j + 1);
						std::rotate(paired.begin() + i + 1, paired.begin() + j, paired.begin() + j + 1);
						paired[i] = paired[i + 1] = 1;
						break;
					}
				}
				IMLUsedRegisters used;
				inst.CheckRegisterUsage(&used);
				used.ForEachAccessedGPR([&](IMLReg reg, bool) { touched |= uint64(1) << reg.GetRegID(); });
				used.ForEachWrittenGPR([&](IMLReg reg) { written |= uint64(1) << reg.GetRegID(); });
				if (isStateAccess(inst))
					accessed.push_back(inst.op_r_name.name);
				if (inst.type == IMLType::NAME_R)
					stored.push_back(inst.op_r_name.name);
			}
		}
	}
}

using IMLSinglePrecisionRegisters = boost::dynamic_bitset<uint64>;

static bool IMLIsSinglePrecisionRegister(const IMLSinglePrecisionRegisters& singlePrecisionRegisters, IMLReg reg)
{
	return reg.GetBaseFormat() == IMLRegFormat::F64 && singlePrecisionRegisters.test(reg.GetRegID());
}

static void IMLUpdateSinglePrecisionRegisters(const IMLInstruction& inst, IMLSinglePrecisionRegisters& singlePrecisionRegisters)
{
	// calls and macros can change registers without reporting them
	if (inst.type == IMLType::CALL_IMM ||
		(inst.type == IMLType::MACRO && inst.operation != IMLOperation::MACRO_COUNT_CYCLES && inst.operation != IMLOperation::MACRO_BARRIER && inst.operation != IMLOperation::MACRO_RESERVE))
	{
		singlePrecisionRegisters.reset();
		return;
	}

	IMLReg result = IMLREG_INVALID;
	bool knownSingle = false;
	if (inst.type == IMLType::FPR_R)
	{
		result = inst.op_fpr_r.regR;
		switch (inst.operation)
		{
		case IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM:
		case IMLOperation::OP_FPR_LOAD_ONE:
			knownSingle = true;
			break;
		case IMLOperation::OP_FPR_NEGATE:
		case IMLOperation::OP_FPR_ABS:
		case IMLOperation::OP_FPR_NEGATIVE_ABS:
			knownSingle = IMLIsSinglePrecisionRegister(singlePrecisionRegisters, result);
			break;
		}
	}
	else if (inst.type == IMLType::FPR_R_R)
	{
		result = inst.op_fpr_r_r.regR;
		switch (inst.operation)
		{
		case IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM:
			knownSingle = true;
			break;
		case IMLOperation::OP_FPR_ASSIGN:
		case IMLOperation::OP_FPR_NEGATE:
		case IMLOperation::OP_FPR_ABS:
		case IMLOperation::OP_FPR_NEGATIVE_ABS:
			knownSingle = IMLIsSinglePrecisionRegister(singlePrecisionRegisters, inst.op_fpr_r_r.regA);
			break;
		default:
			break;
		}
	}
	else if (inst.type == IMLType::FPR_R_R_R_R && inst.operation == IMLOperation::OP_FPR_SELECT)
	{
		result = inst.op_fpr_r_r_r_r.regR;
		knownSingle = IMLIsSinglePrecisionRegister(singlePrecisionRegisters, inst.op_fpr_r_r_r_r.regB) &&
			IMLIsSinglePrecisionRegister(singlePrecisionRegisters, inst.op_fpr_r_r_r_r.regC);
	}

	// check sources before clearing destinations, since they may alias
	IMLUsedRegisters usage;
	inst.CheckRegisterUsage(&usage);
	usage.ForEachWrittenGPR([&](IMLReg reg) { singlePrecisionRegisters.reset(reg.GetRegID()); });
	if (knownSingle)
		singlePrecisionRegisters.set(result.GetRegID());
}

void IMLOptimizer_OptimizeSinglePrecisionStores(ppcImlGenContext_t& ppcImlGenContext)
{
	// use single-precision conversion for stfs values already rounded to single precision
	// only track the lower F64 lane; lfs may load denormals and NaNs
	auto& segments = ppcImlGenContext.segmentList2;
	static const bool s_dedupFrsp = PerfLog::Tunable("jit_dedup_frsp", 1) != 0;
	bool hasStore = false;
	bool hasProducer = false;
	for (size_t i = 0; i < segments.size(); i++)
	{
		segments[i]->momentaryIndex = static_cast<sint32>(i);
		for (auto& inst : segments[i]->imlList)
		{
			if (inst.type == IMLType::FPR_STORE || inst.type == IMLType::FPR_STORE_INDEXED)
				hasStore |= inst.op_storeLoad.mode == PPCREC_FPR_ST_MODE_SINGLE && !inst.op_storeLoad.flags2.notExpanded;
			hasProducer |= (inst.type == IMLType::FPR_R &&
				(inst.operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM || inst.operation == IMLOperation::OP_FPR_LOAD_ONE)) ||
				(inst.type == IMLType::FPR_R_R && inst.operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM);
		}
	}
	if (!hasStore || !hasProducer)
		return;

	// follow executable branches, ignoring register liveness hints
	std::vector<bool> reachable(segments.size(), false);
	std::vector<size_t> workList;
	auto enqueueReachable = [&](IMLSegment* seg)
	{
		if (seg && !reachable[seg->momentaryIndex])
		{
			reachable[seg->momentaryIndex] = true;
			workList.push_back(seg->momentaryIndex);
		}
	};
	for (auto* seg : segments)
	{
		if (seg->isEnterable || seg->list_prevSegments.empty())
			enqueueReachable(seg);
	}
	for (size_t i = 0; i < workList.size(); i++)
	{
		auto* seg = segments[workList[i]];
		enqueueReachable(seg->nextSegmentBranchNotTaken);
		enqueueReachable(seg->nextSegmentBranchTaken);
	}

	// intersect incoming values to keep only known single-precision registers
	const size_t regCount = static_cast<size_t>(ppcImlGenContext.GetMaxRegId()) + 1;
	std::vector<IMLSinglePrecisionRegisters> outputs(segments.size(), IMLSinglePrecisionRegisters(regCount));
	for (size_t i : workList)
		outputs[i].set();
	IMLSinglePrecisionRegisters singlePrecisionRegisters(regCount);
	auto readInput = [&](IMLSegment* seg)
	{
		if (seg->isEnterable || seg->list_prevSegments.empty())
			singlePrecisionRegisters.reset();
		else
		{
			singlePrecisionRegisters.set();
			for (auto* prev : seg->list_prevSegments)
				singlePrecisionRegisters &= outputs[prev->momentaryIndex];
		}
	};
	std::vector<bool> queued = reachable;
	std::queue<size_t> pending;
	for (size_t index : workList)
		pending.push(index);
	while (!pending.empty())
	{
		const size_t index = pending.front();
		pending.pop();
		queued[index] = false;
		auto* seg = segments[index];
		readInput(seg);
		for (const auto& inst : seg->imlList)
			IMLUpdateSinglePrecisionRegisters(inst, singlePrecisionRegisters);
		if (seg->nextSegmentIsUncertain)
			singlePrecisionRegisters.reset();
		if (singlePrecisionRegisters == outputs[index])
			continue;
		outputs[index] = singlePrecisionRegisters;
		for (auto* next : {seg->nextSegmentBranchNotTaken, seg->nextSegmentBranchTaken})
		{
			if (next && !queued[next->momentaryIndex])
			{
				queued[next->momentaryIndex] = true;
				pending.push(next->momentaryIndex);
			}
		}
	}

	// lower stores after all incoming paths have been processed
	for (auto* seg : segments)
	{
		if (!reachable[seg->momentaryIndex])
			continue;
		readInput(seg);
		for (auto& inst : seg->imlList)
		{
			if ((inst.type == IMLType::FPR_STORE || inst.type == IMLType::FPR_STORE_INDEXED) &&
				inst.op_storeLoad.mode == PPCREC_FPR_ST_MODE_SINGLE && !inst.op_storeLoad.flags2.notExpanded &&
				IMLIsSinglePrecisionRegister(singlePrecisionRegisters, inst.op_storeLoad.registerData))
			{
				inst.op_storeLoad.mode = PPCREC_FPR_ST_MODE_SINGLE_FTZ;
			}
			else if (s_dedupFrsp && inst.type == IMLType::FPR_R &&
				inst.operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM &&
				IMLIsSinglePrecisionRegister(singlePrecisionRegisters, inst.op_fpr_r.regR))
			{
				inst.make_no_op();
			}
			else if (s_dedupFrsp && inst.type == IMLType::FPR_R_R &&
				inst.operation == IMLOperation::OP_FPR_ROUND_TO_SINGLE_PRECISION_BOTTOM &&
				IMLIsSinglePrecisionRegister(singlePrecisionRegisters, inst.op_fpr_r_r.regA))
			{
				if (inst.op_fpr_r_r.regR == inst.op_fpr_r_r.regA)
					inst.make_no_op();
				else
					inst.operation = IMLOperation::OP_FPR_ASSIGN;
			}
			IMLUpdateSinglePrecisionRegisters(inst, singlePrecisionRegisters);
		}
	}
}
