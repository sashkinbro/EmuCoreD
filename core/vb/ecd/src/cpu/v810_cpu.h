/*
 * Defines for the V810 CPU
 */

#ifndef V810_CPU_H_
#define V810_CPU_H_

#include "cpu.h"
#include "fpu.h"

/* A plain region has to have room for the trampoline behind its last byte. */
#define V810_FAST_MAP_SHIFT	16
#define V810_FAST_MAP_PSIZE     (1 << V810_FAST_MAP_SHIFT)
#define V810_FAST_MAP_TRAMPOLINE_SIZE	1024

/* Exception codes */
enum
{
 ECODE_TRAP_BASE =	0xFFA0,
 ECODE_INVALID_OP = 	0xFF90,
 ECODE_ZERO_DIV =	0xFF80, // Integer divide by 0
 ECODE_FIV =		0xFF70, // Floating point invalid operation
 ECODE_FZD =		0xFF68, // Floating point zero division
 ECODE_FOV = 		0xFF64, // Floating point overflow
 ECODE_FRO = 		0xFF60 // Floating point reserved operand
};

enum
{
   INVALID_OP_HANDLER_ADDR = 0xFFFFFF90, /* Invalid opcode/instruction code! */
   ZERO_DIV_HANDLER_ADDR   = 0xFFFFFF80, /* Integer divide by 0 exception */
   FPU_HANDLER_ADDR        = 0xFFFFFF60, /* FPU exception    */
   TRAP_HANDLER_BASE       = 0xFFFFFFA0  /* TRAP instruction */
};

/* System Register Defines (these are the only valid system registers!) */
#define EIPC     0       /* Exception/Interupt PC */
#define EIPSW    1       /* Exception/Interupt PSW */

#define FEPC     2       /* Fatal Error PC */
#define FEPSW    3       /* Fatal Error PSW */

#define ECR      4       /* Exception Cause Register */
#define PSW      5       /* Program Status Word */
#define PIR      6       /* Processor ID Register */
#define TKCW     7       /* Task Control Word */
#define CHCW     24      /* Cache Control Word */
#define ADDTRE   25      /* ADDTRE */

/* PSW Specifics */
#define PSW_IA  0xF0000  /* All Interupt bits... */
#define PSW_I3  0x80000
#define PSW_I2  0x40000
#define PSW_I1  0x20000
#define PSW_I0  0x10000

#define PSW_NP  0x08000
#define PSW_EP  0x04000

#define PSW_AE	0x02000

#define PSW_ID  0x01000

#define PSW_FRO 0x00200 /* Floating point reserved operand
                           (set on denormal, NaN,
                           or indefinite) */
#define PSW_FIV 0x00100 /* Floating point invalid operation
                           (set when trying to convert a number
                           too large to an (un)signed integer) */

#define PSW_FZD 0x00080   /* Floating point divide by zero */
#define PSW_FOV 0x00040   /* Floating point overflow */
#define PSW_FUD 0x00020   /* Floating point underflow */
#define PSW_FPR	0x00010 /* Floating point precision degradation */

#define PSW_CY  0x00008
#define PSW_OV  0x00004
#define PSW_S   0x00002
#define PSW_Z   0x00001

/* condition codes */
#define COND_V  0
#define COND_C  1
#define COND_Z  2
#define COND_NH 3
#define COND_S  4
#define COND_T  5
#define COND_LT 6
#define COND_LE 7
#define COND_NV 8
#define COND_NC 9
#define COND_NZ 10
#define COND_H  11
#define COND_NS 12
#define COND_F  13
#define COND_GE 14
#define COND_GT 15

#define TESTCOND_V                      (S_REG[PSW]&PSW_OV)

#define TESTCOND_L                      (S_REG[PSW]&PSW_CY)
#define TESTCOND_C	TESTCOND_L

#define TESTCOND_E                      (S_REG[PSW]&PSW_Z)
#define TESTCOND_Z	TESTCOND_E

#define TESTCOND_NH             ( (S_REG[PSW]&PSW_Z) || (S_REG[PSW]&PSW_CY) )
#define TESTCOND_N                      (S_REG[PSW]&PSW_S)
#define TESTCOND_S	TESTCOND_N

#define TESTCOND_LT             ( (!!(S_REG[PSW]&PSW_S)) ^ (!!(S_REG[PSW]&PSW_OV)) )
#define TESTCOND_LE             ( ((!!(S_REG[PSW]&PSW_S)) ^ (!!(S_REG[PSW]&PSW_OV))) || (S_REG[PSW]&PSW_Z) )
#define TESTCOND_NV             (!(S_REG[PSW]&PSW_OV))

#define TESTCOND_NL             (!(S_REG[PSW]&PSW_CY))
#define TESTCOND_NC	TESTCOND_NL

#define TESTCOND_NE             (!(S_REG[PSW]&PSW_Z))
#define TESTCOND_NZ	TESTCOND_NE

#define TESTCOND_H                      ( !((S_REG[PSW]&PSW_Z) || (S_REG[PSW]&PSW_CY)) )
#define TESTCOND_P                      (!(S_REG[PSW] & PSW_S))
#define TESTCOND_NS	TESTCOND_P

#define TESTCOND_GE             (!((!!(S_REG[PSW]&PSW_S))^(!!(S_REG[PSW]&PSW_OV))))
#define TESTCOND_GT             (! (((!!(S_REG[PSW]&PSW_S))^(!!(S_REG[PSW]&PSW_OV))) || (S_REG[PSW]&PSW_Z)) )

/* Tag layout
 *  Bit 0-21: TAG31-TAG10
 *  Bit 22-23: Validity bits(one for each 4-byte subblock)
 *  Bit 24-27: NECRV("Reserved")
 *  Bit 28-31: 0
 */

/* One at a time: the exception flags of fpu.h are global. */
class V810 : public vb::Cpu
{
 public:

 explicit V810(const vb::CpuBus &bus);

 void reset() override;
 void run(EventHandler events) override;
 void stop() override { Running = false; }
 void setInterrupt(int level) override;
 uint32 pc() const override { return GetPC(); }
 void setPc(uint32 address) override { SetPC(address); }
 const char *name() const override { return "interpreter"; }
 const uint32 *registers() const override { return P_REG; }
 const uint32 *systemRegisters() const override { return S_REG; }
 void setRegister(unsigned which, uint32 value) override;
 void invalidate(uint32, uint32) override { }
 int stateAction(StateMem *sm, int load, int data_only) override;

 protected:

 uint32 P_REG[32];  /* Program registers PR0-PR31 */
 uint32 S_REG[32];  /* System registers  SR0-SR31 */

 /* For the recompiled code, which reaches only what is near the start of the object. */
 struct
 {
    uint32 pc, left, reason, edge;
    void *jumps;
 } Hot = {};

 vb::CpuBus Bus;

 /* Goes on from `clock` until nextEvent, or for so many instructions. An unfinished bit string instruction comes first. */
 void interpret(int32 steps);

 /* 1 where compiled instructions are in RAM, for every 128 bytes; the two RAMs share it. NULL: nowhere. */
 uint8 *CodeMap = nullptr;
 virtual void codeWritten(uint32) { }
 void Stored(uint32 A)
 {
    wrote = 1;
    if(CodeMap && CodeMap[(A >> 7) & 511])
       codeWritten(A);
 }
 uint8 *PC_ptr;
 uint8 *PC_base;

 uint32 GetPC(void) const { return (uint32)(PC_ptr - PC_base); }
 void SetPC(uint32 new_pc);

 uint32 IPendingCache;
 void RecalcIPendingCache(void);

 enum /* what lastop is after these */
 {
    LASTOP_LD  = 0x100,
    LASTOP_ST  = 0x200,
    LASTOP_IN  = 0x400,
    LASTOP_OUT = 0x800
 };
 int32 lastop;    /* The last instruction's opcode; -1: FP/MUL/DIV. A load after a load is faster. */

 enum
 {
    HALT_NONE = 0,
    HALT_HALT = 1,
    HALT_FATAL_EXCEPTION = 2
 };

 uint8 Halted;

 bool Running;

 int ilevel;

 bool in_bstr;
 uint16 in_bstr_to;

 bool bstr_subop(v810_timestamp_t &timestamp, int sub_op, int arg1);
 void fpu_subop(v810_timestamp_t &timestamp, int sub_op, int arg1, int arg2);

 void Exception(uint32 handler, uint16 eCode);

 /* The instruction cache only as far as a program can look into it: running does not fill it. */
 typedef struct
 {
    uint32 tag;
    uint32 data[2];
    bool data_valid[2];
 } V810_CacheEntry_t;

 V810_CacheEntry_t Cache[128];

 /* Bitstring variables. */
 uint32 src_cache;
 uint32 dst_cache;
 bool have_src_cache, have_dst_cache;

 /* Where instructions come from: every 64 KB of the address space. Each block ends in a few invalid instructions, which
  * lead back to the address space (see INVALID). */
 uint8 *FastMap[(1ULL << 32) / V810_FAST_MAP_PSIZE];

 uint32 LoadWord(v810_timestamp_t &timestamp, uint32 A);
 void StoreWord(v810_timestamp_t &timestamp, uint32 A, uint32 V);

 void CacheClear(uint32 start, uint32 count);
 void CacheDump(v810_timestamp_t &timestamp, const uint32 SA);
 void CacheRestore(v810_timestamp_t &timestamp, const uint32 SA);

 void SetFlag(uint32 n, bool condition);
 void SetSZ(uint32 value);

 void SetSREG(v810_timestamp_t &timestamp, unsigned int which, uint32 value);

 bool IsSubnormal(uint32 fpval);
 void FPU_Math_Template(float32 (*func)(float32, float32), uint32 arg1, uint32 arg2);
 void FPU_DoException(void);
 bool CheckFPInputException(uint32 fpval);
 bool FPU_DoesExceptionKillResult(void);
 void SetFPUOPNonFPUFlags(uint32 result);

 bool Do_BSTR_Search(v810_timestamp_t &timestamp, const int inc_mul, unsigned int bit_test);

 uint8 DummyRegion[V810_FAST_MAP_PSIZE + V810_FAST_MAP_TRAMPOLINE_SIZE];
};

#endif
