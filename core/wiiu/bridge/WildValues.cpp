// SPDX-License-Identifier: GPL-3.0-or-later
// See WildValues.h
#include "WildValues.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/HW/Latte/ISA/LatteReg.h"
#include "Cafe/HW/Latte/Core/LatteConst.h"
#include "Cafe/HW/Latte/Core/LatteShaderAssembly.h"
#include "Cafe/HW/Latte/Core/FetchShader.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerInternal.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerInstructions.h"

namespace
{
// what a value can be, besides a finite number above zero
enum : uint8
{
	kPlusInf = 1,
	kMinusInf = 2, // only together with kNegative
	kNaN = 4,
	kNegative = 8, // below zero, or -0
	kZero = 16,
	kInf = kPlusInf | kMinusInf,
	kWild = kInf | kNaN,
	kNumber = kNegative | kZero, // any finite number
	kAnything = kWild | kNumber,
};

struct Value
{
	uint8 can = kNumber;
	uint32 id = 0; // values with the same id are the same number
};

// parts of an id: the absolute value or the opposite of that number
constexpr uint32 kAbs = 0x40000000, kMinus = 0x20000000, kSigns = kAbs | kMinus;

struct State
{
	std::array<Value, LATTE_NUM_GPR * 4> gpr;
};

class Tracker
{
public:
	explicit Tracker(LatteDecompilerShaderContext& context) : shader(context)
	{
		for (Value& value : state.gpr)
			value.id = nextId++;
	}

	bool Run()
	{
		auto& code = shader.cfInstructions;
		uint32 passes = 0;
		for (size_t i = 0; i < code.size(); i++)
		{
			LatteDecompilerCFInstruction& cf = code[i];
			clause = (uint32)i;
			switch (cf.type)
			{
			case GPU7_CF_INST_ALU:
			case GPU7_CF_INST_ALU_PUSH_BEFORE:
			case GPU7_CF_INST_ALU_POP_AFTER:
			case GPU7_CF_INST_ALU_POP2_AFTER:
			case GPU7_CF_INST_ALU_BREAK:
			case GPU7_CF_INST_ALU_ELSE_AFTER:
				Calculate(cf);
				if (cf.type == GPU7_CF_INST_ALU_PUSH_BEFORE)
					saved.push_back(state);
				else if (cf.type == GPU7_CF_INST_ALU_ELSE_AFTER && !Join())
					return false;
				else if (cf.type == GPU7_CF_INST_ALU_POP_AFTER && !Pop(1))
					return false;
				else if (cf.type == GPU7_CF_INST_ALU_POP2_AFTER && !Pop(2))
					return false;
				break;
			case GPU7_CF_INST_TEX:
				for (const auto& instruction : cf.instructionsTEX)
					Fetch(instruction);
				break;
			case GPU7_CF_INST_ELSE:
				if (!Join())
					return false;
				break;
			case GPU7_CF_INST_POP:
				if (!Pop(cf.popCount))
					return false;
				break;
			case GPU7_CF_INST_LOOP_START_DX10:
			case GPU7_CF_INST_LOOP_START_NO_AL:
				loops.push_back({i, state, saved.size()});
				break;
			case GPU7_CF_INST_LOOP_BREAK:
				break; // inside loops values only gain possibilities, so the end of the loop covers this way out
			case GPU7_CF_INST_LOOP_END:
			{
				if (loops.empty() || saved.size() != loops.back().depth)
					return false;
				Loop& loop = loops.back();
				if (Merge(state, loop.state))
				{
					if (++passes > 200)
						return false;
					loop.state = state;
					i = loop.start; // again, with what the first time through left behind
				}
				else
					loops.pop_back();
				break;
			}
			case GPU7_CF_INST_EXPORT:
			case GPU7_CF_INST_EXPORT_DONE:
			case GPU7_CF_INST_MEM_STREAM0_WRITE:
			case GPU7_CF_INST_MEM_STREAM1_WRITE:
			case GPU7_CF_INST_MEM_RING_WRITE:
			case GPU7_CF_INST_CALL_FS: // the vertices of the game: numbers, like its constants
				break;
			default:
				return false;
			}
		}
		return loops.empty();
	}

private:
	struct Loop
	{
		size_t start;
		State state;
		size_t depth;
	};
	using Instruction = LatteDecompilerALUInstruction;

	LatteDecompilerShaderContext& shader;
	State state;
	std::vector<State> saved;
	std::vector<Loop> loops;
	std::array<Value, 5> previous; // PV and PS
	uint32 nextId = 1, clause = 0;

	// into <a> what either can be; true when that is more than <b>
	bool Merge(State& a, const State& b)
	{
		bool more = false;
		for (size_t i = 0; i < a.gpr.size(); i++)
		{
			Value& x = a.gpr[i];
			const Value& y = b.gpr[i];
			if (x.id != y.id)
				x = {(uint8)(x.can | y.can), nextId++};
			more |= x.can != y.can;
		}
		return more;
	}
	bool Join()
	{
		if (saved.empty())
			return false;
		Merge(state, saved.back());
		return true;
	}
	bool Pop(uint32 count)
	{
		for (; count > 0; count--)
		{
			if (!Join())
				return false;
			saved.pop_back();
		}
		return true;
	}

	void Store(uint32 index, Value value)
	{
		if (!loops.empty())
			value = {(uint8)(value.can | state.gpr[index].can), nextId++};
		state.gpr[index] = value;
	}

	static uint8 OfBits(uint32 bits)
	{
		if ((bits & 0x7fffffff) > 0x7f800000)
			return kNaN;
		uint8 can = (bits >> 31) ? kNegative : 0;
		if ((bits & 0x7fffffff) == 0)
			can |= kZero;
		if ((bits & 0x7fffffff) == 0x7f800000)
			can |= (bits >> 31) ? kMinusInf : kPlusInf;
		return can;
	}

	Value Operand(const Instruction& instruction, uint32 index)
	{
		const auto& operand = instruction.sourceOperand[index];
		const uint32 sel = operand.sel;
		Value value;
		if (GPU7_ALU_SRC_IS_GPR(sel))
			value = operand.rel ? Value{kAnything, nextId++} : state.gpr[sel * 4 + operand.chan];
		else if (GPU7_ALU_SRC_IS_CONST_0F(sel))
			value = {kZero, nextId++};
		else if (GPU7_ALU_SRC_IS_CONST_1F(sel) || GPU7_ALU_SRC_IS_CONST_0_5F(sel))
			value = {0, nextId++};
		else if (GPU7_ALU_SRC_IS_CONST_1I(sel))
			value = {kZero, nextId++};
		else if (GPU7_ALU_SRC_IS_CONST_M1I(sel))
			value = {kNaN, nextId++};
		else if (GPU7_ALU_SRC_IS_LITERAL(sel))
			value = {OfBits(instruction.literalData.w[operand.chan]), nextId++};
		else if (GPU7_ALU_SRC_IS_PV(sel))
			value = previous[operand.chan];
		else if (GPU7_ALU_SRC_IS_PS(sel))
			value = previous[4];
		else // a constant of the game
			value = {kNumber, operand.rel ? nextId++ : 0x80000000u | clause << 12 | sel << 2 | operand.chan};
		if (operand.abs)
		{
			value.can = (value.can & (kPlusInf | kNaN | kZero)) | ((value.can & kMinusInf) ? kPlusInf : 0);
			value.id = (value.id | kAbs) & ~kMinus;
		}
		if (operand.neg)
		{
			const uint8 can = value.can;
			value = {(uint8)((can & (kNaN | kZero)) | kNegative | ((can & kPlusInf) ? kMinusInf : 0) | ((can & kMinusInf) ? kPlusInf : 0)), value.id ^ kMinus};
		}
		return value;
	}

	static bool AboveZero(uint8 can) { return (can & kAnything) == 0; }

	Value Product(const Value& a, const Value& b, bool ieee)
	{
		const uint8 any = a.can | b.can;
		Value result{(uint8)(kZero | (any & kNaN))};
		if (a.id != b.id) // a square is never below zero
			result.can |= any & kNegative;
		if (any & kInf)
			result.can |= (result.can & kNegative) ? kInf : kPlusInf;
		if (ieee && (any & kInf) && (any & kZero))
			result.can |= kNaN;
		return result;
	}
	Value Sum(const Value& a, const Value& b)
	{
		const uint8 any = a.can | b.can;
		Value result{(uint8)(any & (kWild | kNegative))};
		if ((any & kInf) == kInf)
			result.can |= kNaN;
		if ((any & kNegative) || (a.can & b.can & kZero))
			result.can |= kZero;
		return result;
	}

	// 1 / 0 and the like: when nothing else is wild about the result, the shader limits it to numbers whose squares are
	// still finite. 0 times that is 0 as on the console, and all that is calculated from it can do without the special rule
	Value Limit(Instruction& instruction, uint8 can)
	{
		instruction.limitResult = (can & kNaN) ? 0 : can & kInf;
		return {instruction.limitResult ? (uint8)(can & ~kInf) : can};
	}

	// one instruction, or the four of a dot product
	Value Evaluate(Instruction& instruction)
	{
		const Value a = Operand(instruction, 0);
		const uint8 x = a.can;
		if (instruction.isOP3)
		{
			const Value b = Operand(instruction, 1), c = Operand(instruction, 2);
			switch (instruction.opcode)
			{
			case ALU_OP3_INST_MULADD:
			case ALU_OP3_INST_MULADD_M2:
			case ALU_OP3_INST_MULADD_M4:
			case ALU_OP3_INST_MULADD_D2:
			case ALU_OP3_INST_MULADD_IEEE:
				return Sum(Product(a, b, instruction.opcode == ALU_OP3_INST_MULADD_IEEE), c);
			case ALU_OP3_INST_CMOVE:
			case ALU_OP3_INST_CMOVGT:
			case ALU_OP3_INST_CMOVGE:
			case ALU_OP3_INST_CNDE_INT:
			case ALU_OP3_INST_CNDGT_INT:
			case ALU_OP3_INST_CMOVGE_INT:
				return {(uint8)(b.can | c.can)};
			default:
				return {kAnything};
			}
		}
		switch (instruction.opcode)
		{
		case ALU_OP2_INST_MOV:
			return a;
		case ALU_OP2_INST_ADD:
			return Sum(a, Operand(instruction, 1));
		case ALU_OP2_INST_MUL:
		case ALU_OP2_INST_MUL_IEEE:
			return Product(a, Operand(instruction, 1), instruction.opcode == ALU_OP2_INST_MUL_IEEE);
		case ALU_OP2_INST_MAX:
		case ALU_OP2_INST_MAX_DX10:
		case ALU_OP2_INST_MIN:
		case ALU_OP2_INST_MIN_DX10:
		{
			const Value b = Operand(instruction, 1);
			const uint8 y = b.can;
			const bool max = instruction.opcode == ALU_OP2_INST_MAX || instruction.opcode == ALU_OP2_INST_MAX_DX10;
			const bool dx10 = instruction.opcode == ALU_OP2_INST_MAX_DX10 || instruction.opcode == ALU_OP2_INST_MIN_DX10;
			// NaN gives the other operand, except that the plain forms return a NaN on the right
			Value result{(uint8)((dx10 ? x & y : y) & kNaN)};
			const auto either = [&](uint8 bit) { return (x | y) & bit; };
			const auto both = [&](uint8 bit) { return ((x & bit) && (y & (bit | kNaN))) || ((y & bit) && (x & (bit | kNaN))) ? bit : (uint8)0; };
			result.can |= max ? either(kPlusInf) | both(kMinusInf) | both(kNegative) : both(kPlusInf) | either(kMinusInf) | either(kNegative);
			if (max ? !AboveZero(x & ~kPlusInf) && !AboveZero(y & ~kPlusInf) : (x | y) & (kZero | kNegative))
				result.can |= kZero;
			return result;
		}
		case ALU_OP2_INST_FLOOR:
		case ALU_OP2_INST_TRUNC:
		case ALU_OP2_INST_RNDNE:
			return {(uint8)(x | kZero)};
		case ALU_OP2_INST_FRACT:
			return {(uint8)(kZero | ((x & kWild) ? kNaN : 0))};
		case ALU_OP2_INST_SIN:
		case ALU_OP2_INST_COS:
			return {(uint8)(kNumber | ((x & kWild) ? kNaN : 0))};
		case ALU_OP2_INST_EXP_IEEE:
			return {(uint8)(kZero | (x & (kPlusInf | kNaN)))};
		case ALU_OP2_INST_LOG_IEEE:
		case ALU_OP2_INST_LOG_CLAMPED:
		{
			uint8 can = kNumber | (x & kNaN);
			if (instruction.opcode == ALU_OP2_INST_LOG_IEEE)
				can |= (x & kPlusInf) | ((x & (kZero | kNegative)) ? kMinusInf : 0);
			return Limit(instruction, can);
		}
		case ALU_OP2_INST_SQRT_IEEE:
			return {(uint8)((x & (kZero | kPlusInf | kNaN)) | ((x & kNegative) ? kNaN | kZero : 0))};
		case ALU_OP2_INST_RECIP_IEEE:
		case ALU_OP2_INST_RECIP_CLAMPED:
		case ALU_OP2_INST_RECIP_FF:
		{
			uint8 can = (uint8)((x & (kNegative | kNaN)) | ((x & kInf) || instruction.opcode == ALU_OP2_INST_RECIP_FF ? kZero : 0));
			if (instruction.opcode == ALU_OP2_INST_RECIP_IEEE && (x & kZero))
				can |= (x & kNegative) ? kInf : kPlusInf;
			return Limit(instruction, can);
		}
		case ALU_OP2_INST_RECIPSQRT_IEEE:
		case ALU_OP2_INST_RECIPSQRT_CLAMPED:
		case ALU_OP2_INST_RECIPSQRT_FF:
		{
			uint8 can = (uint8)((x & kNaN) | ((x & kNegative) ? kNaN | kNegative : 0) | ((x & kPlusInf) || instruction.opcode == ALU_OP2_INST_RECIPSQRT_FF ? kZero : 0));
			if (instruction.opcode == ALU_OP2_INST_RECIPSQRT_IEEE && (x & kZero))
				can |= (x & kNegative) ? kInf : kPlusInf;
			return Limit(instruction, can);
		}
		case ALU_OP2_INST_SETE:
		case ALU_OP2_INST_SETGT:
		case ALU_OP2_INST_SETGE:
		case ALU_OP2_INST_SETNE:
		case ALU_OP2_INST_UINT_TO_FLOAT:
			return {kZero};
		case ALU_OP2_INST_INT_TO_FLOAT:
			return {kNumber};
		case ALU_OP2_INST_SETE_DX10:
		case ALU_OP2_INST_SETGT_DX10:
		case ALU_OP2_INST_SETGE_DX10:
		case ALU_OP2_INST_SETNE_DX10:
		case ALU_OP2_INST_SETE_INT:
		case ALU_OP2_INST_SETNE_INT:
		case ALU_OP2_INST_SETGT_INT:
		case ALU_OP2_INST_SETGE_INT:
		case ALU_OP2_INST_SETGT_UINT:
		case ALU_OP2_INST_SETGE_UINT:
			return {kNaN | kZero}; // no bit or every bit
		case ALU_OP2_INST_AND_INT:
		{
			// clearing bits of a finite number leaves a finite number. A constant of the game may be a mask instead
			uint8 can = kAnything;
			for (uint32 i = 0; i < 2; i++)
			{
				const uint32 sel = instruction.sourceOperand[i].sel;
				if (GPU7_ALU_SRC_IS_CBANK0(sel) || GPU7_ALU_SRC_IS_CBANK1(sel) || GPU7_ALU_SRC_IS_CFILE(sel))
					continue;
				const uint8 y = Operand(instruction, i).can;
				if (!(y & kWild))
					can &= y | kZero;
			}
			return {can};
		}
		default:
			return {kAnything};
		}
	}

	void Mark(Instruction& instruction)
	{
		const uint32 count = instruction.isOP3 ? 3 : 2;
		uint8 wild = 0;
		for (uint32 i = 0; i < count; i++)
			wild |= (Operand(instruction, i).can & kWild) ? 1 << i : 0;
		instruction.wildOperands = wild;
	}

	static bool IsReduction(const Instruction& instruction)
	{
		return !instruction.isOP3 && (instruction.opcode == ALU_OP2_INST_DOT4 || instruction.opcode == ALU_OP2_INST_DOT4_IEEE || instruction.opcode == ALU_OP2_INST_CUBE);
	}

	void Calculate(LatteDecompilerCFInstruction& cf)
	{
		auto& code = cf.instructionsALU;
		for (Value& value : previous)
			value = {kAnything, nextId++};
		for (size_t start = 0; start < code.size();)
		{
			size_t end = start + 1;
			while (end < code.size() && code[end].indexInGroup != 0)
				end++;
			std::array<Value, 5> results = previous;
			for (size_t i = start; i < end; i++)
			{
				Instruction& instruction = code[i];
				if (!instruction.isOP3 && instruction.opcode == ALU_OP2_INST_NOP)
					continue;
				Value result;
				size_t count = 1;
				if (IsReduction(instruction) && i + 4 <= end)
				{
					count = 4;
					result = {instruction.opcode == ALU_OP2_INST_CUBE ? (uint8)kNumber : (uint8)kZero};
					for (size_t c = 0; c < 4; c++)
					{
						Mark(code[i + c]);
						const Value a = Operand(code[i + c], 0), b = Operand(code[i + c], 1);
						if (instruction.opcode == ALU_OP2_INST_CUBE)
							result.can |= ((a.can | b.can) & kWild) ? kAnything : 0;
						else if ((a.can | b.can) == kZero || a.can == kZero || b.can == kZero) // nothing to add, and 0 * x is 0
							result.can |= (instruction.opcode == ALU_OP2_INST_DOT4_IEEE && ((a.can | b.can) & kWild)) ? kNaN : 0;
						else
							result = Sum(result, Product(a, b, instruction.opcode == ALU_OP2_INST_DOT4_IEEE));
					}
				}
				else
				{
					Mark(instruction);
					result = Evaluate(instruction);
				}
				for (size_t c = 0; c < count; c++)
				{
					Instruction& part = code[i + c];
					Value value = result;
					if (count > 1 || value.id == 0)
						value.id = c == 0 || instruction.opcode == ALU_OP2_INST_CUBE ? nextId++ : results[code[i].aluUnit].id;
					if (part.omod != ALU_OMOD_NONE)
						value = {value.can, nextId++};
					if (part.destClamp)
						value = {(uint8)((value.can & (kZero | kNegative | kNaN | kMinusInf)) ? kZero : 0), nextId++};
					results[part.aluUnit] = value;
				}
				i += count - 1;
			}
			// the whole group reads before any of it writes
			for (size_t i = start; i < end; i++)
			{
				const Instruction& instruction = code[i];
				if (!instruction.writeMask || (!instruction.isOP3 && instruction.opcode == ALU_OP2_INST_NOP))
					continue;
				const Value& value = results[instruction.aluUnit];
				if (instruction.destRel)
				{
					for (Value& any : state.gpr) // could be any of them
						any = {(uint8)(any.can | value.can), nextId++};
				}
				else
					Store(instruction.destGpr * 4 + instruction.destElem, value);
			}
			previous = results;
			start = end;
		}
	}

	void Fetch(const LatteDecompilerTEXInstruction& instruction)
	{
		uint8 can = kAnything;
		switch (instruction.opcode)
		{
		case GPU7_TEX_INST_LD:
		case GPU7_TEX_INST_SAMPLE:
		case GPU7_TEX_INST_SAMPLE_L:
		case GPU7_TEX_INST_SAMPLE_LB:
		case GPU7_TEX_INST_SAMPLE_LZ:
		case GPU7_TEX_INST_SAMPLE_G:
		case GPU7_TEX_INST_FETCH4:
		{
			const sint32 unit = instruction.textureFetch.textureIndex;
			if (shader.shaderType == LatteConst::ShaderType::Pixel && unit >= 0 && unit < LATTE_NUM_MAX_TEX_UNITS)
			{
				static constexpr uint8 kinds[4] = {kZero, kNumber, kAnything, kAnything};
				can = kinds[EmuCoreD_TextureValueKind(shader.contextRegisters + Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + unit * 7)];
			}
			break;
		}
		case GPU7_TEX_INST_SAMPLE_C:
		case GPU7_TEX_INST_SAMPLE_C_L:
		case GPU7_TEX_INST_SAMPLE_C_LZ:
			can = kZero;
			break;
		case GPU7_TEX_INST_VFETCH: // a constant of the game
			can = kNumber;
			break;
		case GPU7_TEX_INST_SET_GRADIENTS_H:
		case GPU7_TEX_INST_SET_GRADIENTS_V:
		case GPU7_TEX_INST_SET_CUBEMAP_INDEX:
			return; // no result
		}
		if (instruction.dstGpr < 0 || instruction.dstGpr >= LATTE_NUM_GPR)
			return;
		for (uint32 c = 0; c < 4; c++)
		{
			const sint8 sel = instruction.dstSel[c];
			if (sel == 7)
				continue;
			Store(instruction.dstGpr * 4 + c, {sel == 4 ? (uint8)kZero : sel == 5 ? (uint8)0 : can, nextId++});
		}
	}
};
} // namespace

unsigned EmuCoreD_TextureValueKind(const unsigned* textureRegisters)
{
	using enum Latte::E_HWFMT;
	const uint32 word1 = textureRegisters[1], word4 = textureRegisters[4];
	if (((word4 >> 8) & 3) == 1)
		return 3;
	switch ((Latte::E_HWFMT)((word1 >> 26) & 0x3f))
	{
	case HWFMT_16_FLOAT:
	case HWFMT_32_FLOAT:
	case HWFMT_16_16_FLOAT:
	case HWFMT_8_24_FLOAT:
	case HWFMT_24_8_FLOAT:
	case HWFMT_10_11_11_FLOAT:
	case HWFMT_11_11_10_FLOAT:
	case HWFMT_X24_8_32_FLOAT:
	case HWFMT_32_32_FLOAT:
	case HWFMT_16_16_16_16_FLOAT:
	case HWFMT_32_32_32_32_FLOAT:
	case HWFMT_16_16_16_FLOAT:
	case HWFMT_32_32_32_FLOAT:
		return 2;
	default:
		return (word4 & 0xff) ? 1 : 0;
	}
}

bool EmuCoreD_FindWildValues(LatteDecompilerShaderContext* context)
{
	if (Tracker(*context).Run())
		return true;
	for (auto& cf : context->cfInstructions)
		for (auto& instruction : cf.instructionsALU)
			instruction.wildOperands = 7, instruction.limitResult = 0;
	return false;
}
