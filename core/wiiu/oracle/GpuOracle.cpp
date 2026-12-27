// SPDX-License-Identifier: GPL-3.0-or-later
// Random programs of the console's shader processor. Each runs in the reference below and, translated by the core, on the
// device's GPU, for 64 sets of input values at once. Values the console defines exactly must be equal; results of rounding
// and of approximations get a tolerance, and nothing computed from those is compared any more.
#include "Oracle.h"
#include "GpuDevice.h"
#include "OracleRenderer.h"

#include "Cafe/HW/Latte/Core/LatteShaderAssembly.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/HW/Latte/Core/FetchShader.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerInstructions.h"
#include "util/helpers/StringBuf.h"

#include <cmath>
#include <map>
#include <sstream>

namespace oracle
{
	namespace
	{
		constexpr uint32 kRegs = 8;      // R0..R7 start as C0..C7 and are what the shader exports
		constexpr uint32 kConstants = 8;
		constexpr uint32 kLoopTrips = 5;

		struct Rng
		{
			uint64 state;
			uint32 Next()
			{
				state += 0x9E3779B97F4A7C15ull;
				uint64 z = state;
				z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull, z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
				return (uint32)(z ^ (z >> 31));
			}
			uint32 Below(uint32 limit) { return Next() % limit; }
			bool Chance(uint32 percent) { return Below(100) < percent; }
		};
		Rng rng{1};
		bool s_edges = false; // out-of-range conversions, wide shifts, infinities: compared in the suite of single instructions

		bool s_everywhere = false; // the console's 0 * x for every product, also where bridge/WildValues.h finds it pointless

		// ---- values ----

		enum class Trust : uint8 { Exact, Zero /* of either sign */, Near, Unknown };
		struct Val
		{
			uint32 bits = 0;
			Trust trust = Trust::Exact;
			float tolerance = 0.0f;
			bool signChanged = false; // by a source modifier: which NaN that leaves is up to the GPU

			float F() const { return std::bit_cast<float>(bits); }
			bool Denormal() const { return (bits & 0x7F800000) == 0 && (bits & 0x7FFFFFFF) != 0; }
			bool FloatKnown() const { return (trust == Trust::Exact && !Denormal()) || trust == Trust::Zero; }
			bool IntKnown() const { return trust == Trust::Exact; }
		};
		const Val kUnknown{0, Trust::Unknown};

		bool Overflows(double v) { return std::isfinite(v) && std::fabs(v) > FLT_MAX; }
		Val Int(uint32 bits) { return {bits}; }
		Val Near(double value, double tolerance)
		{
			const float f = (float)value;
			if (f != 0.0f && std::fabs(f) < 1e-36f)
				return kUnknown;
			return {std::bit_cast<uint32>(f), Trust::Near, (float)tolerance};
		}
		// an exactly computed value: exact when a float holds it
		Val Rounded(double value, double magnitude)
		{
			if (std::isnan(value) || std::isinf(value))
				return Near(value, 0.0);
			if (value == 0.0)
				return {0, Trust::Zero};
			if (Overflows(value) && !s_edges) // a scale behind it may be computed in one step
				return kUnknown;
			const float f = (float)value;
			if ((double)f == value && std::fabs(f) > 1e-36f && !std::isinf(f))
				return Int(std::bit_cast<uint32>(f));
			return Near(value, std::max(std::fabs(value), magnitude) * 0x1p-21);
		}

		bool Matches(const Val& expected, uint32 actual)
		{
			const float want = expected.F(), got = std::bit_cast<float>(actual);
			switch (expected.trust)
			{
			case Trust::Unknown: return true;
			case Trust::Zero: return (actual & 0x7FFFFFFF) == 0;
			case Trust::Exact: return expected.bits == actual;
			case Trust::Near: break;
			}
			if (std::isnan(want) || std::isnan(got))
				return std::isnan(want) && std::isnan(got);
			return want == got || std::fabs(want - got) <= expected.tolerance;
		}

		// ---- instructions ----

		enum : uint8 { kFloatIn = 1, kIntIn = 2, kUnsigned = 4, kFloatOut = 8, kTransOnly = 16, kOp3 = 32, kPredicate = 64, kReduction = 128 };
		struct Op
		{
			const char* name;
			uint16 code;
			uint8 sources;
			uint8 flags;
			Val (*run)(const Val& a, const Val& b, const Val& c);
			bool hidden = false; // placed by the generator itself
		};

		using R = const Val&;
		double D(R v) { return v.F(); }
		// The console's MIN and MAX hand a NaN in the second operand on. The GPU compilers make their own minimum of the same
		// comparison, which returns the number: the deviation is wanted, black dots are all a NaN is good for
		bool Comparable(const Val& a, const Val& b) { return a.FloatKnown() && b.FloatKnown() && !std::isnan(b.F()); }
		// GPU compilers drop a factor that is always zero, so what an IEEE product with NaN or infinity gives is left open
		bool ZeroMeetsNan(double a, double b) { return !s_edges && std::isnan(a * b) && (a == 0.0 || b == 0.0); }
		double MulZero(double a, double b) { return a == 0.0 || b == 0.0 ? 0.0 : a * b; }

		template<typename TCompare> Val SetFloat(R a, R b, TCompare compare, uint32 yes)
		{
			return a.FloatKnown() && b.FloatKnown() ? Int(compare(a.F(), b.F()) ? yes : 0u) : kUnknown;
		}
		template<typename TCompute> Val OnInts(R a, R b, TCompute compute) { return a.IntKnown() && b.IntKnown() ? Int((uint32)compute(a.bits, b.bits)) : kUnknown; }
		template<typename TCompute> Val OnFloat(R a, TCompute compute) { return a.FloatKnown() ? compute(D(a)) : kUnknown; }
		Val Picked(const Val& v) { return std::isnan(v.F()) ? Near(NAN, 0.0) : v.FloatKnown() && (v.bits & 0x7FFFFFFF) == 0 ? Val{0, Trust::Zero} : v; }
		Val MulAdd(R a, R b, R c, double scale, bool ieee)
		{
			if (!a.FloatKnown() || !b.FloatKnown() || !c.FloatKnown())
				return kUnknown;
			const double product = ieee ? D(a) * D(b) : MulZero(D(a), D(b)), sum = (product + D(c)) * scale;
			const double magnitude = std::max(std::fabs(product), std::fabs(D(c))) * scale;
			if (ieee && ZeroMeetsNan(D(a), D(b)))
				return kUnknown;
			if (product != 0.0 && std::fabs(product) < 1e-30) // the part a flushed denormal would lose
				return kUnknown;
			if (Overflows(product) || Overflows(product + D(c))) // infinite in between or not
				return kUnknown;
			if ((double)(float)product != product || (double)(float)(product + D(c)) != product + D(c)) // fused or not
				return std::isfinite(sum) ? Near(sum, magnitude * 0x1p-21) : Near(sum, 0.0);
			return Rounded(sum, magnitude);
		}
		Val Shift(R a, R b, uint32 (*shift)(uint32, uint32))
		{
			return a.IntKnown() && b.IntKnown() && (s_edges || b.bits < 32) ? Int(shift(a.bits, b.bits & 31)) : kUnknown;
		}
		Val Reciprocal(R a, bool root, int kind) // kind: 0 IEEE, 1 clamped, 2 infinity becomes zero
		{
			if (!a.FloatKnown() || a.trust == Trust::Zero || (D(a) == 0.0 && !s_edges) || (root && D(a) < 0.0))
				return kUnknown;
			const double r = root ? 1.0 / std::sqrt(D(a)) : 1.0 / D(a);
			if (std::isinf(r) && kind)
				return kind == 1 ? Int(std::bit_cast<uint32>(std::copysign(FLT_MAX, (float)r))) : Val{0, Trust::Zero};
			return Near(r, std::isfinite(r) ? std::fabs(r) * 1e-5 : 0.0);
		}

#define F_OP(expression) [](R a, R b, R c) -> Val { return expression; }
		const std::vector<Op>& Ops()
		{
			static const std::vector<Op> ops{
				{"MOV", 0x19, 1, 0, F_OP(a)},
				{"ADD", 0x00, 2, kFloatIn | kFloatOut, F_OP((a.FloatKnown() && b.FloatKnown() ? Rounded(D(a) + D(b), std::max(std::fabs(D(a)), std::fabs(D(b)))) : kUnknown))},
				{"MUL", 0x01, 2, kFloatIn | kFloatOut, F_OP((a.FloatKnown() && b.FloatKnown() ? Rounded(MulZero(D(a), D(b)), 0) : kUnknown))},
				{"MUL_IEEE", 0x02, 2, kFloatIn | kFloatOut, F_OP((a.FloatKnown() && b.FloatKnown() && !ZeroMeetsNan(D(a), D(b)) ? Rounded(D(a) * D(b), 0) : kUnknown))},
				{"MAX", 0x03, 2, kFloatIn | kFloatOut, F_OP((Comparable(a, b) ? Picked(a.F() >= b.F() ? a : b) : kUnknown))},
				{"MIN", 0x04, 2, kFloatIn | kFloatOut, F_OP((Comparable(a, b) ? Picked(a.F() < b.F() ? a : b) : kUnknown))},
				{"MAX_DX10", 0x05, 2, kFloatIn | kFloatOut, F_OP((a.FloatKnown() && b.FloatKnown() ? Picked(std::isnan(b.F()) || a.F() >= b.F() ? a : b) : kUnknown))},
				{"MIN_DX10", 0x06, 2, kFloatIn | kFloatOut, F_OP((a.FloatKnown() && b.FloatKnown() ? Picked(std::isnan(b.F()) || a.F() < b.F() ? a : b) : kUnknown))},
				{"SETE", 0x08, 2, kFloatIn | kFloatOut, F_OP(SetFloat(a, b, std::equal_to<float>(), 0x3F800000))},
				{"SETGT", 0x09, 2, kFloatIn | kFloatOut, F_OP(SetFloat(a, b, std::greater<float>(), 0x3F800000))},
				{"SETGE", 0x0A, 2, kFloatIn | kFloatOut, F_OP(SetFloat(a, b, std::greater_equal<float>(), 0x3F800000))},
				{"SETNE", 0x0B, 2, kFloatIn | kFloatOut, F_OP(SetFloat(a, b, std::not_equal_to<float>(), 0x3F800000))},
				{"SETE_DX10", 0x0C, 2, kFloatIn, F_OP(SetFloat(a, b, std::equal_to<float>(), ~0u))},
				{"SETGT_DX10", 0x0D, 2, kFloatIn, F_OP(SetFloat(a, b, std::greater<float>(), ~0u))},
				{"SETGE_DX10", 0x0E, 2, kFloatIn, F_OP(SetFloat(a, b, std::greater_equal<float>(), ~0u))},
				{"SETNE_DX10", 0x0F, 2, kFloatIn, F_OP(SetFloat(a, b, std::not_equal_to<float>(), ~0u))},
				{"FRACT", 0x10, 1, kFloatIn | kFloatOut, F_OP(OnFloat(a, [](double x) { return std::isfinite(x) ? Rounded(x - std::floor(x), 1.0) : kUnknown; }))},
				{"TRUNC", 0x11, 1, kFloatIn | kFloatOut, F_OP(OnFloat(a, [](double x) { return Rounded(std::trunc(x), 0); }))},
				{"RNDNE", 0x13, 1, kFloatIn | kFloatOut, F_OP(OnFloat(a, [](double x) { return Rounded(std::nearbyint(x), 0); }))},
				{"FLOOR", 0x14, 1, kFloatIn | kFloatOut, F_OP(OnFloat(a, [](double x) { return Rounded(std::floor(x), 0); }))},
				{"AND_INT", 0x30, 2, kIntIn, F_OP(OnInts(a, b, std::bit_and<uint32>()))},
				{"OR_INT", 0x31, 2, kIntIn, F_OP(OnInts(a, b, std::bit_or<uint32>()))},
				{"XOR_INT", 0x32, 2, kIntIn, F_OP(OnInts(a, b, std::bit_xor<uint32>()))},
				{"NOT_INT", 0x33, 1, kIntIn, F_OP((a.IntKnown() ? Int(~a.bits) : kUnknown))},
				{"ADD_INT", 0x34, 2, kIntIn, F_OP(OnInts(a, b, std::plus<uint32>()))},
				{"SUB_INT", 0x35, 2, kIntIn, F_OP(OnInts(a, b, std::minus<uint32>()))},
				{"MAX_INT", 0x36, 2, kIntIn, F_OP(OnInts(a, b, [](sint32 x, sint32 y) { return std::max(x, y); }))},
				{"MIN_INT", 0x37, 2, kIntIn, F_OP(OnInts(a, b, [](sint32 x, sint32 y) { return std::min(x, y); }))},
				{"MAX_UINT", 0x38, 2, kIntIn | kUnsigned, F_OP(OnInts(a, b, [](uint32 x, uint32 y) { return std::max(x, y); }))},
				{"MIN_UINT", 0x39, 2, kIntIn | kUnsigned, F_OP(OnInts(a, b, [](uint32 x, uint32 y) { return std::min(x, y); }))},
				{"SETE_INT", 0x3A, 2, kIntIn, F_OP(OnInts(a, b, [](uint32 x, uint32 y) { return x == y ? ~0u : 0u; }))},
				{"SETGT_INT", 0x3B, 2, kIntIn, F_OP(OnInts(a, b, [](sint32 x, sint32 y) { return x > y ? ~0u : 0u; }))},
				{"SETGE_INT", 0x3C, 2, kIntIn, F_OP(OnInts(a, b, [](sint32 x, sint32 y) { return x >= y ? ~0u : 0u; }))},
				{"SETNE_INT", 0x3D, 2, kIntIn, F_OP(OnInts(a, b, [](uint32 x, uint32 y) { return x != y ? ~0u : 0u; }))},
				{"SETGT_UINT", 0x3E, 2, kIntIn | kUnsigned, F_OP(OnInts(a, b, [](uint32 x, uint32 y) { return x > y ? ~0u : 0u; }))},
				{"SETGE_UINT", 0x3F, 2, kIntIn | kUnsigned, F_OP(OnInts(a, b, [](uint32 x, uint32 y) { return x >= y ? ~0u : 0u; }))},
				{"ASHR_INT", 0x70, 2, kIntIn, F_OP(Shift(a, b, [](uint32 x, uint32 n) { return (uint32)((sint32)x >> n); }))},
				{"LSHR_INT", 0x71, 2, kIntIn | kUnsigned, F_OP(Shift(a, b, [](uint32 x, uint32 n) { return x >> n; }))},
				{"LSHL_INT", 0x72, 2, kIntIn, F_OP(Shift(a, b, [](uint32 x, uint32 n) { return x << n; }))},
				{"MULLO_INT", 0x73, 2, kIntIn | kTransOnly, F_OP(OnInts(a, b, std::multiplies<uint32>()))},
				{"MULLO_UINT", 0x75, 2, kIntIn | kUnsigned | kTransOnly, F_OP(OnInts(a, b, std::multiplies<uint32>()))},
				{"EXP_IEEE", 0x61, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(OnFloat(a, [](double x) { return std::fabs(x) < 30 ? Near(std::exp2(x), std::exp2(x) * 2e-5) : kUnknown; }))},
				{"LOG_CLAMPED", 0x62, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(OnFloat(a, [](double x) { return x == 0.0 ? Int(0xFF7FFFFF) : x > 0.0 && std::isfinite(x) ? Near(std::log2(x), 2e-5 + std::fabs(std::log2(x)) * 1e-5) : kUnknown; }))},
				{"LOG_IEEE", 0x63, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(OnFloat(a, [](double x) { return x >= 0.0 && std::isfinite(x) ? Near(std::log2(x), x == 0.0 ? 0.0 : 2e-5 + std::fabs(std::log2(x)) * 1e-5) : kUnknown; }))},
				{"RECIP_CLAMPED", 0x64, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(Reciprocal(a, false, 1))},
				{"RECIP_FF", 0x65, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(Reciprocal(a, false, 2))},
				{"RECIP_IEEE", 0x66, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(Reciprocal(a, false, 0))},
				{"RECIPSQRT_CLAMPED", 0x67, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(Reciprocal(a, true, 1))},
				{"RECIPSQRT_FF", 0x68, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(Reciprocal(a, true, 2))},
				{"RECIPSQRT_IEEE", 0x69, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(Reciprocal(a, true, 0))},
				{"SQRT_IEEE", 0x6A, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(OnFloat(a, [](double x) { return x >= 0.0 && std::isfinite(x) ? Near(std::sqrt(x), std::sqrt(x) * 1e-5) : kUnknown; }))},
				{"FLT_TO_INT", 0x6B, 1, kFloatIn | kTransOnly, F_OP(OnFloat(a, [](double x) {
					if (!(std::fabs(x) < 2147483648.0) && !s_edges) return kUnknown;
					return Int(std::isnan(x) ? 0u : x >= 2147483648.0 ? 0x7FFFFFFFu : x < -2147483648.0 ? 0x80000000u : (uint32)(sint32)x); }))},
				{"INT_TO_FLT", 0x6C, 1, kIntIn | kFloatOut | kTransOnly, F_OP((a.IntKnown() ? Rounded((double)(sint32)a.bits, 0) : kUnknown))},
				{"UINT_TO_FLT", 0x6D, 1, kIntIn | kUnsigned | kFloatOut | kTransOnly, F_OP((a.IntKnown() ? Rounded((double)a.bits, 0) : kUnknown))},
				{"SIN", 0x6E, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(OnFloat(a, [](double x) { return std::fabs(x) <= 0.5 ? Near(std::sin(x * 6.283185307), 2e-3) : kUnknown; }))},
				{"COS", 0x6F, 1, kFloatIn | kFloatOut | kTransOnly, F_OP(OnFloat(a, [](double x) { return std::fabs(x) <= 0.5 ? Near(std::cos(x * 6.283185307), 2e-3) : kUnknown; }))},
				{"FLT_TO_UINT", 0x79, 1, kFloatIn | kTransOnly, F_OP(OnFloat(a, [](double x) {
					if (!(x > -1.0 && x < 4294967296.0) && !s_edges) return kUnknown;
					return Int(!(x > 0.0) ? 0u : x >= 4294967296.0 ? ~0u : (uint32)x); }))},
				{"MULADD", 0x10, 3, kFloatIn | kFloatOut | kOp3, F_OP(MulAdd(a, b, c, 1.0, false))},
				{"MULADD_M2", 0x11, 3, kFloatIn | kFloatOut | kOp3, F_OP(MulAdd(a, b, c, 2.0, false))},
				{"MULADD_M4", 0x12, 3, kFloatIn | kFloatOut | kOp3, F_OP(MulAdd(a, b, c, 4.0, false))},
				{"MULADD_D2", 0x13, 3, kFloatIn | kFloatOut | kOp3, F_OP(MulAdd(a, b, c, 0.5, false))},
				{"MULADD_IEEE", 0x14, 3, kFloatIn | kFloatOut | kOp3, F_OP(MulAdd(a, b, c, 1.0, true))},
				{"CMOVE", 0x18, 3, kFloatIn | kOp3, F_OP((a.FloatKnown() ? (a.F() == 0.0f ? b : c) : kUnknown))},
				{"CMOVGT", 0x19, 3, kFloatIn | kOp3, F_OP((a.FloatKnown() ? (a.F() > 0.0f ? b : c) : kUnknown))},
				{"CMOVGE", 0x1A, 3, kFloatIn | kOp3, F_OP((a.FloatKnown() ? (a.F() >= 0.0f ? b : c) : kUnknown))},
				{"CNDE_INT", 0x1C, 3, kIntIn | kOp3, F_OP((a.IntKnown() ? (a.bits == 0 ? b : c) : kUnknown))},
				{"CNDGT_INT", 0x1D, 3, kIntIn | kOp3, F_OP((a.IntKnown() ? ((sint32)a.bits > 0 ? b : c) : kUnknown))},
				{"CNDGE_INT", 0x1E, 3, kIntIn | kOp3, F_OP((a.IntKnown() ? ((sint32)a.bits >= 0 ? b : c) : kUnknown))},
				{"DOT4", 0x50, 2, kFloatIn | kFloatOut | kReduction, nullptr},
				{"DOT4_IEEE", 0x51, 2, kFloatIn | kFloatOut | kReduction, nullptr},
				{"PRED_SETE", 0x20, 2, kFloatIn | kPredicate, F_OP(SetFloat(a, b, std::equal_to<float>(), 1))},
				{"PRED_SETGT", 0x21, 2, kFloatIn | kPredicate, F_OP(SetFloat(a, b, std::greater<float>(), 1))},
				{"PRED_SETGE", 0x22, 2, kFloatIn | kPredicate, F_OP(SetFloat(a, b, std::greater_equal<float>(), 1))},
				{"PRED_SETNE", 0x23, 2, kFloatIn | kPredicate, F_OP(SetFloat(a, b, std::not_equal_to<float>(), 1))},
				{"PRED_SETE_INT", 0x42, 2, kIntIn | kPredicate, F_OP(OnInts(a, b, std::equal_to<uint32>()))},
				{"PRED_SETGT_INT", 0x43, 2, kIntIn | kPredicate, F_OP(OnInts(a, b, std::greater<sint32>()))},
				{"PRED_SETGE_INT", 0x44, 2, kIntIn | kPredicate, F_OP(OnInts(a, b, std::greater_equal<sint32>()))},
				{"PRED_SETNE_INT", 0x45, 2, kIntIn | kPredicate, F_OP(OnInts(a, b, std::not_equal_to<uint32>()))},
				{"MOVA_INT", 0x18, 1, kIntIn, F_OP(a), true},
			};
			return ops;
		}
		const Op* Find(std::string_view name)
		{
			for (const Op& op : Ops())
				if (name == op.name)
					return &op;
			return nullptr;
		}

		// ---- programs ----

		constexpr uint32 kConstantSel = 256, kLiteral = 253, kPV = 254, kPS = 255;
		struct Operand
		{
			uint32 sel = 248;
			uint8 chan = 0;
			bool neg = false, abs = false, rel = false;
		};
		struct Instr
		{
			const Op* op;
			Operand src[3];
			uint8 gpr = 0, elem = 0, unit = 0, omod = 0;
			bool write = true, clamp = false, rel = false;
			uint8 limit = 0; // the translator keeps the result below 1e18 (1), above -1e18 (2): bridge/WildValues.h
		};
		struct Group
		{
			std::vector<Instr> code;
			std::array<uint32, 4> literals{};
		};
		enum class Flow : uint8 { Plain, Push, Else, Pop, LoopStart, LoopEnd, Break };
		struct Clause
		{
			Flow flow = Flow::Plain;
			std::vector<Group> groups;
		};
		using Program = std::vector<Clause>;
		using Inputs = std::array<std::array<uint32, kConstants * 4>, kLanes>;

		// what a generated or shortened program must keep to
		bool Valid(const Program& program)
		{
			std::vector<Flow> open;
			for (const Clause& clause : program)
			{
				if (clause.flow == Flow::Push || clause.flow == Flow::LoopStart)
					open.push_back(clause.flow);
				if ((clause.flow == Flow::Else || clause.flow == Flow::Pop) && (open.empty() || open.back() != Flow::Push))
					return false;
				if ((clause.flow == Flow::Break || clause.flow == Flow::LoopEnd) && (open.empty() || open.back() != Flow::LoopStart))
					return false;
				if (clause.flow == Flow::Pop || clause.flow == Flow::LoopEnd)
					open.pop_back();
				const bool needsPredicate = clause.flow == Flow::Push || clause.flow == Flow::Break;
				const bool needsCode = needsPredicate || clause.flow == Flow::Plain || clause.flow == Flow::Pop;
				if (needsCode == clause.groups.empty())
					return false;
				uint32 available = 0;
				for (size_t g = 0; g < clause.groups.size(); g++)
				{
					const Group& group = clause.groups[g];
					uint32 units = 0, reductions = 0;
					for (const Instr& instr : group.code)
					{
						if (((instr.op->flags & kPredicate) != 0) != (needsPredicate && g + 1 == clause.groups.size()))
							return false;
						for (uint32 i = 0; i < instr.op->sources; i++)
							if ((instr.src[i].sel == kPV && !(available >> instr.src[i].chan & 1)) || (instr.src[i].sel == kPS && !(available & 16)))
								return false;
						if (units >> instr.unit & 1)
							return false;
						if (instr.unit == 4 && !(instr.op->flags & kTransOnly) && !(units >> instr.elem & 1))
							return false; // the parser would take it for a vector instruction
						units |= 1u << instr.unit;
						reductions += (instr.op->flags & kReduction) != 0;
					}
					if (units == 0 || (reductions != 0 && reductions != 4))
						return false;
					available = 0;
					for (const Instr& instr : group.code)
						if (!instr.rel && !(instr.op->flags & kPredicate))
							available |= 1u << instr.unit;
				}
			}
			return open.empty();
		}

		std::vector<uint32> Encode(const Program& program)
		{
			std::vector<uint32> flow, code;
			const uint32 flowWords = (uint32)program.size() + 2; // the loads in front, the export behind
			Clause loads;
			for (uint32 reg = 0; reg < kRegs; reg++)
			{
				Group group;
				for (uint8 chan = 0; chan < 4; chan++)
				{
					Instr move{Find("MOV")};
					move.src[0] = {kConstantSel + reg, chan};
					move.gpr = (uint8)reg, move.elem = move.unit = chan;
					group.code.push_back(move);
				}
				loads.groups.push_back(group);
			}
			auto put = [&](const Clause& clause) {
				static constexpr uint32 aluKind[] = {8, 9, 0, 10, 0, 0, 14};
				if (clause.flow == Flow::Else || clause.flow == Flow::LoopStart || clause.flow == Flow::LoopEnd)
				{
					flow.push_back(0);
					flow.push_back((clause.flow == Flow::Else ? 0x0Du : clause.flow == Flow::LoopStart ? 0x06u : 0x05u) << 23 | 1u << 31);
					return;
				}
				const uint32 start = (uint32)code.size() / 2;
				for (const Group& group : clause.groups)
				{
					uint32 literals = 0;
					for (size_t i = 0; i < group.code.size(); i++)
					{
						const Instr& instr = group.code[i];
						for (uint32 s = 0; s < instr.op->sources; s++)
							if (instr.src[s].sel == kLiteral)
								literals = std::max(literals, instr.src[s].chan < 2 ? 1u : 2u);
						auto source = [](const Operand& o) { return o.sel | (uint32)o.rel << 9 | (uint32)o.chan << 10 | (uint32)o.neg << 12; };
						code.push_back(source(instr.src[0]) | source(instr.src[1]) << 13 | (i + 1 == group.code.size() ? 1u << 31 : 0u));
						const uint32 target = (uint32)instr.gpr << 21 | (uint32)instr.rel << 28 | (uint32)instr.elem << 29 | (uint32)instr.clamp << 31;
						if (instr.op->flags & kOp3)
							code.push_back(source(instr.src[2]) | (uint32)instr.op->code << 13 | target);
						else
							code.push_back((uint32)instr.src[0].abs | (uint32)instr.src[1].abs << 1 | (instr.op->flags & kPredicate ? 0xCu : 0u) |
								(uint32)instr.write << 4 | (uint32)instr.omod << 5 | (uint32)instr.op->code << 7 | target);
					}
					code.insert(code.end(), group.literals.begin(), group.literals.begin() + literals * 2);
				}
				flow.push_back(flowWords + start);
				flow.push_back(((uint32)code.size() / 2 - start - 1) << 18 | aluKind[(uint32)clause.flow] << 26 | 1u << 31);
			};
			put(loads);
			for (const Clause& clause : program)
				put(clause);
			flow.push_back(0);
			flow.push_back(0 | 1 << 3 | 2 << 6 | 3 << 9 | (kRegs - 1) << 17 | 1u << 21 | 0x28u << 23 | 1u << 31);
			flow.insert(flow.end(), code.begin(), code.end());
			return flow;
		}

		// ---- reference ----

		struct Lane
		{
			Val gpr[kRegs + 4][4]{};
			Val constants[kConstants][4];
			Val previous[5]{};
			sint32 address[4]{};
			bool predicate = true;
			bool lost = false; // took a decision on a value that is not known exactly

			Val Read(const Group& group, const Operand& o, bool asFloat) const
			{
				Val v;
				if (o.sel < 128)
				{
					const uint32 index = o.sel + (o.rel ? address[0] : 0);
					v = index < std::size(gpr) ? gpr[index][o.chan] : kUnknown;
				}
				else if (o.sel >= kConstantSel)
					v = constants[o.sel - kConstantSel][o.chan];
				else if (o.sel == kLiteral)
					v = Int(group.literals[o.chan]);
				else if (o.sel == kPV)
					v = previous[o.chan];
				else if (o.sel == kPS)
					v = previous[4];
				else
					v = Int(o.sel == 249 ? 0x3F800000 : o.sel == 250 ? 1 : o.sel == 251 ? ~0u : o.sel == 252 ? 0x3F000000 : 0);
				if ((o.abs || o.neg) && v.Denormal())
					return kUnknown;
				if (o.abs)
					v.bits &= 0x7FFFFFFF;
				if (o.neg)
					v.bits ^= 0x80000000;
				v.signChanged = o.abs || o.neg;
				return v;
			}

			static Val Finish(const Instr& instr, Val v)
			{
				if (instr.omod == 0 && !instr.clamp)
					return v;
				if (v.trust == Trust::Unknown || (v.trust == Trust::Exact && v.Denormal()))
					return kUnknown;
				if (v.trust == Trust::Exact && v.bits == 0x7FFFFFFF)
					return kUnknown; // a mask with its sign taken off: see clampFI32 of the translator
				static constexpr float scales[] = {1.0f, 2.0f, 4.0f, 0.5f};
				float f = v.F() * scales[instr.omod];
				v.tolerance *= scales[instr.omod];
				if (instr.clamp)
				{
					if (std::isnan(f) || f <= 0.0f)
						f = 0.0f;
					else if (f > 1.0f)
						f = 1.0f;
				}
				if (f != 0.0f && std::fabs(f) < 1e-36f)
					return kUnknown;
				v.bits = std::bit_cast<uint32>(f);
				if (f == 0.0f && v.trust == Trust::Exact)
					v.trust = Trust::Zero;
				if (v.trust == Trust::Near && instr.clamp && v.tolerance == 0.0f)
					v.trust = f == 0.0f ? Trust::Zero : Trust::Exact;
				return v;
			}

			static Val Limited(const Instr& instr, const Val& source, const Val& result)
			{
				const Val most = Int(std::bit_cast<uint32>(1e18f)), least = Int(std::bit_cast<uint32>(-1e18f));
				if (source.FloatKnown() && source.F() == 0.0f)
				{
					if (instr.op->code == 0x63)
						return least;
					return instr.limit == 1 ? most : kUnknown; // GPUs do not keep the sign of a zero
				}
				return result.trust == Trust::Unknown || std::fabs(result.F()) < 1e18f ? result : (result.bits >> 31) ? least : most;
			}

			void Run(const Group& group)
			{
				Val results[5];
				Val dot{};
				bool haveDot = false;
				for (const Instr& instr : group.code)
				{
					if (instr.op->flags & kReduction)
					{
						if (!haveDot)
						{
							double sum = 0, magnitude = 0;
							bool known = true;
							for (const Instr& part : group.code)
							{
								if (!(part.op->flags & kReduction))
									continue;
								const Val a = Read(group, part.src[0], true), b = Read(group, part.src[1], true);
								known &= a.FloatKnown() && b.FloatKnown();
								const double product = instr.op->code == 0x51 ? D(a) * D(b) : MulZero(D(a), D(b));
								sum += product;
								known &= !Overflows(product) && !Overflows(sum) && !(instr.op->code == 0x51 && ZeroMeetsNan(D(a), D(b)));
								if (std::isfinite(product))
									magnitude += std::fabs(product);
							}
							dot = !known ? kUnknown : magnitude < 16777216.0 && Rounded(sum, 0).trust <= Trust::Zero && std::fmod(magnitude, 0x1p-10) == 0.0 && magnitude < 8192.0
								? Rounded(sum, 0) : Near(sum, magnitude * 0x1p-20);
							haveDot = true;
						}
						results[instr.unit] = Finish(instr, dot);
						continue;
					}
					Val sources[3];
					for (uint32 i = 0; i < instr.op->sources; i++)
						sources[i] = Read(group, instr.src[i], instr.op->flags & kFloatIn);
					Val result = instr.op->run(sources[0], sources[1], sources[2]);
					if (instr.limit)
						result = Limited(instr, sources[0], result);
					if (result.signChanged && result.trust == Trust::Exact && std::isnan(result.F()))
						result = Near(NAN, 0.0);
					result.signChanged = false;
					if (instr.op->flags & kPredicate)
					{
						lost |= result.trust != Trust::Exact;
						predicate = result.bits != 0;
						continue;
					}
					results[instr.unit] = Finish(instr, result);
				}
				sint32 nextAddress = address[0];
				for (const Instr& instr : group.code)
				{
					if (instr.op->flags & kPredicate)
						continue;
					const Val& result = results[instr.unit];
					if (instr.op->hidden) // MOVA
					{
						lost |= result.trust != Trust::Exact || result.bits > 3;
						nextAddress = (sint32)(result.bits & 3);
					}
					else if (instr.write)
					{
						const uint32 index = instr.gpr + (instr.rel ? address[0] : 0);
						if (index < std::size(gpr))
							gpr[index][instr.elem] = result;
					}
					previous[instr.unit] = result;
				}
				address[0] = nextAddress;
			}
		};

		void Reference(const Program& program, Lane& lane)
		{
			struct Level { bool outer; size_t start; uint32 trips; };
			std::vector<Level> levels;
			bool active = true;
			for (size_t i = 0; i < program.size() && !lane.lost; i++)
			{
				const Clause& clause = program[i];
				if (clause.flow == Flow::Else)
				{
					active = levels.back().outer && !active;
					continue;
				}
				if (clause.flow == Flow::LoopStart)
				{
					levels.push_back({active, i, 1});
					continue;
				}
				if (clause.flow == Flow::LoopEnd)
				{
					if (active && levels.back().trips < kLoopTrips)
						levels.back().trips++, i = levels.back().start;
					else
						active = levels.back().outer, levels.pop_back();
					continue;
				}
				const bool outer = active;
				if (active)
					for (const Group& group : clause.groups)
						lane.Run(group);
				if (clause.flow == Flow::Push)
				{
					levels.push_back({outer, i, 0});
					active = outer && lane.predicate;
				}
				else if (clause.flow == Flow::Pop)
					active = levels.back().outer, levels.pop_back();
				else if (clause.flow == Flow::Break && active)
					active = lane.predicate; // off until the end of the loop
			}
		}

		// ---- generator ----

		struct Kind
		{
			const char* name;
			bool integers, flow, indexed;
		};

		struct Generator
		{
			const Kind& kind;
			uint32 available = 0; // PV and PS the group before left

			Operand Source(Group& group, uint32& literals, const Op& op, bool condition)
			{
				Operand o;
				const bool ints = (op.flags & kIntIn) && (condition || !(op.flags & kOp3));
				const uint32 pick = rng.Below(100);
				if (pick < 30 && available)
				{
					uint32 unit;
					do unit = rng.Below(5); while (!(available >> unit & 1));
					o.sel = unit == 4 ? kPS : kPV, o.chan = unit == 4 ? (rng.Chance(80) ? 0 : (uint8)rng.Below(4)) : (uint8)unit;
				}
				else if (pick < 40)
					o.sel = kConstantSel + rng.Below(kConstants), o.chan = (uint8)rng.Below(4);
				else if (pick < 50 && literals < 4)
				{
					group.literals[literals] = ints ? rng.Below(40) - 4 : std::bit_cast<uint32>((float)((sint32)rng.Below(33) - 16) * 0.5f);
					o.sel = kLiteral, o.chan = (uint8)literals++;
				}
				else if (pick < 58)
					o.sel = ints ? 250 + rng.Below(2) : (rng.Below(3) == 0 ? 252 : 248 + rng.Below(2));
				else
				{
					o.sel = rng.Below(kRegs), o.chan = (uint8)rng.Below(4);
					if (kind.indexed && rng.Chance(25))
						o.sel = rng.Below(kRegs - 3), o.rel = true;
				}
				if ((op.flags & kFloatIn) || (op.code == 0x19 && !(op.flags & kOp3) && !kind.integers))
				{
					o.neg = rng.Chance(18);
					o.abs = !(op.flags & kOp3) && rng.Chance(12);
				}
				return o;
			}

			void Modifiers(Instr& instr)
			{
				if (!(instr.op->flags & kFloatOut) && (instr.op->code != 0x19 || (instr.op->flags & kOp3) || kind.integers))
					return;
				if (!(instr.op->flags & kOp3) && rng.Chance(15))
					instr.omod = (uint8)(1 + rng.Below(3));
				instr.clamp = rng.Chance(15);
			}

			const Op& Pick(bool trans)
			{
				while (true)
				{
					const Op& op = Ops()[rng.Below((uint32)Ops().size())];
					if (op.hidden || (op.flags & (kPredicate | kReduction)) || (!trans && (op.flags & kTransOnly)))
						continue;
					if (!kind.integers && ((op.flags & kIntIn) || (op.flags & kFloatOut) == 0) && op.code != 0x19 && !(op.flags & kOp3 && op.flags & kFloatIn))
						continue;
					return op;
				}
			}

			Group Vector()
			{
				Group group;
				uint32 literals = 0, written = 0;
				std::map<uint32, bool> targets;
				auto target = [&](Instr& instr) {
					instr.write = (instr.op->flags & kOp3) || rng.Chance(80);
					for (int attempt = 0; attempt < 20; attempt++)
					{
						instr.gpr = (uint8)rng.Below(kRegs);
						instr.rel = kind.indexed && instr.write && !(instr.op->flags & (kOp3 | kReduction)) && rng.Chance(12);
						if (instr.rel)
							instr.gpr = (uint8)rng.Below(kRegs - 3);
						bool taken = false;
						for (uint32 i = 0; i < (instr.rel ? 4u : 1u); i++)
							taken |= targets.contains((instr.gpr + i) * 4 + instr.elem);
						if (!instr.write || !taken)
						{
							for (uint32 i = 0; instr.write && i < (instr.rel ? 4u : 1u); i++)
								targets[(instr.gpr + i) * 4 + instr.elem] = true;
							return true;
						}
					}
					return false;
				};
				if (rng.Chance(12))
				{
					const Op* op = Find(rng.Chance(80) ? "DOT4" : "DOT4_IEEE");
					Instr first{op};
					Modifiers(first);
					for (uint8 i = 0; i < 4; i++)
					{
						Instr instr{op};
						instr.src[0] = Source(group, literals, *op, true), instr.src[1] = Source(group, literals, *op, true);
						instr.elem = instr.unit = i, instr.omod = first.omod, instr.clamp = first.clamp;
						if (!target(instr))
							instr.write = false;
						group.code.push_back(instr);
					}
					written = 15;
				}
				else
				{
					const uint32 slots = 1 + rng.Below(15);
					for (uint8 i = 0; i < 4; i++)
					{
						if (!(slots >> i & 1))
							continue;
						Instr instr{&Pick(false)};
						for (uint32 s = 0; s < instr.op->sources; s++)
							instr.src[s] = Source(group, literals, *instr.op, s == 0);
						instr.elem = instr.unit = i;
						Modifiers(instr);
						if (!target(instr))
							continue;
						group.code.push_back(instr);
						written |= 1u << i;
					}
				}
				if (rng.Chance(50) || group.code.empty())
				{
					Instr instr{&Pick(true)};
					instr.elem = (uint8)rng.Below(4);
					if ((instr.op->flags & kTransOnly) || (written >> instr.elem & 1))
					{
						for (uint32 s = 0; s < instr.op->sources; s++)
							instr.src[s] = Source(group, literals, *instr.op, s == 0);
						instr.unit = 4;
						Modifiers(instr);
						if (target(instr))
							group.code.push_back(instr);
					}
				}
				available = 0;
				for (const Instr& instr : group.code)
					if (!instr.rel)
						available |= 1u << instr.unit;
				return group;
			}

			Clause Code(Flow flow, uint32 length)
			{
				Clause clause{flow};
				available = 0;
				while (clause.groups.size() < length)
				{
					Group group = Vector();
					if (group.code.empty())
						continue;
					clause.groups.push_back(std::move(group));
					if (kind.indexed && rng.Chance(30))
					{
						Group mask, move;
						Instr low{Find("AND_INT")};
						low.src[0] = {rng.Below(kRegs), (uint8)rng.Below(4)}, low.src[1] = {kLiteral, 0};
						low.write = false, low.elem = low.unit = 0;
						mask.literals[0] = 3, mask.code.push_back(low);
						Instr address{Find("MOVA_INT")};
						address.src[0] = {kPV, 0};
						address.write = false;
						move.code.push_back(address);
						clause.groups.push_back(mask), clause.groups.push_back(move);
						available = 1;
					}
				}
				if (flow == Flow::Push || flow == Flow::Break)
				{
					const Op* op;
					do op = &Ops()[rng.Below((uint32)Ops().size())]; while (!(op->flags & kPredicate) || (!kind.integers && (op->flags & kIntIn)));
					Group group;
					uint32 literals = 0;
					Instr instr{op};
					instr.src[0] = Source(group, literals, *op, true), instr.src[1] = Source(group, literals, *op, true);
					instr.write = false;
					group.code.push_back(instr);
					clause.groups.push_back(group);
				}
				return clause;
			}

			void Block(Program& program, uint32 depth)
			{
				const uint32 pick = kind.flow && depth < 3 ? rng.Below(4) : 0;
				if (pick <= 1)
					program.push_back(Code(Flow::Plain, 1 + rng.Below(5)));
				else if (pick == 2)
				{
					program.push_back(Code(Flow::Push, rng.Below(3)));
					Block(program, depth + 1);
					if (rng.Chance(60))
					{
						program.push_back({Flow::Else});
						if (rng.Chance(50))
							Block(program, depth + 1);
					}
					program.push_back(Code(Flow::Pop, 1 + rng.Below(3)));
				}
				else
				{
					program.push_back({Flow::LoopStart});
					Block(program, depth + 1);
					if (rng.Chance(70))
						program.push_back(Code(Flow::Break, rng.Below(2)));
					Block(program, depth + 1);
					program.push_back({Flow::LoopEnd});
				}
			}
		};

		uint32 InputValue(bool integers)
		{
			static constexpr float special[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 65536.0f, 1e10f, -1e10f, 3e-3f, INFINITY, -INFINITY, NAN, 4e9f, 3.4e38f};
			if (s_edges && rng.Chance(50))
				return std::bit_cast<uint32>(special[rng.Below((uint32)std::size(special))]);
			if (integers && rng.Chance(40))
			{
				const uint32 value = rng.Chance(75) ? rng.Below(48) - 8 : rng.Next();
				// bits that are NaN as a float: bridge/WildValues.h takes for granted that a game passes none
				return s_everywhere || (value & 0x7F800000) != 0x7F800000 ? value : (0u - value) & 0x3FFFFFFF;
			}
			if (rng.Chance(80))
				return std::bit_cast<uint32>((float)((sint32)rng.Below(33) - 16) * 0.5f);
			return std::bit_cast<uint32>(std::ldexp((float)(sint32)rng.Next() / 2147483648.0f, (int)rng.Below(16) - 6));
		}

		// ---- comparing ----

		struct Difference
		{
			uint32 lane, reg, chan;
			Val expected;
			uint32 actual;
		};
		struct Result
		{
			std::string failure; // the shader did not compile
			std::string source;
			std::vector<Difference> differences;
			uint32 compared = 0;
		};

		std::unique_ptr<GpuDevice> s_gpu;
		bool s_strictMul = true, s_keepNaN = false;
		uint64 s_strictProducts = 0, s_limited = 0;

		void ReplaceAll(std::string& text, std::string_view from, std::string_view to)
		{
			for (size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size())
				text.replace(at, from.size(), to);
		}

		// which results the translator limited; the code has them in the order of the program
		bool MarkLimits(Program& program, const std::string& glsl)
		{
			size_t at = glsl.find("void main()");
			for (Clause& clause : program)
				for (Group& group : clause.groups)
					for (Instr& instr : group.code)
					{
						if (instr.op->code < 0x62 || instr.op->code > 0x69 || (instr.op->flags & kOp3))
							continue;
						const char* text = instr.op->code <= 0x63 ? "log2(" : "1.0 / ";
						at = glsl.find(text, at);
						if (at == std::string::npos)
							return false;
						const std::string before = glsl.substr(at - 6, 6);
						instr.limit = before.ends_with("min(") ? 1 : before.ends_with("max(") ? 2 : before.ends_with("clamp(") ? 3 : 0;
						s_limited += instr.limit != 0;
						at++;
					}
			return true;
		}

		Result Check(const Program& program, const Inputs& inputs)
		{
			Result result;
			std::vector<uint32> code = Encode(program);
			LatteDecompilerOptions options;
			options.strictMul = s_strictMul;
			options.strictMulEverywhere = s_everywhere;
			options.spirvInstrinsics.keepNaN = s_keepNaN;
			LatteDecompilerOutput_t output{};
			LatteDecompiler_DecompilePixelShader(0x0ACE, LatteGPUState.contextRegister, (uint8*)code.data(), (uint32)code.size() * 4, options, &output);
			std::unique_ptr<LatteDecompilerShader> shader(output.shader);
			if (shader->hasError || !shader->strBuf_shaderSource)
			{
				result.failure = "the translator refused it";
				return result;
			}
			std::string glsl = shader->strBuf_shaderSource->c_str();
			delete shader->strBuf_shaderSource;
			result.source = glsl;
			for (size_t at = glsl.find("void main()"); (at = glsl.find("_nonIEEE(", at)) != std::string::npos; at++)
				s_strictProducts++;

			Program limited = program;
			if (!MarkLimits(limited, glsl))
			{
				result.failure = "a reciprocal or logarithm is missing";
				return result;
			}

			// ORACLE_EDIT="from|to;from|to" tries out other code for something a driver gets wrong
			if (const char* edits = getenv("ORACLE_EDIT"))
			{
				std::stringstream list(edits);
				for (std::string edit; std::getline(list, edit, ';');)
					if (const size_t bar = edit.find('|'); bar != std::string::npos)
						ReplaceAll(glsl, edit.substr(0, bar), edit.substr(bar + 1));
				result.source = glsl;
			}

			// every pixel gets constants of its own, and what the shader exports arrives as the bits it had
			const auto& remapped = shader->list_remappedUniformEntries;
			const uint32 stride = (uint32)remapped.size();
			ReplaceAll(glsl, fmt::format("uf_remappedPS[{}];", stride), fmt::format("uf_lanes[{}];", stride * kLanes));
			ReplaceAll(glsl, "uf_remappedPS[", fmt::format("uf_lanes[int(gl_FragCoord.x) * {} + ", stride));
			ReplaceAll(glsl, "#version 430", "#version 450\n#define VULKAN 100");
			ReplaceAll(glsl, "out vec4 passPixelColor", "out ivec4 passPixelColor");
			for (size_t at = 0; (at = glsl.find("\npassPixelColor", at)) != std::string::npos; at++)
			{
				const size_t end = glsl.find(';', at), equals = glsl.find("= ", at) + 2;
				glsl.replace(equals, end - equals, "floatBitsToInt(" + glsl.substr(equals, end - equals) + ")");
				if (glsl.find("intBitsToFloat(", equals) < glsl.find(';', equals)) // integers as they are
				{
					std::string line = glsl.substr(equals, glsl.find(';', equals) - equals);
					const size_t length = line.size();
					ReplaceAll(line, "floatBitsToInt(vec4(", "(ivec4("), ReplaceAll(line, "intBitsToFloat(", "(");
					glsl.replace(equals, length, line);
				}
			}

			std::vector<uint32> uniforms;
			for (uint32 lane = 0; lane < kLanes; lane++)
				for (const auto& entry : remapped)
					uniforms.insert(uniforms.end(), &inputs[lane][entry.index * 4], &inputs[lane][entry.index * 4] + 4);
			uniforms.insert(uniforms.end(), 32, kLoopTrips);

			std::array<LaneOutput, kLanes> actual;
			std::string error;
			if (!s_gpu->Run(glsl, std::max<sint32>(output.resourceMappingVK.uniformVarsBufferBindingPoint, 0), uniforms, actual, error))
			{
				result.failure = error;
				result.source = glsl;
				return result;
			}
			for (uint32 i = 0; i < kLanes; i++)
			{
				Lane lane;
				for (uint32 c = 0; c < kConstants * 4; c++)
				{
					lane.constants[c / 4][c % 4] = Int(inputs[i][c]);
					if (c < kRegs * 4)
						lane.gpr[c / 4][c % 4] = Int(inputs[i][c]);
				}
				Reference(limited, lane);
				if (lane.lost)
					continue;
				for (uint32 c = 0; c < kRegs * 4; c++)
				{
					const Val& expected = lane.gpr[c / 4][c % 4];
					result.compared += expected.trust != Trust::Unknown;
					if (!Matches(expected, actual[i][c]))
						result.differences.push_back({i, c / 4, c % 4, expected, actual[i][c]});
				}
			}
			return result;
		}

		bool Bad(const Result& result) { return !result.failure.empty() || !result.differences.empty(); }

		Program Shorten(Program program, const Inputs& inputs)
		{
			uint32 budget = 400;
			const bool compiles = Check(program, inputs).failure.empty();
			auto keeps = [&](const Program& candidate) {
				if (budget == 0 || !Valid(candidate))
					return false;
				budget--;
				const Result result = Check(candidate, inputs);
				return Bad(result) && result.failure.empty() == compiles;
			};
			for (bool changed = true; changed && budget;)
			{
				changed = false;
				for (size_t length = program.size(); length > 0; length--)
					for (size_t i = 0; i + length <= program.size();)
					{
						Program candidate = program;
						candidate.erase(candidate.begin() + i, candidate.begin() + i + length);
						if (keeps(candidate))
							program = candidate, changed = true;
						else
							i++;
					}
				for (size_t c = 0; c < program.size(); c++)
					for (size_t g = program[c].groups.size(); g-- > 0;)
					{
						Program candidate = program;
						candidate[c].groups.erase(candidate[c].groups.begin() + g);
						if (keeps(candidate))
						{
							program = candidate, changed = true;
							continue;
						}
						for (size_t i = program[c].groups[g].code.size(); i-- > 0;)
						{
							candidate = program;
							auto& code = candidate[c].groups[g].code;
							code.erase(code.begin() + i);
							if (keeps(candidate))
								program = candidate, changed = true;
						}
						for (Instr& instr : program[c].groups[g].code)
						{
							const Instr before = instr;
							auto attempt = [&](auto change) {
								const Instr old = instr;
								change(instr);
								if (memcmp(&old, &instr, sizeof(Instr)) != 0 && keeps(program))
									changed = true;
								else
									instr = old;
							};
							attempt([](Instr& x) { x.omod = 0; });
							attempt([](Instr& x) { x.clamp = false; });
							for (uint32 s = 0; s < before.op->sources; s++)
							{
								attempt([s](Instr& x) { x.src[s].neg = false; });
								attempt([s](Instr& x) { x.src[s].abs = false; });
							}
						}
					}
			}
			return program;
		}

		void Print(const Program& program)
		{
			static constexpr const char* flows[] = {"ALU", "ALU_PUSH_BEFORE", "ELSE", "ALU_POP_AFTER", "LOOP_START", "LOOP_END", "ALU_BREAK"};
			for (const Clause& clause : program)
			{
				printf("  %s\n", flows[(uint32)clause.flow]);
				for (size_t g = 0; g < clause.groups.size(); g++)
					for (const Instr& instr : clause.groups[g].code)
					{
						printf("    %2zu %c %-14s ", g, "xyzwt"[instr.unit], instr.op->name);
						printf(instr.write ? (instr.rel ? "R[%u+AR].%c" : "R%u.%c") : "____", instr.gpr, "xyzw"[instr.elem]);
						for (uint32 s = 0; s < instr.op->sources; s++)
						{
							const Operand& o = instr.src[s];
							std::string name = o.sel < 128 ? fmt::format(fmt::runtime(o.rel ? "R[{}+AR].{}" : "R{}.{}"), o.sel, "xyzw"[o.chan]) :
								o.sel >= kConstantSel ? fmt::format("C{}.{}", o.sel - kConstantSel, "xyzw"[o.chan]) :
								o.sel == kLiteral ? fmt::format("0x{:08x}({})", clause.groups[g].literals[o.chan], std::bit_cast<float>(clause.groups[g].literals[o.chan])) :
								o.sel == kPV ? fmt::format("PV.{}", "xyzw"[o.chan]) : o.sel == kPS ? "PS" :
								o.sel == 249 ? "1.0" : o.sel == 250 ? "1" : o.sel == 251 ? "-1" : o.sel == 252 ? "0.5" : "0.0";
							printf(", %s%s%s%s", o.neg ? "-" : "", o.abs ? "|" : "", name.c_str(), o.abs ? "|" : "");
						}
						static constexpr const char* scales[] = {"", " *2", " *4", " /2"};
						printf("%s%s\n", scales[instr.omod], instr.clamp ? " CLAMP" : "");
					}
			}
		}

		void Explain(const Program& program, const Inputs& inputs, const Result& result)
		{
			Print(program);
			if (!result.failure.empty())
				printf("  does not run: %s\n", result.failure.c_str());
			for (size_t i = 0; i < std::min<size_t>(result.differences.size(), 4); i++)
			{
				const Difference& d = result.differences[i];
				printf("  R%u.%c of pixel %u: console %08x (%g)%s, core %08x (%g)\n", d.reg, "xyzw"[d.chan], d.lane, d.expected.bits, d.expected.F(),
					d.expected.trust == Trust::Near ? " about" : "", d.actual, std::bit_cast<float>(d.actual));
			}
			if (!result.differences.empty())
			{
				printf("  inputs of pixel %u:", result.differences[0].lane);
				for (uint32 c = 0; c < kConstants * 4; c++)
					printf("%s %08x", c % 4 == 0 ? fmt::format("\n   C{}", c / 4).c_str() : "", inputs[result.differences[0].lane][c]);
				printf("\n");
			}
			const size_t main = result.source.find("void main()");
			std::string body = main == std::string::npos ? result.source : result.source.substr(main);
			if (const size_t loaded = body.rfind("// 7\r\n", body.find("// 0\r\n", body.find("// 7\r\n") + 1)); loaded != std::string::npos)
				body = body.substr(loaded);
			printf("%s\n", body.substr(0, 3000).c_str());
			fflush(stdout);
		}

		Inputs RandomInputs(bool integers)
		{
			Inputs inputs;
			for (auto& lane : inputs)
				for (uint32& value : lane)
					value = InputValue(integers);
			return inputs;
		}

		int SuiteRandom(const Kind& kind, const Settings& settings)
		{
			const uint32 count = settings.count ? settings.count : 400;
			uint32 bad = 0, shown = 0;
			uint64 compared = 0;
			s_edges = false;
			s_everywhere = getenv("ORACLE_EVERYWHERE") != nullptr;
			s_strictProducts = s_limited = 0;
			for (uint32 i = 0; i < count; i++)
			{
				rng.state = settings.seed * 1000003 + i * 7919 + (uint64)(uint8)kind.name[0] << 32;
				Program program;
				Generator generator{kind};
				do
				{
					program.clear();
					for (uint32 blocks = 1 + rng.Below(4); blocks > 0; blocks--)
						generator.Block(program, 0);
				} while (!Valid(program));
				const Inputs inputs = RandomInputs(kind.integers);
				Result result = Check(program, inputs);
				compared += result.compared;
				if (!Bad(result))
					continue;
				bad++;
				if (shown < settings.examples)
				{
					shown++;
					program = Shorten(program, inputs);
					printf("%s program %u differs:\n", kind.name, i);
					Explain(program, inputs, Check(program, inputs));
				}
			}
			printf("%-8s %u of %u programs differ, %llu values compared, %llu products by the console's rule, %llu results limited\n", kind.name, bad, count, (unsigned long long)compared, (unsigned long long)s_strictProducts, (unsigned long long)s_limited);
			fflush(stdout);
			return bad != 0;
		}

		int SuiteOps(const Settings& settings)
		{
			uint32 badOps = 0;
			s_edges = s_everywhere = true; // constants that are infinite
			for (const Op& op : Ops())
			{
				if (op.hidden || (op.flags & kPredicate) || (!settings.filter.empty() && settings.filter != op.name))
					continue;
				uint32 bad = 0, compared = 0, shown = 0;
				const uint32 count = settings.count ? settings.count : 6;
				for (uint32 i = 0; i < count; i++)
				{
					rng.state = settings.seed * 1000003 + op.code * 7919 + op.flags * 104729 + i;
					const bool integers = !(op.flags & kFloatIn) || !(op.flags & kFloatOut);
					Group group;
					for (uint8 lane = 0; lane < ((op.flags & kReduction) ? 4 : 1); lane++)
					{
						Instr instr{&op};
						for (uint32 s = 0; s < op.sources; s++)
							instr.src[s] = {rng.Below(kRegs), (uint8)rng.Below(4)};
						instr.elem = lane, instr.unit = op.flags & kTransOnly ? 4 : lane;
						if (op.flags & kFloatOut)
							instr.clamp = i % 3 == 2;
						group.code.push_back(instr);
					}
					const Program program{{Flow::Plain, {group}}};
					const Inputs inputs = RandomInputs(op.flags & kIntIn);
					const Result result = Check(program, inputs);
					compared += result.compared;
					bad += (uint32)result.differences.size() + !result.failure.empty();
					if (Bad(result) && shown++ < (settings.filter.empty() ? 0 : settings.examples))
						Explain(program, inputs, result);
					else if (Bad(result) && shown == 1)
					{
						const Difference& d = result.differences.empty() ? Difference{} : result.differences[0];
						printf("%-18s", op.name);
						for (uint32 s = 0; s < op.sources && !result.differences.empty(); s++)
							printf(" %g", std::bit_cast<float>(inputs[d.lane][group.code[0].src[s].sel * 4 + group.code[0].src[s].chan]));
						printf("%s -> console %08x (%g), core %08x (%g) %s\n", group.code[0].clamp ? " CLAMP" : "", d.expected.bits, d.expected.F(), d.actual,
							std::bit_cast<float>(d.actual), result.failure.substr(0, 200).c_str());
					}
				}
				if (bad)
					printf("%-18s %u differences\n", op.name, bad), badOps++;
				fflush(stdout);
			}
			printf("single instructions: %u of %zu differ\n", badOps, Ops().size());
			return badOps != 0;
		}
	} // namespace

	namespace
	{
		// "precise" of the position does not reach into dot(), and then two shaders of one mesh can disagree in the last bit
		bool CheckPositions()
		{
			Group group;
			for (uint8 unit = 0; unit < 4; unit++)
			{
				Instr dot{Find("DOT4_IEEE")};
				dot.src[0] = {0, unit};
				dot.src[1] = {kConstantSel, unit};
				dot.elem = dot.unit = unit;
				dot.write = unit == 0;
				group.code.push_back(dot);
			}
			Clause clause;
			clause.groups.push_back(group);
			std::vector<uint32> code = Encode({clause});
			code[4] = 60 | 1 << 13; // the export goes to the position
			LatteFetchShader fetchShader;
			LatteDecompilerOptions options;
			LatteDecompilerOutput_t output{};
			LatteDecompiler_DecompileVertexShader(0x0ACE, LatteGPUState.contextRegister, (uint8*)code.data(), (uint32)code.size() * 4, &fetchShader, options, &output);
			std::unique_ptr<LatteDecompilerShader> shader(output.shader);
			if (shader->hasError || !shader->strBuf_shaderSource)
			{
				printf("positions: the translator refused the shader\n");
				return false;
			}
			const std::string glsl = shader->strBuf_shaderSource->c_str();
			delete shader->strBuf_shaderSource;
			const bool exact = glsl.find("precise vec4 gl_Position") != std::string::npos && glsl.find("dot(") == std::string::npos && glsl.find("gl_Position =") != std::string::npos;
			printf("positions: %s\n", exact ? "ok" : "not exact");
			if (!exact)
				printf("%s\n", glsl.c_str());
			return exact;
		}
	} // namespace

	int RunGpu(const Settings& settings)
	{
		std::string error;
		s_gpu = GpuDevice::Open(error);
		if (!s_gpu)
		{
			printf("%s\n", error.c_str());
			return 2;
		}
		// as VulkanRenderer decides
		const bool adreno = s_gpu->Name().find("Adreno") != std::string::npos;
		s_keepNaN = s_gpu->Name().find("Mali") != std::string::npos;
		printf("%s\n", s_gpu->Name().c_str());
		g_renderer = std::make_unique<RulesOnlyRenderer>(adreno || s_keepNaN, adreno);
		LatteGPUState.contextRegister[mmCB_SHADER_MASK] = ~0u;
		LatteGPUState.contextRegister[Latte::REGADDR::PA_CL_VTE_CNTL] = 0x43F;
		s_strictMul = true;

		static constexpr Kind kinds[] = {
			{"float", false, false, false},
			{"mixed", true, false, false},
			{"branches", true, true, false},
			{"indexed", true, false, true},
		};
		int bad = 0;
		if (settings.suite != "shaders")
			bad |= SuiteOps(settings) | !CheckPositions();
		if (settings.suite != "shaderops")
			for (const Kind& kind : kinds)
				if (settings.filter.empty() || settings.filter == kind.name)
					bad |= SuiteRandom(kind, settings);
		printf("%s\n", bad ? "DIFFERENCES FOUND" : "NO DIFFERENCES");
		return bad;
	}
} // namespace oracle
