#include "PPCRecompiler.h"
#include "PPCRecompilerIml.h"

void PPCRecompilerIML_isolateEnterableSegments(ppcImlGenContext_t* ppcImlGenContext)
{
	size_t initialSegmentCount = ppcImlGenContext->segmentList2.size();
	for (size_t i = 0; i < initialSegmentCount; i++)
	{
		IMLSegment* imlSegment = ppcImlGenContext->segmentList2[i];
		if (imlSegment->list_prevSegments.empty() == false && imlSegment->isEnterable)
		{
			// spawn new segment at end
			PPCRecompilerIml_insertSegments(ppcImlGenContext, ppcImlGenContext->segmentList2.size(), 1);
			IMLSegment* entrySegment = ppcImlGenContext->segmentList2[ppcImlGenContext->segmentList2.size()-1];
			entrySegment->isEnterable = true;
			entrySegment->enterPPCAddress = imlSegment->enterPPCAddress;
			entrySegment->isResumeEntry = imlSegment->isResumeEntry;
			entrySegment->isAfterCall = imlSegment->isAfterCall;
			// create jump instruction
			PPCRecompiler_pushBackIMLInstructions(entrySegment, 0, 1);
			entrySegment->imlList.data()[0].make_jump();
			IMLSegment_SetLinkBranchTaken(entrySegment, imlSegment);
			// remove enterable flag from original segment
			imlSegment->isEnterable = false;
			imlSegment->enterPPCAddress = 0;
			imlSegment->isResumeEntry = false;
			imlSegment->isAfterCall = false;
		}
	}

	// A loop whose time slice ends leaves the code and comes back through an entry, which may need other registers than the
	// segment behind the check
	std::unordered_map<uint32, IMLSegment*> entries;
	for (IMLSegment* seg : ppcImlGenContext->segmentList2)
	{
		if (seg->isEnterable)
			entries.emplace(seg->enterPPCAddress, seg);
	}
	for (IMLSegment* seg : ppcImlGenContext->segmentList2)
	{
		if (!seg->deadCodeEliminationHintSeg || seg->imlList.empty())
			continue;
		const IMLInstruction& last = seg->imlList.back();
		if (last.type != IMLType::MACRO || last.operation != IMLOperation::MACRO_LEAVE)
			continue;
		const auto entry = entries.find(last.op_macro.param);
		if (entry == entries.end())
			continue;
		std::erase(seg->deadCodeEliminationHintSeg->list_deadCodeHintBy, seg);
		seg->deadCodeEliminationHintSeg = nullptr;
		seg->SetNextSegmentForOverwriteHints(entry->second);
	}
}
