#pragma once 

#include "IMLInstruction.h"
#include "IMLSegment.h"

// optimizer passes
void IMLOptimizer_OptimizeDirectFloatCopies(struct ppcImlGenContext_t* ppcImlGenContext);
void IMLOptimizer_OptimizeDirectIntegerCopies(struct ppcImlGenContext_t* ppcImlGenContext);
void PPCRecompiler_optimizePSQLoadAndStore(struct ppcImlGenContext_t* ppcImlGenContext);

void IMLOptimizer_StandardOptimizationPass(ppcImlGenContext_t& ppcImlGenContext);
void IMLOptimizer_OptimizeSinglePrecisionStores(ppcImlGenContext_t& ppcImlGenContext);
void IMLOptimizer_KeepSingles(ppcImlGenContext_t& ppcImlGenContext); // replaces both passes for float copies and stores
void IMLOptimizer_OrderSharedAccesses(ppcImlGenContext_t& ppcImlGenContext); // for functions with atomics
void IMLOptimizer_MarkBranchCompares(ppcImlGenContext_t& ppcImlGenContext);
void IMLOptimizer_ExpandCRReads(ppcImlGenContext_t& ppcImlGenContext);
void IMLOptimizer_ReuseRegisters(ppcImlGenContext_t& ppcImlGenContext, uint64 homes);
void IMLOptimizer_JoinCycleCounts(ppcImlGenContext_t& ppcImlGenContext);
void IMLOptimizer_CopySinglesAsTheyAre(ppcImlGenContext_t& ppcImlGenContext); // after KeepSingles, before dead code is removed
bool IMLOptimizer_CanPairGuestAccesses(const IMLInstruction& a, const IMLInstruction& b); // two neighbouring words
void IMLOptimizer_PairGuestAccesses(ppcImlGenContext_t& ppcImlGenContext); // after register allocation
void IMLOptimizer_PairStateAccesses(ppcImlGenContext_t& ppcImlGenContext); // after register allocation

// At the edge of a function the condition bits outside of cr2-cr4, the carry and CTR hold nothing for the other side, so they
// are neither computed nor written back. The volatile general purpose and float registers are left alone: Watch Dogs
// crashes without them, its compiler knows which ones a function really changes.
// perf/tuning.txt jit_abi=0 turns it off, jit_abi_poison=1 writes junk there instead, to find a game that counts on one.
bool IMLAbi_IsOn();
bool IMLSingles_IsOn(); // perf/tuning.txt jit_singles=0 turns IMLOptimizer_KeepSingles off
bool IMLAbi_IsDeadAtReturn(IMLName name);
bool IMLAbi_IsDeadAtCall(IMLName name);

// per segment (momentaryIndex): the registers whose value is read in it or later, and those which are read after it
struct IMLRegisterNeeds
{
	IMLRASegmentRegisterBits atStart;
	IMLRASegmentRegisterBits atEnd;
};
void IMLOptimizer_ComputeRegisterNeeds(ppcImlGenContext_t& ppcImlGenContext, IMLRegisterNeeds& needs);

// debug
void IMLDebug_DisassembleInstruction(const IMLInstruction& inst, std::string& disassemblyLineOut);
void IMLDebug_DumpSegment(struct ppcImlGenContext_t* ctx, IMLSegment* imlSegment, bool printLivenessRangeInfo = false);
void IMLDebug_Dump(struct ppcImlGenContext_t* ppcImlGenContext, bool printLivenessRangeInfo = false);
