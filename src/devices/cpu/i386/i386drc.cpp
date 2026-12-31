// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    i386drc.cpp

    Recompiler for the i386 family on Apple silicon.

    It translates flat 32-bit protected mode code: code, data, extra and
    stack segment start at 0 and have no limit, as in most programs with a
    DOS extender and in 32-bit operating systems. The first 4 KB may be
    missing in the data segments. Everything else, and all instructions that
    are rare or complicated, is left to the interpreter, which can take over
    before any instruction.

    Results and timing are the same as the interpreter's, to the cycle:

    * A block of code only runs if there are enough cycles left for all of
      it. The rest of a time slice is interpreted.
    * Before a device is accessed, the number of cycles that the interpreter
      would have reached is stored. If the device has changed it (or stopped
      the processor), the block is left after this instruction.
    * If an access needs something special (a page fault, the first access
      to a page, a write to a page with recompiled code), the interpreter
      executes the instruction from its beginning. For this purpose there is
      a record (struct meta) for each such place, which tells where the
      flags and the floating-point registers are at that moment.

    The only difference is the precision of the x87. The hosts have no
    80-bit numbers, so all calculations are done with 53 bits instead of 64.
    While the recompiler is switched on, the interpreter does the same (see
    m_x87_double), so that the results don't depend on what was recompiled
    when. 64-bit integers and 80-bit numbers that are only moved around keep
    all their bits, because the interpreter handles them.

    Programs can also select 24 bits (Direct3D and many games do). Then the
    result of each addition, multiplication, division and square root is
    rounded once more. A block is made for one of the two precisions, see
    FPU_SINGLE.

    Registers of the host:

    x0-x11      temporary
    x12, x13    tables of the pages that can be read and written directly
    x16, x17    temporary, only inside of small pieces of code
    w19-w26     eax, ecx, edx, ebx, esp, ebp, esi, edi
    x27         struct context
    w28         cycles left at the start of the block
    d0-d7, d16  temporary
    d8-d15      the x87 registers (physical numbers 0-7)

    Flags: SF, ZF, CF and OF stay in the host's flags as long as possible,
    and only if someone needs them later. Otherwise they are in the context,
    in the layout of the host (N = SF, Z = ZF, C = CF, V = OF). PF is stored
    as the result it belongs to, AF as a word with the flag in bit 4.

    Other devices that overwrite code in memory (DMA) have to be reported,
    see i386_device::memory_written.

***************************************************************************/

#include "emu.h"
#include "i386drc.h"

#include "i386priv.h"

#if defined(__APPLE__) && defined(__aarch64__)

#include "osdcore.h"
#include "modules/lib/osdlib.h"

#include "softfloat3/source/include/softfloat.h"

#include "asmjit/asmjit/a64.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstring>
#include <deque>
#include <functional>
#include <unordered_map>
#include <vector>

// prints which instructions are left to the interpreter
#ifndef I386_DRC_STATS
#define I386_DRC_STATS 0
#endif

using namespace asmjit;


namespace {

// x86 flags
enum : u8 { F_C = 0x01, F_P = 0x02, F_A = 0x04, F_Z = 0x08, F_S = 0x10, F_O = 0x20, F_ALL = 0x3f, F_HOST = F_C | F_Z | F_S | F_O };

// their places in the flags of the host
constexpr u32 HOST_N = 0x80000000, HOST_Z = 0x40000000, HOST_C = 0x20000000, HOST_V = 0x10000000;

constexpr u32 host_flags(u8 flags)
{
	return ((flags & F_S) ? HOST_N : 0) | ((flags & F_Z) ? HOST_Z : 0) | ((flags & F_C) ? HOST_C : 0) | ((flags & F_O) ? HOST_V : 0);
}

// states of the x87: bits 0-2 top of stack, bits 8-15 empty registers, or one of these
constexpr u32 FPU_INTERPRETER = 0x80000000; // in the interpreter's variables
constexpr u32 FPU_UNUSABLE    = 0x40000000; // something the recompiled code can't handle
constexpr u32 FPU_SINGLE      = 0x00010000; // results are rounded to 24 bits

enum class op : u8
{
	BAD,        // for the interpreter
	NOP, ALU, TEST, MOV, MOVZX, MOVSX, LEA, INC, DEC, NOT, NEG, SHIFT, IMUL, MUL, IMUL1, DIV, IDIV,
	PUSH, POP, CALL, JMP, JCC, RET, SETCC, CDQ, CWDE, XCHG, LEAVE, SAHF,
	FPU
};

enum class fop : u8
{
	ADD, MUL, COM, COMP, SUB, SUBR, DIV, DIVR,
	LD, ST, IST, XCH, CHS, ABS, TST, LD1, LDZ, SQRT, RNDINT, STSW_AX, STSW, STCW, LDCW, NOP, FREE, COMPP
};

enum class ot : u8 { NONE, REG, MEM, IMM };                 // where an operand is
enum class fs : u8 { STI, F32, F64, I16, I32, I64 };        // sources of the x87

struct insn
{
	u32 pc = 0;
	u8 length = 0;
	op kind = op::BAD;
	u8 sub = 0;             // ALU, shift: number of the operation; conditions
	u8 size = 4;            // operand size in bytes
	u8 ssize = 0;           // MOVZX, MOVSX: size of the source
	ot d = ot::NONE, s = ot::NONE;
	u8 dreg = 0, sreg = 0;
	u32 imm = 0;
	s8 base = -1, index = -1; // memory operand
	u8 scale = 0;
	u32 disp = 0;
	u32 target = 0;         // jumps
	u16 cycles = 0;
	u8 def = 0, use = 0;    // flags: written, read
	u8 need = 0, live = 0;  // flags: written and read later, needed after this instruction
	fop f = fop::NOP;
	fs fsrc = fs::STI;
	u8 sti = 0;
	bool to_sti = false;    // result goes to st(i)
	u8 pops = 0;
	bool follow = false;    // jump inside of the block

	u32 next() const { return pc + length; }
	bool memory() const { return d == ot::MEM || s == ot::MEM; }
};

// everything needed to continue with the interpreter
struct meta
{
	u32 pc = 0;
	u16 cycles = 0;         // of the instructions before
	u16 limit = 0;          // see block
	u8 host = 0;            // flags that are only in the host's flags
	bool inverted = false;  // its carry is a "no borrow"
	bool interpret = true;  // this instruction has to be executed
	bool fpu = false;       // the following is valid
	u8 top = 0, empty = 0;
	u8 perm[8] = { };       // where the physical registers are
};

} // anonymous namespace


struct i386_drc::impl
{
	struct jump { u64 pc; void *code; };

	struct alignas(64) context
	{
		u32 *gpr;                       // eax to edi
		impl *self;
		uintptr_t const *fast_read;     // these two are loaded together
		uintptr_t const *fast_write;
		jump *jumps;
		u64 fpcr;                       // rounding mode in the layout of the host
		s32 cycles;
		u32 status;                     // of an access the long way: bit 0 fault, bit 1 leave after this instruction
		u32 fl_host, fl_res, fl_aux;    // flags
		u32 fpstate;
		u32 fsw, fcc, fcw;              // x87 status without C0-C3 and top of stack, C0-C3, control
		u32 nzcv;                       // on exit
		u32 arg;
		u64 slot;
		double fpr[8];
	};

	struct block
	{
		u32 pc = 0;
		u32 physical = 0;               // address of the first byte
		u32 physical2 = 0;              // page with the rest of an instruction across a page boundary
		u16 bytes = 0;                  // up to the end of the last byte inside of the first page
		u16 limit = 0;                  // cycles before the last instruction
		u8 count = 0;                   // instructions
		bool fpu = false;               // only valid for this state of the x87:
		u32 fpstate = 0;
		void *code = nullptr;           // null if the first instruction is for the interpreter
		block *next = nullptr;          // same address, other state of the x87
		std::vector<u32> links;         // slots that lead here
		std::vector<std::pair<u16, u16> > ranges; // first and last byte, relative to the page
#if I386_DRC_VERIFY
		std::vector<u32> pcs;
#endif
	};

	struct code_page
	{
		block *starts[4096] = { };
		std::bitset<4096> bytes;
		std::vector<block *> blocks;
		std::vector<block *> spans;     // blocks with an instruction that ends in this page
	};

	struct link
	{
		u32 target;
		block *owner;
		bool same_page;
		bool variant;                   // the state of the x87 doesn't fit
		block *registered;              // knows about this slot
	};

	enum : u32 { R_CYCLES, R_LINK, R_INDIRECT, R_INTERPRET, R_META };

	static constexpr u32 JUMPS = 4096;
	static constexpr std::size_t SLOTS = 0x80000;
	static constexpr std::size_t CODE_SIZE = 96 * 1024 * 1024;
	static constexpr int HOT = 6;       // interpreted so many times first
	static constexpr u32 HEAT = 0x4000;

	impl(i386_device &cpu);
	~impl();

	void generate_common();
	void *place(CodeHolder &ch);

	void run();
	void execute(block *b);
	bool ready();
	bool flat();
	void interpret();

	block *lookup(u32 pc, bool count);
	block *compile(u32 pc, u32 physical);
	void invalidate(block *b);
	void reset_links();
	void code_written(offs_t physical, unsigned size);
	void set_slot(u32 slot, block *b);
	u8 const *fetch_page(u32 pc, bool touch, u32 &physical);

	void flags_to_drc();
	void flags_to_interpreter();
	bool fpu_to_drc();
	void fpu_to_interpreter();
	void apply(meta const &m);

	template <typename T> static u64 read_helper(impl *self, u32 ea, u32 index);
	template <typename T> static void write_helper(impl *self, u32 ea, u32 index, u64 value);
	void begin_access(meta const &m);
	void end_access(meta const &m);

	void flush();

	i386_device &m_cpu;
	context m_ctx;
	std::unique_ptr<jump []> m_jumps;
	std::vector<u32> m_jumps_used;

	osd::virtual_memory_allocation m_memory;
	void **m_slots = nullptr;           // first part of the memory
	u8 *m_code = nullptr;               // second part
	u8 *m_code_first = nullptr;         // after the common routines
	u8 *m_code_top = nullptr;
	u8 *m_code_end = nullptr;

	// common routines
	u32 (*m_enter)(context *, void *) = nullptr;
	void *m_leave = nullptr;
	void *m_leave_meta = nullptr;
	void *m_leave_indirect = nullptr;
	void *m_unlinked = nullptr;
	void *m_read[4] = { };
	void *m_write[4] = { };

	std::deque<block> m_blocks;
	std::unordered_map<u32, std::unique_ptr<code_page> > m_pages;
	std::unique_ptr<u8 []> m_code_map;
	std::vector<link> m_links;
	std::vector<u32> m_linked;          // slots that lead to another page
	std::vector<meta> m_metas;
	std::unique_ptr<u8 []> m_heat;

	bool m_active = false;              // recompiled code is running
	bool m_leave_request = false;
	bool m_flush_request = false;
	u32 m_generation = 0;               // counts how often everything was thrown away
	bool m_flags_in_drc = false;
	bool m_fpu_in_drc = false;

#if I386_DRC_VERIFY
	void select_verify();
	bool verify(block *b);
	bool m_verify = false;
	u64 m_verified = 0, m_skipped = 0, m_failed = 0;
#endif
#if I386_DRC_STATS
	std::unordered_map<u32, u64> m_stat_bad;
	u64 m_stat_enter = 0, m_stat_interpret = 0, m_stat_reason[5] = { }, m_stat_helper = 0, m_stat_compile = 0, m_stat_run = 0, m_stat_mapping = 0;
	void count_bad(int why);
	void print_stats();
#endif
};


/***************************************************************************
    code generator: one object per block
***************************************************************************/

class i386_drc::generator
{
	friend struct i386_drc::impl;

public:
	generator(impl &drc, u32 pc, u32 physical, u8 const *page);

	// false if there is nothing to recompile at this address
	bool collect(impl::block &b);
	void generate(CodeHolder &ch, impl::block &b);

private:
	static constexpr int MAX_INSNS = 64;
	static constexpr int MAX_CYCLES = 2000;

	static a64::Gp gw(int reg) { return a64::w(19 + reg); }
	static a64::Gp gx(int reg) { return a64::x(19 + reg); }
	static a64::Vec fd(int host) { return a64::d(8 + host); }

	// where things are at a certain point of the block
	struct state
	{
		u8 host = 0;                    // flags in the host's flags
		u8 memory = F_ALL;              // flags in the context
		bool inverted = false;
		u8 top = 0, empty = 0;
		u8 perm[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
	};

	// an access that a device may answer
	struct slow
	{
		Label entry, done;
		int size;
		bool write;
		int ea;                         // register with the address
		enum { REG, FLOAT32, FLOAT64, IMM } what;
		int reg;
		int shift;                      // 8-bit registers: 0 or 8
		u32 before, after;
	};

	// decoder
	bool fetch(u32 pc, u8 &value);
	bool decode(u32 pc, insn &i);
	void decode_fpu(insn &i, u8 opcode, u8 modrm, bool memory);
	bool fpu_simulate(insn &i, u8 &top, u8 &empty) const;
	u8 live_at(u32 pc, int depth);
	unsigned cost(int index) const { return m_cpu.m_cycle_table_pm[index]; }

	// helpers
	template <typename T> a64::Mem ctx(T impl::context::*member) const
	{
		return a64::ptr(a64::x27, s32(reinterpret_cast<u8 const *>(&(m_drc.m_ctx.*member)) - reinterpret_cast<u8 const *>(&m_drc.m_ctx)));
	}
	u32 make_meta(u32 pc, int cycles, bool interpret);
	Label fault();
	void jump_common(void *target);
	a64::Gp ea(insn const &i);
	void find_page(a64::Gp table, a64::Gp address, int size, Label failed);
	a64::Gp read(insn const &i, int size, a64::Gp dest, bool sign = false);
	void add_slow(slow &&s) { m_slows.push_back(std::move(s)); }

	void spill(u8 flags);
	void prepare(u8 defined);
	void in_host(u8 flags);
	void set_host(u8 flags, bool inverted);
	a64::CondCode condition(int cc);
	void parity();

	a64::Gp get8(int reg, a64::Gp temp);
	a64::Gp get(int reg, int size, a64::Gp temp) { return (size == 1) ? get8(reg, temp) : gw(reg); }
	void put(int reg, int size, a64::Gp value);
	void alu(insn const &i, int operation, a64::Gp x, a64::Gp y, bool immediate, a64::Gp result);
	void add_imm(a64::Gp dest, a64::Gp source, u32 value);

	void emit(insn const &i);
	void emit_alu(insn const &i);
	void emit_mov(insn const &i);
	void emit_shift(insn const &i);
	void emit_muldiv(insn const &i);
	void emit_fpu(insn const &i);
	void emit_push(insn const &i, a64::Gp value);

	a64::Vec st(int n) const { return fd(m_st.perm[(m_st.top + n) & 7]); }
	void fpu_push() { m_st.top = (m_st.top - 1) & 7; m_st.empty &= ~(1 << m_st.top); }
	void fpu_pop() { m_st.empty |= 1 << m_st.top; m_st.top = (m_st.top + 1) & 7; }
	void fpu_order();
	void fpu_compare(a64::Vec b);
	void fpu_single(a64::Vec dest);

	void exit_to(u32 target, u8 live, int cycles);
	void exit_indirect(int cycles);
	void exit_interpreter(u32 pc, int cycles);
	void use_slot(u32 target, bool variant);
	void finish_slow(slow const &s);

	impl &m_drc;
	i386_device &m_cpu;
	u32 const m_start;
	u32 const m_physical;
	u8 const *const m_page;
	u8 const *m_page2 = nullptr;        // the following page, for instructions across the boundary
	u32 m_physical2 = 0;

	std::vector<insn> m_code;
	bool m_fpu = false;
	u32 m_fpstate = 0;
	bool m_single = false;
	enum { FALL, INTERPRET, JUMP } m_end = FALL;
	u32 m_end_pc = 0;

	a64::Assembler a;
	state m_st;                         // now
	state m_begin;                      // at the start of the current instruction
	int m_cycles = 0;                   // of the instructions before the current one
	int m_limit = 0;
	insn const *m_insn = nullptr;
	Label m_loop, m_fault;
	bool m_fault_used = false;
	std::vector<std::function<void ()> > m_stubs;
	std::vector<slow> m_slows;
	impl::block *m_block = nullptr;
};


i386_drc::generator::generator(impl &drc, u32 pc, u32 physical, u8 const *page)
	: m_drc(drc)
	, m_cpu(drc.m_cpu)
	, m_start(pc)
	, m_physical(physical)
	, m_page(page)
{
}


//-------------------------------------------------
//  decoder
//-------------------------------------------------

bool i386_drc::generator::fetch(u32 pc, u8 &value)
{
	if ((pc >> 12) == (m_start >> 12))
	{
		value = m_page[pc & 0xfff];
		return true;
	}
	if ((pc >> 12) == ((m_start >> 12) + 1))
	{
		if (!m_page2)
			m_page2 = m_drc.fetch_page(pc, false, m_physical2);
		if (m_page2)
		{
			value = m_page2[pc & 0xfff];
			return true;
		}
	}
	return false;
}

// returns false if the bytes can't be read; unknown instructions have the kind BAD
bool i386_drc::generator::decode(u32 pc, insn &i)
{
	i = insn();
	i.pc = pc;
	u32 at = pc;
	bool ok = true;

	auto const u8_ = [this, &at, &ok] () -> u32 { u8 v = 0; ok = fetch(at++, v) && ok; return v; };
	auto const s8_ = [&u8_] () -> u32 { return u32(s32(s8(u8(u8_())))); };
	auto const u16_ = [&u8_] () -> u32 { u32 const l = u8_(); return l | (u8_() << 8); };
	auto const u32_ = [&u16_] () -> u32 { u32 const l = u16_(); return l | (u16_() << 16); };
	auto const imm_ = [&] (int size) -> u32 { return (size == 1) ? u8_() : (size == 2) ? u16_() : u32_(); };

	u8 modrm = 0;
	auto const modrm_ = [&] ()
	{
		modrm = u8_();
		if (modrm >= 0xc0)
			return;
		int const mod = modrm >> 6;
		int rm = modrm & 7;
		if (rm == 4)
		{
			u8 const sib = u8_();
			rm = sib & 7;
			int const index = (sib >> 3) & 7;
			if (index != 4)
			{
				i.index = index;
				i.scale = sib >> 6;
			}
		}
		if (rm == 5 && mod == 0)
			i.disp = u32_();
		else
			i.base = rm;
		if (mod == 1)
			i.disp = s8_();
		else if (mod == 2)
			i.disp = u32_();
	};
	auto const rm_d = [&] () { if (modrm >= 0xc0) { i.d = ot::REG; i.dreg = modrm & 7; } else i.d = ot::MEM; };
	auto const rm_s = [&] () { if (modrm >= 0xc0) { i.s = ot::REG; i.sreg = modrm & 7; } else i.s = ot::MEM; };
	auto const reg_d = [&] () { i.d = ot::REG; i.dreg = (modrm >> 3) & 7; };
	auto const reg_s = [&] () { i.s = ot::REG; i.sreg = (modrm >> 3) & 7; };
	auto const alu_flags = [&] (int operation)
	{
		i.kind = op::ALU;
		i.sub = operation;
		i.def = (operation == 1 || operation == 4 || operation == 6) ? (F_ALL & ~F_A) : F_ALL;
		if (operation == 2 || operation == 3)
		{
			i.use = F_C;
			if (i.size != 4)
				i.kind = op::BAD;
		}
	};
	auto const shift_flags = [&] (int operation, bool by_cl)
	{
		static constexpr u8 defs[8] = { F_C | F_O, F_C | F_O, 0, 0, F_C | F_O | F_Z | F_S | F_P, F_C | F_O | F_Z | F_S | F_P, F_C | F_O | F_Z | F_S | F_P, F_C | F_O | F_Z | F_S | F_P };
		bool const mem = i.d == ot::MEM;
		i.kind = (i.size != 4 || operation == 2 || operation == 3 || (by_cl && mem)) ? op::BAD : op::SHIFT;
		i.sub = operation;
		if (by_cl)
		{
			// the flags don't change if the number is 0: reading them keeps the old ones alive
			i.def = defs[operation];
			i.use = defs[operation];
			i.cycles += cost(CYCLES_ROTATE_REG);
		}
		else
		{
			i.imm &= 0x1f;
			if (!i.imm)
				i.cycles += cost(mem ? 7 : 3);
			else
			{
				i.def = defs[operation];
				if (i.imm != 1 && operation >= 4)
					i.def &= ~F_O; // as the interpreter does it
				i.cycles += cost(mem ? CYCLES_ROTATE_MEM : CYCLES_ROTATE_REG);
			}
		}
	};

	// prefixes
	u8 b;
	for (;;)
	{
		b = u8_();
		if (b == 0x66)
			i.size = 2;
		else if (b == 0x26 || b == 0x36 || b == 0x3e)
			i.cycles += cost(0); // these segments are all the same here
		else if (b == 0x2e)
			; // but the interpreter doesn't count this one
		else
			break;
		if (at - pc > 4)
			return ok; // BAD
	}

	switch (b)
	{
	case 0x00: case 0x08: case 0x10: case 0x18: case 0x20: case 0x28: case 0x30: case 0x38:
	case 0x01: case 0x09: case 0x11: case 0x19: case 0x21: case 0x29: case 0x31: case 0x39:
		if (!(b & 1))
			i.size = 1;
		modrm_();
		rm_d();
		reg_s();
		alu_flags(b >> 3);
		if ((b >> 3) == 7)
			i.cycles += cost(i.d == ot::MEM ? CYCLES_CMP_REG_MEM : CYCLES_CMP_REG_REG);
		else
			i.cycles += cost(i.d == ot::MEM ? CYCLES_ALU_REG_MEM : CYCLES_ALU_REG_REG);
		break;

	case 0x02: case 0x0a: case 0x12: case 0x1a: case 0x22: case 0x2a: case 0x32: case 0x3a:
	case 0x03: case 0x0b: case 0x13: case 0x1b: case 0x23: case 0x2b: case 0x33: case 0x3b:
		if (!(b & 1))
			i.size = 1;
		modrm_();
		reg_d();
		rm_s();
		alu_flags(b >> 3);
		if ((b >> 3) == 7)
			i.cycles += cost(i.s == ot::MEM ? CYCLES_CMP_MEM_REG : CYCLES_CMP_REG_REG);
		else
			i.cycles += cost(i.s == ot::MEM ? CYCLES_ALU_MEM_REG : CYCLES_ALU_REG_REG);
		break;

	case 0x04: case 0x0c: case 0x14: case 0x1c: case 0x24: case 0x2c: case 0x34: case 0x3c:
	case 0x05: case 0x0d: case 0x15: case 0x1d: case 0x25: case 0x2d: case 0x35: case 0x3d:
		if (!(b & 1))
			i.size = 1;
		i.d = ot::REG;
		i.dreg = 0;
		i.s = ot::IMM;
		i.imm = imm_(i.size);
		alu_flags(b >> 3);
		i.cycles += cost(((b >> 3) == 7) ? CYCLES_CMP_IMM_ACC : CYCLES_ALU_IMM_ACC);
		break;

	case 0x80: case 0x81: case 0x83:
		if (b == 0x80)
			i.size = 1;
		modrm_();
		rm_d();
		i.s = ot::IMM;
		i.imm = (b == 0x81) ? imm_(i.size) : s8_();
		alu_flags((modrm >> 3) & 7);
		if (((modrm >> 3) & 7) == 7)
			i.cycles += cost(i.d == ot::MEM ? CYCLES_CMP_REG_MEM : CYCLES_CMP_REG_REG);
		else
			i.cycles += cost(i.d == ot::MEM ? CYCLES_ALU_REG_MEM : CYCLES_ALU_REG_REG);
		break;

	case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
	case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e: case 0x4f:
		i.kind = (b & 8) ? op::DEC : op::INC;
		i.d = ot::REG;
		i.dreg = b & 7;
		i.def = F_ALL & ~F_C;
		i.cycles += cost((b & 8) ? CYCLES_DEC_REG : CYCLES_INC_REG);
		break;

	case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
		i.kind = (i.size == 4) ? op::PUSH : op::BAD;
		i.s = ot::REG;
		i.sreg = b & 7;
		i.cycles += cost(CYCLES_PUSH_REG_SHORT);
		break;

	case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:
		i.kind = (i.size == 4) ? op::POP : op::BAD;
		i.d = ot::REG;
		i.dreg = b & 7;
		i.cycles += cost(CYCLES_POP_REG_SHORT);
		break;

	case 0x68: case 0x6a:
		i.s = ot::IMM;
		i.imm = (b == 0x6a) ? s8_() : imm_(i.size);
		i.kind = (i.size == 4) ? op::PUSH : op::BAD;
		i.cycles += cost(CYCLES_PUSH_IMM);
		break;

	case 0x69: case 0x6b:
		modrm_();
		reg_d();
		rm_s();
		i.imm = (b == 0x6b) ? s8_() : imm_(i.size);
		i.kind = (i.size == 4) ? op::IMUL : op::BAD;
		i.sub = 1; // with a constant
		i.def = F_C | F_O;
		i.cycles += cost(i.s == ot::MEM ? CYCLES_IMUL32_MEM_IMM_REG : CYCLES_IMUL32_REG_IMM_REG);
		break;

	case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
	case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f:
		i.kind = (i.size == 4) ? op::JCC : op::BAD;
		i.sub = b & 15;
		i.target = s8_();
		i.cycles += cost(CYCLES_JCC_DISP8);
		if (cost(CYCLES_JCC_DISP8) != cost(CYCLES_JCC_DISP8_NOBRANCH))
			i.kind = op::BAD;
		break;

	case 0x84: case 0x85:
		if (b == 0x84)
			i.size = 1;
		modrm_();
		rm_d();
		reg_s();
		i.kind = op::TEST;
		i.def = F_ALL & ~F_A;
		i.cycles += cost(i.d == ot::MEM ? CYCLES_TEST_REG_MEM : CYCLES_TEST_REG_REG);
		break;

	case 0x86: case 0x87:
		if (b == 0x86)
			i.size = 1;
		modrm_();
		rm_d();
		reg_s();
		i.kind = op::XCHG;
		i.cycles += cost(i.d == ot::MEM ? CYCLES_XCHG_REG_MEM : CYCLES_XCHG_REG_REG);
		break;

	case 0x88: case 0x89:
		if (b == 0x88)
			i.size = 1;
		modrm_();
		rm_d();
		reg_s();
		i.kind = op::MOV;
		i.cycles += cost(i.d == ot::MEM ? CYCLES_MOV_REG_MEM : CYCLES_MOV_REG_REG);
		break;

	case 0x8a: case 0x8b:
		if (b == 0x8a)
			i.size = 1;
		modrm_();
		reg_d();
		rm_s();
		i.kind = op::MOV;
		i.cycles += cost(i.s == ot::MEM ? CYCLES_MOV_MEM_REG : CYCLES_MOV_REG_REG);
		break;

	case 0x8d:
		modrm_();
		reg_d();
		i.kind = (modrm < 0xc0 && i.size == 4) ? op::LEA : op::BAD;
		i.cycles += cost(CYCLES_LEA);
		break;

	case 0x90:
		i.kind = op::NOP;
		i.cycles += cost(CYCLES_NOP);
		break;

	case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
		i.kind = op::XCHG;
		i.d = ot::REG;
		i.dreg = b & 7;
		i.s = ot::REG;
		i.sreg = 0;
		i.cycles += cost(CYCLES_XCHG_REG_REG);
		break;

	case 0x98:
		i.kind = (i.size == 4) ? op::CWDE : op::BAD;
		i.cycles += cost(CYCLES_CBW);
		break;

	case 0x99:
		i.kind = (i.size == 4) ? op::CDQ : op::BAD;
		i.cycles += cost(CYCLES_CWD);
		break;

	case 0x9b: // no cycles, as in the interpreter
		i.kind = op::FPU;
		i.f = fop::NOP;
		break;

	case 0x9e:
		i.kind = op::SAHF;
		i.def = F_ALL & ~F_O;
		i.cycles += cost(CYCLES_SAHF);
		break;

	case 0xa0: case 0xa1: case 0xa2: case 0xa3:
		if (!(b & 1))
			i.size = 1;
		i.disp = u32_();
		i.kind = op::MOV;
		if (b & 2)
		{
			i.d = ot::MEM;
			i.s = ot::REG;
			i.sreg = 0;
		}
		else
		{
			i.d = ot::REG;
			i.dreg = 0;
			i.s = ot::MEM;
		}
		{
			static constexpr int costs[4] = { CYCLES_MOV_IMM_MEM, CYCLES_MOV_MEM_ACC, CYCLES_MOV_MEM_ACC, CYCLES_MOV_ACC_MEM };
			i.cycles += cost(costs[b & 3]);
		}
		break;

	case 0xa8: case 0xa9:
		if (b == 0xa8)
			i.size = 1;
		i.d = ot::REG;
		i.dreg = 0;
		i.s = ot::IMM;
		i.imm = imm_(i.size);
		i.kind = op::TEST;
		i.def = F_ALL & ~F_A;
		i.cycles += cost((b == 0xa8) ? CYCLES_ALU_IMM_ACC : CYCLES_TEST_IMM_ACC);
		break;

	case 0xb0: case 0xb1: case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7:
	case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf:
		if (!(b & 8))
			i.size = 1;
		i.kind = op::MOV;
		i.d = ot::REG;
		i.dreg = b & 7;
		i.s = ot::IMM;
		i.imm = imm_(i.size);
		i.cycles += cost(CYCLES_MOV_IMM_REG);
		break;

	case 0xc0: case 0xc1: case 0xd0: case 0xd1: case 0xd2: case 0xd3:
		if (!(b & 1))
			i.size = 1;
		modrm_();
		rm_d();
		if (b < 0xd0)
		{
			i.s = ot::IMM;
			i.imm = u8_();
		}
		else if (b < 0xd2)
		{
			i.s = ot::IMM;
			i.imm = 1;
		}
		shift_flags((modrm >> 3) & 7, b >= 0xd2);
		break;

	case 0xc2: case 0xc3:
		i.kind = (i.size == 4) ? op::RET : op::BAD;
		if (b == 0xc2)
			i.imm = u16_();
		i.cycles += cost((b == 0xc2) ? CYCLES_RET_IMM : CYCLES_RET);
		break;

	case 0xc6: case 0xc7:
		if (b == 0xc6)
			i.size = 1;
		modrm_();
		rm_d();
		i.s = ot::IMM;
		i.imm = imm_(i.size);
		i.kind = op::MOV;
		i.cycles += cost(i.d == ot::MEM ? CYCLES_MOV_IMM_MEM : CYCLES_MOV_IMM_REG);
		break;

	case 0xc9:
		i.kind = (i.size == 4) ? op::LEAVE : op::BAD;
		i.cycles += cost(CYCLES_LEAVE);
		break;

	case 0xd8: case 0xd9: case 0xda: case 0xdb: case 0xdc: case 0xdd: case 0xde: case 0xdf:
		if (i.size != 4)
			break;
		modrm_();
		decode_fpu(i, b, modrm, modrm < 0xc0);
		break;

	case 0xe8:
		i.kind = (i.size == 4) ? op::CALL : op::BAD;
		i.s = ot::IMM;
		i.target = imm_(i.size);
		i.cycles += cost(CYCLES_CALL);
		break;

	case 0xe9: case 0xeb:
		i.kind = (i.size == 4) ? op::JMP : op::BAD;
		i.s = ot::IMM;
		i.target = (b == 0xeb) ? s8_() : imm_(i.size);
		i.cycles += cost((b == 0xeb) ? CYCLES_JMP_SHORT : CYCLES_JMP);
		break;

	case 0xf6: case 0xf7:
		if (b == 0xf6)
			i.size = 1;
		modrm_();
		rm_d();
		switch ((modrm >> 3) & 7)
		{
		case 0:
			i.s = ot::IMM;
			i.imm = imm_(i.size);
			i.kind = op::TEST;
			i.sub = 1; // clears AF
			i.def = F_ALL;
			i.cycles += cost(i.d == ot::MEM ? CYCLES_TEST_IMM_MEM : CYCLES_TEST_IMM_REG);
			break;
		case 2:
			i.kind = op::NOT;
			i.cycles += cost(i.d == ot::MEM ? CYCLES_NOT_MEM : CYCLES_NOT_REG);
			break;
		case 3:
			i.kind = op::NEG;
			i.def = F_ALL;
			i.cycles += cost(i.d == ot::MEM ? CYCLES_NEG_MEM : CYCLES_NEG_REG);
			break;
		case 4: case 5: case 6: case 7:
			if (i.size == 4)
			{
				static constexpr op kinds[4] = { op::MUL, op::IMUL1, op::DIV, op::IDIV };
				static constexpr int costs[4][2] =
				{
					{ CYCLES_MUL32_ACC_REG, CYCLES_MUL32_ACC_MEM }, { CYCLES_IMUL32_ACC_REG, CYCLES_IMUL32_ACC_MEM },
					{ CYCLES_DIV32_ACC_REG, CYCLES_DIV32_ACC_MEM }, { CYCLES_IDIV32_ACC_REG, CYCLES_IDIV32_ACC_MEM }
				};
				int const n = ((modrm >> 3) & 7) - 4;
				i.kind = kinds[n];
				i.s = i.d;
				i.sreg = i.dreg;
				i.d = ot::NONE;
				i.def = (n < 2) ? (F_C | F_O) : 0;
				i.cycles += cost(costs[n][i.s == ot::MEM]);
			}
			break;
		}
		break;

	case 0xfe: case 0xff:
		if (b == 0xfe)
			i.size = 1;
		modrm_();
		rm_d();
		switch ((modrm >> 3) & 7)
		{
		case 0: case 1:
			i.kind = (modrm & 8) ? op::DEC : op::INC;
			i.def = F_ALL & ~F_C;
			i.cycles += cost((modrm & 8) ? (i.d == ot::MEM ? CYCLES_DEC_MEM : CYCLES_DEC_REG) : (i.d == ot::MEM ? CYCLES_INC_MEM : CYCLES_INC_REG));
			break;
		case 2: case 4: case 6:
			if (i.size == 4)
			{
				int const n = (modrm >> 3) & 7;
				i.kind = (n == 2) ? op::CALL : (n == 4) ? op::JMP : op::PUSH;
				i.s = i.d;
				i.sreg = i.dreg;
				i.d = ot::NONE;
				if (n == 2)
					i.cycles += cost(i.s == ot::MEM ? CYCLES_CALL_MEM : CYCLES_CALL_REG);
				else if (n == 4)
					i.cycles += cost(i.s == ot::MEM ? CYCLES_JMP_MEM : CYCLES_JMP_REG);
				else
					i.cycles += cost(CYCLES_PUSH_RM);
				if (n == 6 && i.s == ot::REG)
					i.kind = op::BAD;
			}
			break;
		}
		break;

	case 0x0f:
		b = u8_();
		switch (b)
		{
		case 0x80: case 0x81: case 0x82: case 0x83: case 0x84: case 0x85: case 0x86: case 0x87:
		case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8c: case 0x8d: case 0x8e: case 0x8f:
			i.kind = (i.size == 4) ? op::JCC : op::BAD;
			i.sub = b & 15;
			i.target = imm_(i.size);
			i.cycles += cost(CYCLES_JCC_FULL_DISP);
			if (cost(CYCLES_JCC_FULL_DISP) != cost(CYCLES_JCC_FULL_DISP_NOBRANCH))
				i.kind = op::BAD;
			break;

		case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
		case 0x98: case 0x99: case 0x9a: case 0x9b: case 0x9c: case 0x9d: case 0x9e: case 0x9f:
			i.size = 1;
			modrm_();
			rm_d();
			i.kind = op::SETCC;
			i.sub = b & 15;
			i.cycles += cost(i.d == ot::MEM ? CYCLES_SETCC_MEM : CYCLES_SETCC_REG);
			break;

		case 0xaf:
			modrm_();
			reg_d();
			rm_s();
			i.kind = (i.size == 4) ? op::IMUL : op::BAD;
			i.def = F_C | F_O;
			i.cycles += cost(CYCLES_IMUL32_REG_REG); // for both kinds, as in the interpreter
			break;

		case 0xb6: case 0xb7: case 0xbe: case 0xbf:
			modrm_();
			reg_d();
			rm_s();
			i.ssize = (b & 1) ? 2 : 1;
			i.kind = (b & 8) ? op::MOVSX : op::MOVZX;
			if (i.ssize == 2 && i.size == 2)
				i.kind = op::BAD;
			i.cycles += cost((b & 8) ? (i.s == ot::MEM ? CYCLES_MOVSX_MEM_REG : CYCLES_MOVSX_REG_REG) : (i.s == ot::MEM ? CYCLES_MOVZX_MEM_REG : CYCLES_MOVZX_REG_REG));
			break;
		}
		break;
	}

	i.length = at - pc;
	if (i.kind == op::JCC)
	{
		static constexpr u8 uses[8] = { F_O, F_C, F_Z, F_C | F_Z, F_S, F_P, F_S | F_O, F_S | F_O | F_Z };
		i.use = uses[i.sub >> 1];
		i.target += i.next();
	}
	else if (i.kind == op::SETCC)
	{
		static constexpr u8 uses[8] = { F_O, F_C, F_Z, F_C | F_Z, F_S, F_P, F_S | F_O, F_S | F_O | F_Z };
		i.use = uses[i.sub >> 1];
	}
	else if ((i.kind == op::CALL || i.kind == op::JMP) && i.s == ot::IMM)
		i.target += i.next();
	if (i.size == 2)
		i.imm &= 0xffff;
	else if (i.size == 1 && i.kind != op::SHIFT)
		i.imm &= 0xff;
	return ok;
}

void i386_drc::generator::decode_fpu(insn &i, u8 opcode, u8 modrm, bool memory)
{
	int const n = (modrm >> 3) & 7;
	int const sti = modrm & 7;
	i.sti = sti;
	auto const set = [this, &i] (fop f, int cycles, int pops = 0) { i.kind = op::FPU; i.f = f; i.cycles += cost(cycles); i.pops = pops; };
	auto const arithmetic = [&] (fs source, int add, int mul, int com)
	{
		static constexpr fop ops[8] = { fop::ADD, fop::MUL, fop::COM, fop::COM, fop::SUB, fop::SUBR, fop::DIV, fop::DIVR };
		i.fsrc = source;
		set(ops[n], (n == 1) ? mul : (n == 2 || n == 3) ? com : (n >= 6) ? 73 : add, (n == 3) ? 1 : 0);
	};

	if (memory)
	{
		i.s = ot::MEM;
		switch (((opcode & 7) << 3) | n)
		{
		case 000: case 001: case 002: case 003: case 004: case 005: case 006: case 007: arithmetic(fs::F32, 8, 11, 4); break;
		case 020: case 021: case 022: case 023: case 024: case 025: case 026: case 027: arithmetic(fs::I32, 19, 22, 15); break;
		case 040: case 041: case 042: case 043: case 044: case 045: case 046: case 047: arithmetic(fs::F64, 8, 14, 4); break;
		case 060: case 061: case 062: case 063: case 064: case 065: case 066: case 067: arithmetic(fs::I16, 20, 22, 16); break;

		case 010: i.fsrc = fs::F32; set(fop::LD, 3); break;
		case 012: i.fsrc = fs::F32; set(fop::ST, 7); break;
		case 013: i.fsrc = fs::F32; set(fop::ST, 7, 1); break;
		case 015: set(fop::LDCW, 4); break;
		case 017: set(fop::STCW, 3); break;

		case 030: i.fsrc = fs::I32; set(fop::LD, 9); break;
		case 032: i.fsrc = fs::I32; set(fop::IST, 28); break;
		case 033: i.fsrc = fs::I32; set(fop::IST, 29, 1); break;

		case 050: i.fsrc = fs::F64; set(fop::LD, 3); break;
		case 052: i.fsrc = fs::F64; set(fop::ST, 8); break;
		case 053: i.fsrc = fs::F64; set(fop::ST, 8, 1); break;
		case 057: set(fop::STSW, 3); break;

		case 070: i.fsrc = fs::I16; set(fop::LD, 13); break;
		case 072: i.fsrc = fs::I16; set(fop::IST, 29); break;
		case 073: i.fsrc = fs::I16; set(fop::IST, 29, 1); break;
		case 075: i.fsrc = fs::I64; set(fop::LD, 10); break;
		case 077: i.fsrc = fs::I64; set(fop::IST, 29, 1); break;
		}
		if (i.f == fop::ST || i.f == fop::IST || i.f == fop::STCW || i.f == fop::STSW)
		{
			i.s = ot::NONE;
			i.d = ot::MEM;
		}
	}
	else
	{
		static constexpr fop reversed[8] = { fop::ADD, fop::MUL, fop::COM, fop::COM, fop::SUBR, fop::SUB, fop::DIVR, fop::DIV };
		i.fsrc = fs::STI;
		switch (opcode)
		{
		case 0xd8:
			arithmetic(fs::STI, 8, 16, 4);
			break;

		case 0xd9:
			switch (modrm)
			{
			case 0xc0: case 0xc1: case 0xc2: case 0xc3: case 0xc4: case 0xc5: case 0xc6: case 0xc7: set(fop::LD, 4); break;
			case 0xc8: case 0xc9: case 0xca: case 0xcb: case 0xcc: case 0xcd: case 0xce: case 0xcf: set(fop::XCH, 4); break;
			case 0xd0: set(fop::NOP, 3); break;
			case 0xe0: set(fop::CHS, 6); break;
			case 0xe1: set(fop::ABS, 6); break;
			case 0xe4: set(fop::TST, 4); break;
			case 0xe8: set(fop::LD1, 4); break;
			case 0xee: set(fop::LDZ, 4); break;
			case 0xfa: set(fop::SQRT, 8); break;
			case 0xfc: set(fop::RNDINT, 21); break;
			}
			break;

		case 0xda:
			if (modrm == 0xe9)
			{
				i.sti = 1;
				set(fop::COMPP, 4, 2);
			}
			break;

		case 0xdc: case 0xde:
			if (opcode == 0xde && n == 3)
			{
				if (modrm == 0xd9)
				{
					i.sti = 1;
					set(fop::COMPP, 5, 2);
				}
			}
			else if (n != 2 && n != 3)
			{
				i.to_sti = true;
				set(reversed[n], (n == 1) ? 16 : (n >= 6) ? 73 : 8, (opcode == 0xde) ? 1 : 0);
			}
			break;

		case 0xdd:
			switch (n)
			{
			case 0: set(fop::FREE, 3); break;
			case 2: set(fop::ST, 3); break;
			case 3: set(fop::ST, 3, 1); break;
			case 4: set(fop::COM, 4); break;
			case 5: set(fop::COM, 4, 1); break;
			}
			break;

		case 0xdf:
			if (modrm == 0xe0)
				set(fop::STSW_AX, 3);
			break;
		}
	}
}

// follows the stack; false if the instruction would find it full or empty
bool i386_drc::generator::fpu_simulate(insn &i, u8 &top, u8 &empty) const
{
	auto const is_empty = [&] (int n) { return BIT(empty, (top + n) & 7); };
	switch (i.f)
	{
	case fop::NOP: case fop::STSW_AX: case fop::STSW: case fop::STCW: case fop::LDCW:
		return true;

	case fop::LD:
		if (i.fsrc == fs::STI && is_empty(i.sti))
			return false;
		[[fallthrough]];
	case fop::LD1: case fop::LDZ:
		if (!is_empty(7))
			return false;
		top = (top - 1) & 7;
		empty &= ~(1 << top);
		return true;

	case fop::FREE:
		empty |= 1 << ((top + i.sti) & 7);
		return true;

	case fop::ST:
		if (is_empty(0))
			return false;
		if (i.fsrc == fs::STI)
			empty &= ~(1 << ((top + i.sti) & 7));
		break;

	case fop::CHS: case fop::ABS: case fop::TST: case fop::SQRT: case fop::RNDINT: case fop::IST:
		if (is_empty(0))
			return false;
		break;

	default:
		if (is_empty(0) || (i.fsrc == fs::STI && is_empty(i.sti)))
			return false;
		break;
	}
	for (int n = 0; n < i.pops; n++)
	{
		empty |= 1 << top;
		top = (top + 1) & 7;
	}
	return true;
}

// which flags are needed at an address: looks a few instructions ahead
u8 i386_drc::generator::live_at(u32 pc, int depth)
{
	u8 live = 0;    // needed for certain
	u8 open = F_ALL; // not decided yet
	for (int n = 0; n < 12 && open; n++)
	{
		if ((pc >> 12) != (m_start >> 12))
			break;
		insn i;
		if (!decode(pc, i) || i.kind == op::BAD)
			break;
		live |= i.use & open;
		open &= ~i.use;
		if (!(i.kind == op::SHIFT && i.s != ot::IMM))
			open &= ~i.def;
		if (i.kind == op::JCC)
		{
			if (!depth)
				break;
			live |= live_at(i.target, depth - 1) & open;
			open &= ~live;
			pc = i.next();
		}
		else if (i.kind == op::JMP || i.kind == op::CALL)
		{
			if (i.s != ot::IMM)
				break;
			pc = i.target;
		}
		else if (i.kind == op::RET)
			break;
		else
			pc = i.next();
	}
	return live | open;
}

bool i386_drc::generator::collect(impl::block &b)
{
	u32 pc = m_start;
	u8 top = 0, empty = 0;
	unsigned cycles = 0;
	u32 const page = m_start >> 12;
	std::vector<u32> visited;

	m_end = FALL;
	for (;;)
	{
		if ((pc >> 12) != page || m_code.size() >= MAX_INSNS || cycles >= MAX_CYCLES)
			break;

		insn i;
		if (!decode(pc, i))
		{
			m_end = INTERPRET;
			break;
		}

		bool const crosses = ((i.next() - 1) >> 12) != page;
		if (crosses && !m_code.empty())
			break;

		if (i.kind == op::FPU)
		{
			if (!m_fpu)
			{
				// this has to be known from here on
				m_fpu = true;
				m_drc.fpu_to_drc();
				m_fpstate = m_drc.m_ctx.fpstate;
				m_single = m_fpstate & FPU_SINGLE;
				top = m_fpstate & 7;
				empty = m_fpstate >> 8;
				m_st.top = top;
				m_st.empty = empty;
			}
			if ((m_fpstate & (FPU_INTERPRETER | FPU_UNUSABLE)) || !fpu_simulate(i, top, empty))
				i.kind = op::BAD;
		}

		if (i.kind == op::BAD)
		{
			m_end = INTERPRET;
			break;
		}

		visited.push_back(pc);
		cycles += i.cycles;
		pc = i.next();
		bool stop = crosses;
		if (i.kind == op::JMP && i.s == ot::IMM && !crosses && (i.target >> 12) == page && std::find(visited.begin(), visited.end(), i.target) == visited.end())
		{
			i.follow = true;
			pc = i.target;
		}
		else if (i.kind == op::JMP || i.kind == op::CALL || i.kind == op::RET)
		{
			m_end = JUMP;
			stop = true;
		}

		// for finding the block when its code is overwritten
		u16 const first = i.pc & 0xfff;
		u16 const last = crosses ? 0xfff : ((i.next() - 1) & 0xfff);
		if (!b.ranges.empty() && b.ranges.back().second + 1 == first)
			b.ranges.back().second = last;
		else
			b.ranges.emplace_back(first, last);
		if (crosses)
			b.physical2 = m_physical2 >> 12;

		m_code.push_back(i);
		if (stop)
			break;
	}
	m_end_pc = pc;

	b.pc = m_start;
	b.physical = m_physical;
	b.fpu = m_fpu;
	b.fpstate = m_fpstate;
	b.count = m_code.size();
	if (m_code.empty())
	{
		// remember that there is nothing to do here, until the code changes
		b.ranges.emplace_back(m_start & 0xfff, std::min<u32>((m_start & 0xfff) + 14, 0xfff));
		return false;
	}

	m_limit = cycles - m_code.back().cycles;
	b.limit = m_limit;
#if I386_DRC_VERIFY
	b.pcs = visited;
#endif

	// flags: from the end to the beginning
	u8 live = (m_end == FALL) ? live_at(m_end_pc, 2) : F_ALL;
	for (int n = int(m_code.size()) - 1; n >= 0; n--)
	{
		insn &i = m_code[n];
		if (i.kind == op::JMP && !i.follow)
			live = (i.s == ot::IMM) ? live_at(i.target, 2) : u8(F_ALL);
		else if (i.kind == op::CALL)
			live = (i.s == ot::IMM) ? live_at(i.target, 2) : u8(F_ALL);
		else if (i.kind == op::JCC)
			live |= live_at(i.target, 2);
		i.live = live;
		i.need = i.def & live;
		if (i.kind == op::SHIFT && i.s != ot::IMM)
		{
			// needs the old flags only if the new ones are needed
			live |= i.need;
		}
		else
			live = (live & ~i.def) | i.use;
	}
	return true;
}


//-------------------------------------------------
//  helpers for the code
//-------------------------------------------------

u32 i386_drc::generator::make_meta(u32 pc, int cycles, bool interpret)
{
	state const &s = interpret ? m_begin : m_st;
	meta m;
	m.pc = pc;
	m.cycles = cycles;
	m.limit = m_limit;
	m.host = s.host & ~s.memory;
	m.inverted = s.inverted;
	m.interpret = interpret;
	m.fpu = m_fpu;
	m.top = s.top;
	m.empty = s.empty;
	std::copy(std::begin(s.perm), std::end(s.perm), std::begin(m.perm));
	m_drc.m_metas.push_back(m);
	return m_drc.m_metas.size() - 1;
}

// for the current instruction: let the interpreter execute it
Label i386_drc::generator::fault()
{
	if (!m_fault_used)
	{
		m_fault_used = true;
		m_fault = a.new_label();
		u32 const index = make_meta(m_insn->pc, m_cycles, true);
		Label const label = m_fault;
		m_stubs.push_back([this, label, index] ()
				{
					a.bind(label);
					a.mov(a64::w17, index);
					jump_common(m_drc.m_leave_meta);
				});
	}
	return m_fault;
}

void i386_drc::generator::jump_common(void *target)
{
	a.b(uint64_t(target));
}

void i386_drc::generator::add_imm(a64::Gp dest, a64::Gp source, u32 value)
{
	if (!value)
	{
		if (dest.id() != source.id())
			a.mov(dest, source);
	}
	else if (arm::Utils::is_add_sub_imm(value))
		a.add(dest, source, value);
	else if (arm::Utils::is_add_sub_imm(-value & 0xffffffff))
		a.sub(dest, source, -value & 0xffffffff);
	else
	{
		a.mov(a64::w2, value);
		a.add(dest, source, a64::w2);
	}
}

// address of the memory operand, in w0 or in the register that holds it anyway
a64::Gp i386_drc::generator::ea(insn const &i)
{
	if (i.base < 0 && i.index < 0)
	{
		a.mov(a64::w0, i.disp);
		return a64::w0;
	}
	a64::Gp r = a64::w0;
	if (i.index >= 0)
	{
		if (i.base >= 0)
			a.add(a64::w0, gw(i.base), gw(i.index), a64::lsl(i.scale));
		else if (i.scale)
			a.lsl(a64::w0, gw(i.index), i.scale);
		else
			r = gw(i.index);
	}
	else
		r = gw(i.base);
	if (i.disp)
	{
		add_imm(a64::w0, r, i.disp);
		r = a64::w0;
	}
	return r;
}

// x3 = distance to the memory of the host; uses x2, keeps the flags
void i386_drc::generator::find_page(a64::Gp table, a64::Gp address, int size, Label failed)
{
	a.lsr(a64::w2, address, 12);
	a.ldr(a64::x3, a64::ptr(table, a64::x2, a64::lsl(3)));
	if (size > 1)
	{
		a.add(a64::w2, address, size - 1);
		a.eor(a64::w2, a64::w2, address);
		a.tbnz(a64::w2, 12, failed);
	}
	a.cbz(a64::x3, failed);
}

// reads the memory operand; anything but plain memory is left to the interpreter
a64::Gp i386_drc::generator::read(insn const &i, int size, a64::Gp dest, bool sign)
{
	a64::Gp const address = ea(i);
	find_page(a64::x12, address, size, fault());
	a64::Mem const m = a64::ptr(a64::x3, address.x());
	if (size == 1)
		sign ? a.ldrsb(dest, m) : a.ldrb(dest, m);
	else if (size == 2)
		sign ? a.ldrsh(dest, m) : a.ldrh(dest, m);
	else
		a.ldr(dest, m);
	return dest;
}

// makes sure that these flags are in memory
void i386_drc::generator::spill(u8 flags)
{
	flags &= F_HOST;
	if (!(flags & m_st.host & ~m_st.memory))
		return;
	u8 const keep = flags & m_st.memory & ~m_st.host;
	if (m_st.inverted)
	{
		a.cfinv();
		m_st.inverted = false;
	}
	a.mrs(a64::x16, a64::Predicate::SysReg::kNZCV);
	for (u8 f = 1; f < F_ALL; f <<= 1)
	{
		if (keep & f)
		{
			a.ldr(a64::w17, ctx(&impl::context::fl_host));
			a.eor(a64::w17, a64::w17, a64::w16);
			a.and_(a64::w17, a64::w17, host_flags(f));
			a.eor(a64::w16, a64::w16, a64::w17);
		}
	}
	a.str(a64::w16, ctx(&impl::context::fl_host));
	m_st.memory = (m_st.memory & (F_P | F_A)) | keep | m_st.host;
}

// before the host's flags are overwritten by an instruction that defines some of them
void i386_drc::generator::prepare(u8 defined)
{
	spill(m_insn->live & ~defined);
}

void i386_drc::generator::set_host(u8 flags, bool inverted)
{
	m_st.host = flags;
	m_st.memory &= ~flags;
	m_st.inverted = inverted;
}

// makes sure that these flags are in the host's flags
void i386_drc::generator::in_host(u8 flags)
{
	if (!(flags & ~m_st.host))
		return;
	spill(F_HOST & (m_insn->live | flags));
	a.ldr(a64::w16, ctx(&impl::context::fl_host));
	a.msr(a64::Predicate::SysReg::kNZCV, a64::x16);
	m_st.host = m_st.memory & F_HOST;
	m_st.inverted = false;
}

// not for the parity
a64::CondCode i386_drc::generator::condition(int cc)
{
	static constexpr u8 uses[8] = { F_O, F_C, F_Z, F_C | F_Z, F_S, F_P, F_S | F_O, F_S | F_O | F_Z };
	in_host(uses[cc >> 1]);
	switch (cc)
	{
	case 0x0: return a64::CondCode::kVS;
	case 0x1: return a64::CondCode::kVC;
	case 0x2: return m_st.inverted ? a64::CondCode::kLO : a64::CondCode::kHS;
	case 0x3: return m_st.inverted ? a64::CondCode::kHS : a64::CondCode::kLO;
	case 0x4: return a64::CondCode::kEQ;
	case 0x5: return a64::CondCode::kNE;
	case 0x6:
	case 0x7:
		if (!m_st.inverted)
		{
			a.cfinv();
			m_st.inverted = true;
		}
		return (cc & 1) ? a64::CondCode::kHI : a64::CondCode::kLS;
	case 0x8: return a64::CondCode::kMI;
	case 0x9: return a64::CondCode::kPL;
	case 0xc: return a64::CondCode::kLT;
	case 0xd: return a64::CondCode::kGE;
	case 0xe: return a64::CondCode::kLE;
	case 0xf: return a64::CondCode::kGT;
	}
	throw emu_fatalerror("i386drc: condition");
}

// bit 0 of w16 is set if the parity flag is clear
void i386_drc::generator::parity()
{
	a.ldr(a64::w16, ctx(&impl::context::fl_res));
	a.eor(a64::w16, a64::w16, a64::w16, a64::lsr(4));
	a.eor(a64::w16, a64::w16, a64::w16, a64::lsr(2));
	a.eor(a64::w16, a64::w16, a64::w16, a64::lsr(1));
}

a64::Gp i386_drc::generator::get8(int reg, a64::Gp temp)
{
	if (reg < 4)
		return gw(reg); // only the low 8 bits count
	a.lsr(temp, gw(reg & 3), 8);
	return temp;
}

void i386_drc::generator::put(int reg, int size, a64::Gp value)
{
	if (size == 4)
	{
		if (value.id() != gw(reg).id())
			a.mov(gw(reg), value);
	}
	else if (size == 2)
		a.bfi(gw(reg), value, 0, 16);
	else if (reg < 4)
		a.bfi(gw(reg), value, 0, 8);
	else
		a.bfi(gw(reg & 3), value, 8, 8);
}

// x and y may contain anything above the operand size, and so may the result
void i386_drc::generator::alu(insn const &i, int operation, a64::Gp x, a64::Gp y, bool immediate, a64::Gp result)
{
	u8 const need = i.need;
	bool const host = need & F_HOST;
	bool const logic = operation == 1 || operation == 4 || operation == 6;
	bool const compare = operation == 7;
	int const shift = 32 - i.size * 8;
	u32 imm = i.imm;

	if (need & F_A)
	{
		// logic instructions don't change this one
		if (immediate)
		{
			a.mov(a64::w9, imm);
			a.eor(a64::w8, x, a64::w9);
		}
		else
			a.eor(a64::w8, x, y);
	}

	if (logic)
	{
		if (host)
			prepare(i.def);
		if (!immediate && operation == 6 && x.id() == y.id() && i.size == 4)
		{
			// clear a register
			a.mov(result, 0);
			if (host)
				a.tst(result, result);
		}
		else
		{
			if (immediate)
			{
				if (i.size != 4 && !arm::Utils::is_logical_imm(imm, 32))
					imm |= u32(~0) << (i.size * 8);
				if (!imm || !arm::Utils::is_logical_imm(imm, 32))
				{
					a.mov(a64::w9, imm);
					y = a64::w9;
					immediate = false;
				}
			}
			if (operation == 4)
			{
				if (host && i.size == 4)
					immediate ? a.ands(result, x, imm) : a.ands(result, x, y);
				else
					immediate ? a.and_(result, x, imm) : a.and_(result, x, y);
			}
			else
			{
				if (operation == 1)
					immediate ? a.orr(result, x, imm) : a.orr(result, x, y);
				else
					immediate ? a.eor(result, x, imm) : a.eor(result, x, y);
				if (host && i.size == 4)
					a.tst(result, result);
			}
			if (host && i.size != 4)
			{
				a.lsl(a64::w9, result, shift);
				a.tst(a64::w9, a64::w9);
			}
		}
		if (host)
			set_host(i.def & F_HOST, false);
	}
	else if (operation == 2 || operation == 3)
	{
		// with carry, 32 bits only
		bool const borrow = operation == 3;
		in_host(F_C);
		if (m_st.inverted != borrow)
		{
			a.cfinv();
			m_st.inverted = borrow;
		}
		if (immediate)
		{
			a.mov(a64::w9, imm);
			y = a64::w9;
		}
		if (host)
		{
			prepare(i.def);
			borrow ? a.sbcs(result, x, y) : a.adcs(result, x, y);
			set_host(i.def & F_HOST, borrow);
		}
		else
			borrow ? a.sbc(result, x, y) : a.adc(result, x, y);
	}
	else
	{
		bool const subtract = operation != 0;
		if (host)
			prepare(i.def);
		if (i.size == 4)
		{
			// adding a negative number is the same as subtracting, including the carry
			bool sub = subtract;
			if (immediate && !arm::Utils::is_add_sub_imm(imm))
			{
				if (arm::Utils::is_add_sub_imm(-imm & 0xffffffff))
				{
					imm = -imm;
					sub = !sub;
				}
				else
				{
					a.mov(a64::w9, imm);
					y = a64::w9;
					immediate = false;
				}
			}
			a64::Gp const r = (compare && !(need & (F_P | F_A))) ? a64::wzr : result;
			if (host)
			{
				if (immediate)
					sub ? a.subs(r, x, imm) : a.adds(r, x, imm);
				else
					sub ? a.subs(r, x, y) : a.adds(r, x, y);
			}
			else if (!compare || (need & (F_P | F_A)))
			{
				if (immediate)
					sub ? a.sub(r, x, imm) : a.add(r, x, imm);
				else
					sub ? a.sub(r, x, y) : a.add(r, x, y);
			}
		}
		else if (host)
		{
			// at the upper end of the register the flags are right
			a.lsl(a64::w10, x, shift);
			if (immediate && !(imm & util::make_bitmask<u32>(i.size * 8)))
				subtract ? a.subs(a64::w10, a64::w10, 0) : a.adds(a64::w10, a64::w10, 0);
			else
			{
				if (immediate)
				{
					a.mov(a64::w9, imm);
					y = a64::w9;
				}
				subtract ? a.subs(a64::w10, a64::w10, y, a64::lsl(shift)) : a.adds(a64::w10, a64::w10, y, a64::lsl(shift));
			}
			if (!compare || (need & (F_P | F_A)))
				a.lsr(result, a64::w10, shift);
		}
		else if (!compare || (need & (F_P | F_A)))
		{
			if (immediate)
			{
				a.mov(a64::w9, imm);
				y = a64::w9;
			}
			subtract ? a.sub(result, x, y) : a.add(result, x, y);
		}
		if (host)
			set_host(i.def & F_HOST, subtract);
	}

	if (need & F_P)
	{
		a.str(result, ctx(&impl::context::fl_res));
		m_st.memory |= F_P;
	}
	if (need & F_A)
	{
		a.eor(a64::w8, a64::w8, result);
		a.str(a64::w8, ctx(&impl::context::fl_aux));
		m_st.memory |= F_A;
	}
}


//-------------------------------------------------
//  leaving the block
//-------------------------------------------------

// brings the x87 registers back to their places
void i386_drc::generator::fpu_order()
{
	if (!m_fpu)
		return;
	u8 pending = 0;
	u8 where[8];
	for (int p = 0; p < 8; p++)
	{
		where[p] = m_st.perm[p];
		if (!BIT(m_st.empty, p) && where[p] != p)
			pending |= 1 << p;
	}
	while (pending)
	{
		bool moved = false;
		for (int p = 0; p < 8; p++)
		{
			if (!BIT(pending, p))
				continue;
			bool used = false;
			for (int q = 0; q < 8; q++)
				used = used || (BIT(pending, q) && q != p && where[q] == p);
			if (!used)
			{
				a.fmov(fd(p), (where[p] == 8) ? a64::d16 : fd(where[p]));
				pending &= ~(1 << p);
				moved = true;
			}
		}
		if (!moved)
		{
			// a circle: put one of them aside
			int p = 0;
			while (!BIT(pending, p))
				p++;
			a.fmov(a64::d16, fd(p));
			for (int q = 0; q < 8; q++)
				if (BIT(pending, q) && where[q] == p)
					where[q] = 8;
		}
	}
	for (int p = 0; p < 8; p++)
		m_st.perm[p] = p;

	u32 const fpstate = m_st.top | (m_st.empty << 8) | (m_fpstate & FPU_SINGLE);
	if (fpstate != m_fpstate)
	{
		a.mov(a64::w16, fpstate);
		a.str(a64::w16, ctx(&impl::context::fpstate));
	}
}

// jumps to an address in memory, which is changed when the target is known
void i386_drc::generator::use_slot(u32 target, bool variant)
{
	u32 const slot = m_drc.m_links.size();
	if (slot >= impl::SLOTS)
		throw emu_fatalerror("i386drc: too many links"); // can't happen, see compile
	m_drc.m_links.push_back({ target, m_block, (target >> 12) == (m_start >> 12), variant, nullptr });
	m_drc.m_slots[slot] = m_drc.m_unlinked;
	u64 const address = reinterpret_cast<uintptr_t>(&m_drc.m_slots[slot]);
	a.adrp(a64::x16, address & ~u64(0xfff));
	a.add(a64::x16, a64::x16, address & 0xfff);
	a.ldr(a64::x17, a64::ptr(a64::x16));
	a.br(a64::x17);
}

void i386_drc::generator::exit_to(u32 target, u8 live, int cycles)
{
	spill(live);
	bool const same = !m_fpu || (m_st.top | (m_st.empty << 8)) == (m_fpstate & 0xffff);
	fpu_order();
	if (cycles)
		a.sub(a64::w28, a64::w28, cycles);
	if (target == m_start && same && !I386_DRC_VERIFY)
		a.b(m_loop);
	else
		use_slot(target, false);
}

// target in w1
void i386_drc::generator::exit_indirect(int cycles)
{
	spill(F_ALL);
	fpu_order();
	if (cycles)
		a.sub(a64::w28, a64::w28, cycles);
	a.ldr(a64::x3, ctx(&impl::context::jumps));
	a.and_(a64::w2, a64::w1, impl::JUMPS - 1);
	a.add(a64::x3, a64::x3, a64::x2, a64::lsl(4));
	a.ldp(a64::x4, a64::x5, a64::ptr(a64::x3));
	a.sub(a64::x4, a64::x4, a64::x1);
	Label const miss = a.new_label();
	a.cbnz(a64::x4, miss);
	a.br(a64::x5);
	a.bind(miss);
	jump_common(m_drc.m_leave_indirect);
}

void i386_drc::generator::exit_interpreter(u32 pc, int cycles)
{
	spill(F_ALL);
	fpu_order();
	if (cycles)
		a.sub(a64::w28, a64::w28, cycles);
	a.mov(a64::w0, u32(impl::R_INTERPRET));
	a.mov(a64::w1, pc);
	jump_common(m_drc.m_leave);
}


//-------------------------------------------------
//  instructions
//-------------------------------------------------

void i386_drc::generator::emit_alu(insn const &i)
{
	int operation = i.sub;
	bool const discard = i.kind == op::TEST || operation == 7;
	if (i.kind == op::TEST)
		operation = 4;
	if (i.kind == op::TEST && i.sub == 1 && (i.need & F_A))
	{
		a.str(a64::wzr, ctx(&impl::context::fl_aux));
		m_st.memory |= F_A;
	}
	insn j = i;
	if (operation == 1 || operation == 4 || operation == 6)
		j.need &= ~F_A;

	if (i.d == ot::MEM)
	{
		a64::Gp address = a64::w0;
		if (discard)
			read(i, i.size, a64::w1);
		else
		{
			address = ea(i);
			find_page(a64::x13, address, i.size, fault());
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			(i.size == 1) ? a.ldrb(a64::w1, m) : (i.size == 2) ? a.ldrh(a64::w1, m) : a.ldr(a64::w1, m);
		}
		a64::Gp const y = (i.s == ot::REG) ? get(i.sreg, i.size, a64::w5) : a64::w5;
		alu(j, operation, a64::w1, y, i.s == ot::IMM, a64::w4);
		if (!discard)
		{
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			(i.size == 1) ? a.strb(a64::w4, m) : (i.size == 2) ? a.strh(a64::w4, m) : a.str(a64::w4, m);
		}
		return;
	}

	a64::Gp y = a64::w1;
	if (i.s == ot::MEM)
		read(i, i.size, a64::w1);
	else if (i.s == ot::REG)
		y = get(i.sreg, i.size, a64::w5);
	a64::Gp const x = get(i.dreg, i.size, a64::w6);
	a64::Gp const result = (i.size == 4 && !discard) ? gw(i.dreg) : a64::w4;
	alu(j, operation, x, y, i.s == ot::IMM, result);
	if (!discard)
		put(i.dreg, i.size, result);
}

void i386_drc::generator::emit_mov(insn const &i)
{
	if (i.d == ot::REG)
	{
		if (i.s == ot::IMM)
		{
			if (i.size == 4)
				a.mov(gw(i.dreg), i.imm);
			else
			{
				a.mov(a64::w4, i.imm);
				put(i.dreg, i.size, a64::w4);
			}
		}
		else if (i.s == ot::REG)
			put(i.dreg, i.size, get(i.sreg, i.size, a64::w4));
		else
		{
			a64::Gp const address = ea(i);
			slow s{ a.new_label(), a.new_label(), i.size, false, int(address.id()), slow::REG, i.dreg, 0, 0, 0 };
			find_page(a64::x12, address, i.size, s.entry);
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			if (i.size == 4)
				a.ldr(gw(i.dreg), m);
			else
			{
				(i.size == 1) ? a.ldrb(a64::w1, m) : a.ldrh(a64::w1, m);
				put(i.dreg, i.size, a64::w1);
			}
			a.bind(s.done);
			add_slow(std::move(s));
		}
	}
	else
	{
		a64::Gp const address = ea(i);
		slow s{ a.new_label(), a.new_label(), i.size, true, int(address.id()), slow::REG, 0, 0, 0, 0 };
		find_page(a64::x13, address, i.size, s.entry);
		a64::Gp value = a64::w1;
		if (i.s == ot::IMM)
		{
			s.what = slow::IMM;
			s.reg = i.imm;
			if (i.imm)
				a.mov(a64::w1, i.imm);
			else
				value = a64::wzr;
		}
		else
		{
			value = get(i.sreg, i.size, a64::w1);
			s.reg = (i.size == 1) ? (i.sreg & 3) : i.sreg;
			s.shift = (i.size == 1 && i.sreg >= 4) ? 8 : 0;
		}
		a64::Mem const m = a64::ptr(a64::x3, address.x());
		(i.size == 1) ? a.strb(value, m) : (i.size == 2) ? a.strh(value, m) : a.str(value, m);
		a.bind(s.done);
		add_slow(std::move(s));
	}
}

void i386_drc::generator::emit_shift(insn const &i)
{
	bool const mem = i.d == ot::MEM;
	bool const by_cl = i.s != ot::IMM;
	if (by_cl && i.need)
	{
		// depends on the number whether they change
		a.b(fault());
		return;
	}
	if (!by_cl && !i.imm && !mem)
		return;

	a64::Gp address = a64::w0;
	a64::Gp x = gw(i.dreg);
	if (mem)
	{
		address = ea(i);
		find_page(a64::x13, address, 4, fault());
		a.ldr(a64::w1, a64::ptr(a64::x3, address.x()));
		x = a64::w1;
	}
	u8 const need = i.need;
	a64::Gp const result = (mem || (need & (F_C | F_O))) ? a64::w4 : gw(i.dreg);
	int const n = i.imm;
	switch (i.sub)
	{
	case 0:
		if (by_cl)
		{
			a.neg(a64::w5, gw(1));
			a.ror(result, x, a64::w5);
		}
		else
			a.ror(result, x, (32 - n) & 31);
		break;
	case 1: by_cl ? a.ror(result, x, gw(1)) : a.ror(result, x, n); break;
	case 4: case 6: by_cl ? a.lsl(result, x, gw(1)) : a.lsl(result, x, n); break;
	case 5: by_cl ? a.lsr(result, x, gw(1)) : a.lsr(result, x, n); break;
	case 7: by_cl ? a.asr(result, x, gw(1)) : a.asr(result, x, n); break;
	}

	if (!by_cl && n && need)
	{
		u8 const zs = i.def & (F_Z | F_S);
		if (need & (F_C | F_O))
		{
			prepare(i.def);
			if (zs)
			{
				a.tst(result, result);
				a.mrs(a64::x16, a64::Predicate::SysReg::kNZCV);
			}
			else
				a.mov(a64::w16, 0);
			// carry
			int bit = 0;
			a64::Gp source = x;
			switch (i.sub)
			{
			case 0: bit = 0; source = result; break;
			case 1: bit = 31; source = result; break;
			case 4: case 6: bit = 32 - n; break;
			default: bit = n - 1; break;
			}
			a.ubfx(a64::w5, source, bit, 1);
			a.bfi(a64::w16, a64::w5, 29, 1);
			if (i.def & F_O)
			{
				switch (i.sub)
				{
				case 0: a.eor(a64::w5, result, result, a64::lsr(31)); break;                                   // bit 0 ^ bit 31
				case 1: a.eor(a64::w5, result, result, a64::lsl(1)); a.lsr(a64::w5, a64::w5, 31); break;        // bit 31 ^ bit 30
				case 4: case 6: a.eor(a64::w5, x, result); a.lsr(a64::w5, a64::w5, 31); break;
				case 5: a.lsr(a64::w5, x, 31); break;
				default: a.mov(a64::w5, 0); break;
				}
				a.bfi(a64::w16, a64::w5, 28, 1);
			}
			a.msr(a64::Predicate::SysReg::kNZCV, a64::x16);
			set_host(zs | (i.def & (F_C | F_O)), false);
		}
		else if (need & (F_Z | F_S))
		{
			prepare(i.def);
			a.tst(result, result);
			set_host(F_Z | F_S, false);
		}
		if (need & F_P)
		{
			a.str(result, ctx(&impl::context::fl_res));
			m_st.memory |= F_P;
		}
	}

	if (mem)
		a.str(result, a64::ptr(a64::x3, address.x()));
	else
		put(i.dreg, 4, result);
}

void i386_drc::generator::emit_muldiv(insn const &i)
{
	a64::Gp y = a64::w1;
	if (i.s == ot::MEM)
		read(i, 4, a64::w1);
	else
		y = gw(i.sreg);

	auto const overflow = [this, &i] ()
	{
		// w5 = 0 or 1: carry and overflow
		prepare(i.def);
		a.lsl(a64::w5, a64::w5, 28);
		a.orr(a64::w5, a64::w5, a64::w5, a64::lsl(1));
		a.msr(a64::Predicate::SysReg::kNZCV, a64::x5);
		set_host(F_C | F_O, false);
	};
	auto const fits = [this] ()
	{
		// w5 = x4 is not the same as its lower half with sign
		a.sxtw(a64::x5, a64::w4);
		a.eor(a64::x5, a64::x5, a64::x4);
		a.lsr(a64::x5, a64::x5, 32);
		// not zero -> 1
		a.neg(a64::x6, a64::x5);
		a.orr(a64::x5, a64::x5, a64::x6);
		a.lsr(a64::x5, a64::x5, 63);
	};

	switch (i.kind)
	{
	case op::IMUL:
		{
			a64::Gp x = gw(i.dreg);
			if (i.sub == 1)
			{
				a.mov(a64::w9, i.imm);
				x = a64::w9;
			}
			if (i.need)
			{
				a.smull(a64::x4, x, y);
				a.mov(gw(i.dreg), a64::w4);
				fits();
				overflow();
			}
			else
				a.mul(gw(i.dreg), x, y);
		}
		break;

	case op::MUL:
	case op::IMUL1:
		(i.kind == op::MUL) ? a.umull(a64::x4, gw(0), y) : a.smull(a64::x4, gw(0), y);
		a.mov(gw(0), a64::w4);
		a.lsr(gx(2), a64::x4, 32);
		if (i.need)
		{
			if (i.kind == op::MUL)
			{
				a.neg(a64::x6, gx(2));
				a.lsr(a64::x5, a64::x6, 63);
			}
			else
				fits();
			overflow();
		}
		break;

	case op::DIV:
		a.cbz(y, fault());
		a.mov(a64::w9, y); // clears the upper half
		a.orr(a64::x4, gx(0), gx(2), a64::lsl(32));
		a.udiv(a64::x5, a64::x4, a64::x9);
		a.lsr(a64::x6, a64::x5, 32);
		a.cbnz(a64::x6, fault());
		a.msub(a64::x6, a64::x5, a64::x9, a64::x4);
		a.mov(gw(0), a64::w5);
		a.mov(gw(2), a64::w6);
		break;

	case op::IDIV:
		a.cbz(y, fault());
		a.sxtw(a64::x9, y);
		a.orr(a64::x4, gx(0), gx(2), a64::lsl(32));
		a.sdiv(a64::x5, a64::x4, a64::x9);
		a.sxtw(a64::x6, a64::w5);
		a.eor(a64::x6, a64::x6, a64::x5);
		a.cbnz(a64::x6, fault());
		a.msub(a64::x6, a64::x5, a64::x9, a64::x4);
		a.mov(gw(0), a64::w5);
		a.mov(gw(2), a64::w6);
		break;

	default:
		break;
	}
}

void i386_drc::generator::emit_push(insn const &i, a64::Gp value)
{
	a.sub(a64::w0, gw(4), 4);
	find_page(a64::x13, a64::w0, 4, fault());
	a.str(value, a64::ptr(a64::x3, a64::x0));
	a.mov(gw(4), a64::w0);
}

void i386_drc::generator::fpu_compare(a64::Vec b)
{
	prepare(0);
	if (b.is_valid())
		a.fcmp(st(0), b);
	else
		a.fcmp(st(0), 0.0);
	set_host(0, false);
	a.cset(a64::w4, a64::CondCode::kLT);    // less or not comparable: C0
	a.cset(a64::w5, a64::CondCode::kEQ);
	a.cset(a64::w6, a64::CondCode::kVS);    // not comparable: all three, and an invalid operation
	a.orr(a64::w5, a64::w5, a64::w6);
	a.orr(a64::w4, a64::w6, a64::w4, a64::lsl(8));
	a.orr(a64::w4, a64::w4, a64::w6, a64::lsl(10));
	a.orr(a64::w4, a64::w4, a64::w5, a64::lsl(14));
	a.str(a64::w4, ctx(&impl::context::fcc));
}

// The result in d1 rounded to 24 bits. The hosts' single-precision numbers have the same 24 bits, but a smaller range
// than the x87, which still has all of its exponents in this mode: such results are for the interpreter.
//
// The result was already rounded to 53 bits. If the operands have 24 bits, rounding twice always gives the right number.
// With more (doubles from memory), about one result in half a billion is wrong in the last of its 24 bits.
void i386_drc::generator::fpu_single(a64::Vec dest)
{
	Label const good = a.new_label();
	a.fcvt(a64::s2, a64::d1);
	a.fcvt(a64::d3, a64::s2);
	a.fmov(a64::w4, a64::s2);
	a.add(a64::w4, a64::w4, 0x800000);
	a.ubfx(a64::w4, a64::w4, 24, 7);        // 0 if the exponent is the lowest or the highest
	a.cbnz(a64::w4, good);
	a.fmov(a64::x4, a64::d1);
	a.fmov(a64::x5, a64::d3);
	a.eor(a64::x5, a64::x5, a64::x4);
	a.cbz(a64::x5, good);                   // zero, infinite, or a small number without more bits
	a.ubfx(a64::x5, a64::x4, 52, 11);
	a.sub(a64::x5, a64::x5, 0x7ff);
	a.cbnz(a64::x5, fault());
	a.fmov(a64::d3, a64::d1);               // not a number
	a.bind(good);
	a.fmov(dest, a64::d3);
}

void i386_drc::generator::emit_fpu(insn const &i)
{
	// source in d0 or in a register
	a64::Vec y = a64::d0;
	bool const load = i.f == fop::LD;
	if (i.s == ot::MEM && i.f != fop::LDCW && !(load && (i.fsrc == fs::F32 || i.fsrc == fs::F64)))
	{
		switch (i.fsrc)
		{
		case fs::F32:
			read(i, 4, a64::w1);
			a.fmov(a64::s0, a64::w1);
			a.fcvt(a64::d0, a64::s0);
			break;
		case fs::F64:
			{
				a64::Gp const address = ea(i);
				find_page(a64::x12, address, 8, fault());
				a.ldr(a64::d0, a64::ptr(a64::x3, address.x()));
			}
			break;
		case fs::I32:
			read(i, 4, a64::w1);
			a.scvtf(a64::d0, a64::w1);
			break;
		case fs::I16:
			read(i, 2, a64::w1, true);
			a.scvtf(a64::d0, a64::w1);
			break;
		case fs::I64:
			{
				a64::Gp const address = ea(i);
				find_page(a64::x12, address, 8, fault());
				a.ldr(a64::x1, a64::ptr(a64::x3, address.x()));
				// a number that needs more than 53 bits, or something else that is only copied
				a.eor(a64::x4, a64::x1, a64::x1, a64::asr(63));
				a.lsr(a64::x4, a64::x4, 53);
				a.cbnz(a64::x4, fault());
				a.scvtf(a64::d0, a64::x1);
			}
			break;
		default:
			break;
		}
	}
	else if (i.s != ot::MEM && i.d != ot::MEM)
		y = i.to_sti ? st(0) : st(i.sti);

	switch (i.f)
	{
	case fop::ADD: case fop::MUL: case fop::SUB: case fop::SUBR: case fop::DIV: case fop::DIVR:
		{
			a64::Vec const x = i.to_sti ? st(i.sti) : st(0);
			a64::Vec const result = m_single ? a64::d1 : x;
			switch (i.f)
			{
			case fop::ADD: a.fadd(result, x, y); break;
			case fop::MUL: a.fmul(result, x, y); break;
			case fop::SUB: a.fsub(result, x, y); break;
			case fop::SUBR: a.fsub(result, y, x); break;
			case fop::DIV: a.fdiv(result, x, y); break;
			default: a.fdiv(result, y, x); break;
			}
			if (m_single)
				fpu_single(x);
		}
		break;

	case fop::COM: case fop::COMP: case fop::COMPP:
		fpu_compare(y);
		break;

	case fop::TST:
		fpu_compare(a64::Vec());
		break;

	case fop::LD:
		if (i.fsrc == fs::STI)
		{
			fpu_push();
			a.fmov(st(0), y);
		}
		else if (i.fsrc == fs::F32 || i.fsrc == fs::F64)
		{
			int const size = (i.fsrc == fs::F32) ? 4 : 8;
			a64::Gp const address = ea(i);
			slow s{ a.new_label(), a.new_label(), size, false, int(address.id()), (size == 4) ? slow::FLOAT32 : slow::FLOAT64, 0, 0, 0, 0 };
			find_page(a64::x12, address, size, s.entry);
			fpu_push();
			s.reg = st(0).id();
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			if (size == 4)
			{
				a.ldr(a64::s0, m);
				a.fcvt(st(0), a64::s0);
			}
			else
				a.ldr(st(0), m);
			a.bind(s.done);
			add_slow(std::move(s));
		}
		else
		{
			fpu_push();
			a.fmov(st(0), a64::d0);
		}
		break;

	case fop::LD1:
		fpu_push();
		a.fmov(st(0), 1.0);
		break;

	case fop::LDZ:
		fpu_push();
		a.fmov(st(0), a64::xzr);
		break;

	case fop::ST:
		if (i.fsrc == fs::STI)
		{
			int const from = m_st.top;
			int const to = (m_st.top + i.sti) & 7;
			if (from != to)
			{
				if (i.pops)
					std::swap(m_st.perm[from], m_st.perm[to]); // the other one is gone
				else
					a.fmov(st(i.sti), st(0));
				m_st.empty &= ~(1 << to);
			}
		}
		else
		{
			int const size = (i.fsrc == fs::F32) ? 4 : 8;
			a64::Gp const address = ea(i);
			slow s{ a.new_label(), a.new_label(), size, true, int(address.id()), (size == 4) ? slow::FLOAT32 : slow::FLOAT64, 0, 0, 0, 0 };
			if (size == 4)
				a.fcvt(a64::s0, st(0));
			else
				s.reg = st(0).id();
			find_page(a64::x13, address, size, s.entry);
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			(size == 4) ? a.str(a64::s0, m) : a.str(st(0), m);
			a.bind(s.done);
			add_slow(std::move(s));
		}
		break;

	case fop::IST:
		if (i.fsrc == fs::I64)
		{
			// from 2^63 on, or not a number
			a.frinti(a64::d0, st(0));
			a.fmov(a64::x5, a64::d0);
			a.ubfx(a64::x5, a64::x5, 52, 11);
			a.sub(a64::x5, a64::x5, 1023 + 63);
			a.tbz(a64::x5, 63, fault());
			a.fcvtzs(a64::x4, a64::d0);
			a64::Gp const address = ea(i);
			find_page(a64::x13, address, 8, fault());
			a.str(a64::x4, a64::ptr(a64::x3, address.x()));
		}
		else
		{
			// too large, or not a number: the interpreter knows what to do
			a.frinti(a64::d0, st(0));
			a.fcvtzs(a64::x4, a64::d0);
			if (i.fsrc == fs::I32)
				a.sxtw(a64::x5, a64::w4);
			else
				a.sxth(a64::x5, a64::w4);
			a.eor(a64::x5, a64::x5, a64::x4);
			a.cbnz(a64::x5, fault());
			a.fmov(a64::x5, a64::d0);
			a.ubfx(a64::x5, a64::x5, 52, 11);
			a.sub(a64::x5, a64::x5, 0x7ff);
			a.cbz(a64::x5, fault());
			int const size = (i.fsrc == fs::I32) ? 4 : 2;
			a64::Gp const address = ea(i);
			find_page(a64::x13, address, size, fault());
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			(size == 4) ? a.str(a64::w4, m) : a.strh(a64::w4, m);
		}
		break;

	case fop::XCH:
		std::swap(m_st.perm[m_st.top], m_st.perm[(m_st.top + i.sti) & 7]);
		break;

	case fop::CHS: a.fneg(st(0), st(0)); break;
	case fop::ABS: a.fabs(st(0), st(0)); break;

	case fop::SQRT:
		a.fmov(a64::x4, st(0));
		a.tbnz(a64::x4, 63, fault());
		a.ubfx(a64::x5, a64::x4, 52, 11); // denormal, zero, infinite, not a number
		a.sub(a64::w5, a64::w5, 1);
		a.mov(a64::w6, 0x7fe);
		a.sub(a64::w6, a64::w5, a64::w6); // >= 0 if out of range
		a.tbz(a64::w6, 31, fault());
		if (m_single)
		{
			a.fsqrt(a64::d1, st(0));
			fpu_single(st(0));
		}
		else
			a.fsqrt(st(0), st(0));
		break;

	case fop::RNDINT: a.frinti(st(0), st(0)); break;

	case fop::STSW_AX:
	case fop::STSW:
		{
			a.ldr(a64::w4, ctx(&impl::context::fsw));
			a.ldr(a64::w5, ctx(&impl::context::fcc));
			a.orr(a64::w4, a64::w4, a64::w5);
			a.mov(a64::w5, u32(m_st.top) << 11);
			a.orr(a64::w4, a64::w4, a64::w5);
			if (i.f == fop::STSW_AX)
				a.bfi(gw(0), a64::w4, 0, 16);
			else
			{
				a64::Gp const address = ea(i);
				find_page(a64::x13, address, 2, fault());
				a.strh(a64::w4, a64::ptr(a64::x3, address.x()));
			}
		}
		break;

	case fop::STCW:
		{
			a.ldr(a64::w4, ctx(&impl::context::fcw));
			a64::Gp const address = ea(i);
			find_page(a64::x13, address, 2, fault());
			a.strh(a64::w4, a64::ptr(a64::x3, address.x()));
		}
		break;

	case fop::LDCW:
		{
			// all exceptions masked, and the block was made for this precision: otherwise it's a case for the interpreter
			read(i, 2, a64::w1);
			a.mvn(a64::w4, a64::w1);
			Label const no = fault();
			// keeps the host's flags out of it
			a.and_(a64::w5, a64::w4, 0x3f);
			a.cbnz(a64::w5, no);
			if (m_single)
			{
				a.ubfx(a64::w5, a64::w1, 8, 2);
				a.cbnz(a64::w5, no);
			}
			else
				a.tbz(a64::w1, 9, no);
			a.str(a64::w1, ctx(&impl::context::fcw));
			// rounding: 1 = down, 2 = up; the other way round in the host
			a.ubfx(a64::w4, a64::w1, 10, 2);
			a.rbit(a64::w4, a64::w4);
			a.lsr(a64::w4, a64::w4, 8);
			a.ldr(a64::x5, ctx(&impl::context::fpcr));
			a.eor(a64::x5, a64::x5, a64::x4);
			Label const same = a.new_label();
			a.cbz(a64::x5, same);
			a.str(a64::x4, ctx(&impl::context::fpcr));
			a.msr(a64::Predicate::SysReg::kFPCR, a64::x4);
			a.bind(same);
		}
		break;

	case fop::FREE:
		m_st.empty |= 1 << ((m_st.top + i.sti) & 7);
		break;

	case fop::NOP:
		break;

	default:
		throw emu_fatalerror("i386drc: x87 operation");
	}

	for (int n = 0; n < i.pops; n++)
		fpu_pop();
}

void i386_drc::generator::emit(insn const &i)
{
	switch (i.kind)
	{
	case op::NOP:
		break;

	case op::ALU:
	case op::TEST:
		emit_alu(i);
		break;

	case op::MOV:
		emit_mov(i);
		break;

	case op::MOVZX:
	case op::MOVSX:
		{
			bool const sign = i.kind == op::MOVSX;
			a64::Gp const result = (i.size == 4) ? gw(i.dreg) : a64::w4;
			if (i.s == ot::MEM)
				read(i, i.ssize, result, sign);
			else if (i.ssize == 2)
				sign ? a.sxth(result, gw(i.sreg)) : a.uxth(result, gw(i.sreg));
			else
			{
				int const bit = (i.sreg & 4) ? 8 : 0;
				sign ? a.sbfx(result, gw(i.sreg & 3), bit, 8) : a.ubfx(result, gw(i.sreg & 3), bit, 8);
			}
			if (i.size != 4)
				put(i.dreg, i.size, result);
		}
		break;

	case op::LEA:
		{
			a64::Gp const address = ea(i);
			if (address.id() != gw(i.dreg).id())
				a.mov(gw(i.dreg), address);
		}
		break;

	case op::INC:
	case op::DEC:
	case op::NEG:
		{
			insn j = i;
			bool const neg = i.kind == op::NEG;
			j.imm = 1;
			a64::Gp address = a64::w0;
			a64::Gp x = a64::w1;
			if (i.d == ot::MEM)
			{
				address = ea(i);
				find_page(a64::x13, address, i.size, fault());
				a64::Mem const m = a64::ptr(a64::x3, address.x());
				(i.size == 1) ? a.ldrb(a64::w1, m) : (i.size == 2) ? a.ldrh(a64::w1, m) : a.ldr(a64::w1, m);
			}
			else
				x = get(i.dreg, i.size, a64::w6);
			a64::Gp const result = (i.d == ot::REG && i.size == 4) ? gw(i.dreg) : a64::w4;
			if (neg)
			{
				a.mov(a64::w7, 0);
				alu(j, 5, a64::w7, x, false, result);
			}
			else
			{
				alu(j, (i.kind == op::DEC) ? 5 : 0, x, a64::w5, true, result);
			}
			if (i.d == ot::MEM)
			{
				a64::Mem const m = a64::ptr(a64::x3, address.x());
				(i.size == 1) ? a.strb(result, m) : (i.size == 2) ? a.strh(result, m) : a.str(result, m);
			}
			else
				put(i.dreg, i.size, result);
		}
		break;

	case op::NOT:
		if (i.d == ot::MEM)
		{
			a64::Gp const address = ea(i);
			find_page(a64::x13, address, i.size, fault());
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			(i.size == 1) ? a.ldrb(a64::w1, m) : (i.size == 2) ? a.ldrh(a64::w1, m) : a.ldr(a64::w1, m);
			a.mvn(a64::w1, a64::w1);
			(i.size == 1) ? a.strb(a64::w1, m) : (i.size == 2) ? a.strh(a64::w1, m) : a.str(a64::w1, m);
		}
		else
		{
			a64::Gp const result = (i.size == 4) ? gw(i.dreg) : a64::w4;
			a.mvn(result, get(i.dreg, i.size, a64::w6));
			put(i.dreg, i.size, result);
		}
		break;

	case op::SHIFT:
		emit_shift(i);
		break;

	case op::IMUL: case op::MUL: case op::IMUL1: case op::DIV: case op::IDIV:
		emit_muldiv(i);
		break;

	case op::PUSH:
		if (i.s == ot::MEM)
		{
			read(i, 4, a64::w4);
			emit_push(i, a64::w4);
		}
		else if (i.s == ot::IMM)
		{
			if (i.imm)
				a.mov(a64::w4, i.imm);
			emit_push(i, i.imm ? a64::w4 : a64::wzr);
		}
		else
			emit_push(i, gw(i.sreg));
		break;

	case op::POP:
		find_page(a64::x12, gw(4), 4, fault());
		a.ldr(a64::w1, a64::ptr(a64::x3, gx(4)));
		if (i.dreg != 4)
			a.add(gw(4), gw(4), 4);
		a.mov(gw(i.dreg), a64::w1);
		break;

	case op::LEAVE:
		find_page(a64::x12, gw(5), 4, fault());
		a.ldr(a64::w1, a64::ptr(a64::x3, gx(5)));
		a.add(gw(4), gw(5), 4);
		a.mov(gw(5), a64::w1);
		break;

	case op::CALL:
		{
			if (i.s == ot::MEM)
				read(i, 4, a64::w5);
			else if (i.s == ot::REG)
				a.mov(a64::w5, gw(i.sreg));
			a.mov(a64::w4, i.next());
			emit_push(i, a64::w4);
			if (i.s == ot::IMM)
				exit_to(i.target, i.live, m_cycles + i.cycles);
			else
			{
				a.mov(a64::w1, a64::w5);
				exit_indirect(m_cycles + i.cycles);
			}
		}
		break;

	case op::RET:
		find_page(a64::x12, gw(4), 4, fault());
		a.ldr(a64::w1, a64::ptr(a64::x3, gx(4)));
		add_imm(gw(4), gw(4), 4 + i.imm);
		exit_indirect(m_cycles + i.cycles);
		break;

	case op::JMP:
		if (i.s == ot::IMM)
		{
			if (!i.follow)
				exit_to(i.target, i.live, m_cycles + i.cycles);
		}
		else
		{
			if (i.s == ot::MEM)
				read(i, 4, a64::w1);
			else
				a.mov(a64::w1, gw(i.sreg));
			exit_indirect(m_cycles + i.cycles);
		}
		break;

	case op::JCC:
		{
			Label const taken = a.new_label();
			if ((i.sub >> 1) == 5)
			{
				parity();
				(i.sub & 1) ? a.tbnz(a64::w16, 0, taken) : a.tbz(a64::w16, 0, taken);
			}
			else
				a.b(condition(i.sub), taken);
			state const now = m_st;
			int const cycles = m_cycles + i.cycles;
			u32 const target = i.target;
			u8 const live = i.live;
			m_stubs.push_back([this, taken, now, cycles, target, live] ()
					{
						m_st = now;
						a.bind(taken);
						exit_to(target, live, cycles);
					});
		}
		break;

	case op::SETCC:
		if ((i.sub >> 1) == 5)
		{
			parity();
			if (i.sub & 1)
				a.and_(a64::w4, a64::w16, 1);
			else
			{
				a.mvn(a64::w4, a64::w16);
				a.and_(a64::w4, a64::w4, 1);
			}
		}
		else
			a.cset(a64::w4, condition(i.sub));
		if (i.d == ot::MEM)
		{
			a64::Gp const address = ea(i);
			find_page(a64::x13, address, 1, fault());
			a.strb(a64::w4, a64::ptr(a64::x3, address.x()));
		}
		else
			put(i.dreg, 1, a64::w4);
		break;

	case op::CDQ:
		a.asr(gw(2), gw(0), 31);
		break;

	case op::CWDE:
		a.sxth(gw(0), gw(0));
		break;

	case op::XCHG:
		if (i.d == ot::MEM)
		{
			a64::Gp const address = ea(i);
			find_page(a64::x13, address, i.size, fault());
			a64::Mem const m = a64::ptr(a64::x3, address.x());
			(i.size == 1) ? a.ldrb(a64::w1, m) : (i.size == 2) ? a.ldrh(a64::w1, m) : a.ldr(a64::w1, m);
			a64::Gp const value = get(i.sreg, i.size, a64::w5);
			(i.size == 1) ? a.strb(value, m) : (i.size == 2) ? a.strh(value, m) : a.str(value, m);
			put(i.sreg, i.size, a64::w1);
		}
		else if (i.dreg != i.sreg)
		{
			if (i.size == 1)
			{
				a.ubfx(a64::w4, gw(i.dreg & 3), (i.dreg & 4) ? 8 : 0, 8);
				a.ubfx(a64::w5, gw(i.sreg & 3), (i.sreg & 4) ? 8 : 0, 8);
			}
			else
			{
				a.mov(a64::w4, gw(i.dreg));
				a.mov(a64::w5, gw(i.sreg));
			}
			put(i.dreg, i.size, a64::w5);
			put(i.sreg, i.size, a64::w4);
		}
		break;

	case op::SAHF:
		a.ubfx(a64::w4, gw(0), 8, 8);
		if (i.need & F_HOST)
		{
			prepare(i.def);
			a.lsl(a64::w5, a64::w4, 24);
			a.and_(a64::w5, a64::w5, HOST_N | HOST_Z);
			a.bfi(a64::w5, a64::w4, 29, 1);
			a.msr(a64::Predicate::SysReg::kNZCV, a64::x5);
			set_host(F_C | F_Z | F_S, false);
		}
		if (i.need & F_P)
		{
			// one bit set means an odd number: flag clear
			a.mvn(a64::w5, a64::w4);
			a.ubfx(a64::w5, a64::w5, 2, 1);
			a.str(a64::w5, ctx(&impl::context::fl_res));
			m_st.memory |= F_P;
		}
		if (i.need & F_A)
		{
			a.str(a64::w4, ctx(&impl::context::fl_aux));
			m_st.memory |= F_A;
		}
		break;

	case op::FPU:
		emit_fpu(i);
		break;

	default:
		throw emu_fatalerror("i386drc: instruction");
	}
}

// the part of an access that a device answers, outside of the main path
void i386_drc::generator::finish_slow(slow const &s)
{
	int const log = (s.size == 1) ? 0 : (s.size == 2) ? 1 : (s.size == 4) ? 2 : 3;
	a.bind(s.entry);
	if (s.ea != 0)
		a.mov(a64::w0, a64::w(s.ea));
	if (s.write)
	{
		switch (s.what)
		{
		case slow::REG:
			s.shift ? a.lsr(a64::w1, a64::w(19 + s.reg), s.shift) : a.mov(a64::w1, a64::w(19 + s.reg));
			break;
		case slow::IMM: a.mov(a64::w1, u32(s.reg)); break;
		case slow::FLOAT32: a.fmov(a64::w1, a64::s0); break;
		case slow::FLOAT64: a.fmov(a64::x1, a64::d(s.reg)); break;
		}
	}
	a.mov(a64::w17, s.before);
	a.bl(uint64_t(s.write ? m_drc.m_write[log] : m_drc.m_read[log]));
	if (!s.write)
	{
		switch (s.what)
		{
		case slow::REG: put(s.reg, s.size, a64::w1); break;
		case slow::FLOAT32: a.fmov(a64::s0, a64::w1); a.fcvt(a64::d(s.reg), a64::s0); break;
		case slow::FLOAT64: a.fmov(a64::d(s.reg), a64::x1); break;
		default: break;
		}
	}
	Label const leave = a.new_label();
	a.ldr(a64::w16, ctx(&impl::context::status));
	a.cbnz(a64::w16, leave);
	a.b(s.done);
	a.bind(leave);
	a.mov(a64::w17, s.after);
	jump_common(m_drc.m_leave_meta);
}

void i386_drc::generator::generate(CodeHolder &ch, impl::block &b)
{
	ch.attach(&a);
	m_block = &b;
	m_loop = a.new_label();

	if (m_fpu)
	{
		Label const other = a.new_label();
		a.ldr(a64::w16, ctx(&impl::context::fpstate));
		a.mov(a64::w17, m_fpstate);
		a.eor(a64::w16, a64::w16, a64::w17);
		a.cbnz(a64::w16, other);
		m_stubs.push_back([this, other] () { a.bind(other); use_slot(m_start, true); });
	}
	a.bind(m_loop);
	{
		Label const out = a.new_label();
		a.cmp(a64::w28, m_limit);
		a.b(a64::CondCode::kLE, out);
		m_stubs.push_back([this, out] ()
				{
					a.bind(out);
					a.mov(a64::w0, u32(impl::R_CYCLES));
					a.mov(a64::w1, m_start);
					jump_common(m_drc.m_leave);
				});
	}

	for (insn const &i : m_code)
	{
		m_insn = &i;
		m_begin = m_st;
		m_fault_used = false;
		std::size_t const first = m_slows.size();
		emit(i);
		for (std::size_t n = first; n < m_slows.size(); n++)
		{
			m_slows[n].before = make_meta(i.pc, m_cycles, true);
			m_slows[n].after = make_meta(i.next(), m_cycles + i.cycles, false);
		}
		m_cycles += i.cycles;
	}

	if (m_end == FALL)
		exit_to(m_end_pc, live_at(m_end_pc, 2), m_cycles);
	else if (m_end == INTERPRET)
		exit_interpreter(m_end_pc, m_cycles);

	for (std::size_t n = 0; n < m_stubs.size(); n++)
		m_stubs[n]();
	for (slow const &s : m_slows)
		finish_slow(s);
}


/***************************************************************************
    run-time part
***************************************************************************/

namespace {

class throw_errors : public ErrorHandler
{
public:
	virtual void handle_error(Error err, char const *message, BaseEmitter *origin) override
	{
		throw emu_fatalerror("i386drc: asmjit error %u: %s", unsigned(err), message);
	}
};

} // anonymous namespace

i386_drc::impl::impl(i386_device &cpu)
	: m_cpu(cpu)
	, m_jumps(std::make_unique<jump []>(JUMPS))
	, m_memory({ SLOTS * sizeof(void *), CODE_SIZE }, osd::virtual_memory_allocation::READ_WRITE_EXECUTE)
	, m_code_map(std::make_unique<u8 []>(0x100000))
	, m_heat(std::make_unique<u8 []>(HEAT))
{
	if (!m_memory || !m_memory.set_access(0, m_memory.size(), osd::virtual_memory_allocation::READ_WRITE))
		throw emu_fatalerror("i386drc: no memory for the recompiled code");
	m_slots = reinterpret_cast<void **>(m_memory.get());
	m_code = reinterpret_cast<u8 *>(m_memory.get()) + SLOTS * sizeof(void *);
	m_code_end = m_code + CODE_SIZE;
	m_code_top = m_code;

	std::memset(&m_ctx, 0, sizeof(m_ctx));
	m_ctx.gpr = &m_cpu.m_reg.d[0];
	m_ctx.self = this;
	m_ctx.jumps = m_jumps.get();
	m_ctx.fpstate = FPU_INTERPRETER;
	for (u32 n = 0; n < JUMPS; n++)
		m_jumps[n].pc = ~u64(0);
	m_cpu.m_code_map = m_code_map.get();

	generate_common();
	m_code_first = m_code_top;
}

i386_drc::impl::~impl()
{
#if I386_DRC_STATS
	print_stats();
#endif
#if I386_DRC_VERIFY
	osd_printf_info("i386drc: %d blocks compared, %d skipped, %d different\n", m_verified, m_skipped, m_failed);
#endif
	m_cpu.m_code_map = nullptr;
}

// copies the code to its place
void *i386_drc::impl::place(CodeHolder &ch)
{
	std::size_t const size = ch.code_size();
	std::size_t const page = m_memory.page_size();
	u8 *const base = reinterpret_cast<u8 *>(m_memory.get());
	u8 *const target = m_code_top;
	std::size_t const first = (target - base) / page * page;
	std::size_t const last = (target - base + size + page - 1) / page * page;
	if (!m_memory.set_access(first, last - first, osd::virtual_memory_allocation::READ_WRITE))
		throw emu_fatalerror("i386drc: can't write to the recompiled code");
	Error const err = ch.copy_flattened_data(target, size, CopySectionFlags::kPadTargetBuffer);
	if (err != kErrorOk)
		throw emu_fatalerror("i386drc: asmjit error %u", unsigned(err));
	if (!m_memory.set_access(first, last - first, osd::virtual_memory_allocation::READ_EXECUTE))
		throw emu_fatalerror("i386drc: can't make the recompiled code executable");
	osd::invalidate_instruction_cache(target, size);
	m_code_top = target + ((size + 63) & ~std::size_t(63));
	return target;
}

void i386_drc::impl::generate_common()
{
	CodeHolder ch;
	throw_errors errors;
	ch.init(Environment::host(), uintptr_t(m_code_top));
	ch.set_error_handler(&errors);
	a64::Assembler a(&ch);
	using namespace a64;

	auto const ctx = [this] (auto const &member) { return ptr(x27, s32(reinterpret_cast<u8 const *>(&member) - reinterpret_cast<u8 const *>(&m_ctx))); };
	auto const align = [&a] () { a.align(AlignMode::kCode, 64); };
	auto const SR_NZCV = Predicate::SysReg::kNZCV;
	auto const SR_FPCR = Predicate::SysReg::kFPCR;

	// enter: x0 = context, x1 = code
	Label const enter = a.new_label();
	a.bind(enter);
	a.stp(x29, x30, ptr_pre(sp, -176));
	a.mov(x29, sp);
	a.stp(x19, x20, ptr(sp, 16));
	a.stp(x21, x22, ptr(sp, 32));
	a.stp(x23, x24, ptr(sp, 48));
	a.stp(x25, x26, ptr(sp, 64));
	a.stp(x27, x28, ptr(sp, 80));
	a.stp(d8, d9, ptr(sp, 96));
	a.stp(d10, d11, ptr(sp, 112));
	a.stp(d12, d13, ptr(sp, 128));
	a.stp(d14, d15, ptr(sp, 144));
	a.mov(x27, x0);
	a.mov(x16, x1);
	a.ldr(x17, ctx(m_ctx.gpr));
	a.ldp(w19, w20, ptr(x17));
	a.ldp(w21, w22, ptr(x17, 8));
	a.ldp(w23, w24, ptr(x17, 16));
	a.ldp(w25, w26, ptr(x17, 24));
	a.ldr(w28, ctx(m_ctx.cycles));
	a.ldp(d8, d9, ctx(m_ctx.fpr[0]));
	a.ldp(d10, d11, ctx(m_ctx.fpr[2]));
	a.ldp(d12, d13, ctx(m_ctx.fpr[4]));
	a.ldp(d14, d15, ctx(m_ctx.fpr[6]));
	a.ldp(x12, x13, ctx(m_ctx.fast_read));
	{
		Label const usual = a.new_label();
		a.ldr(x17, ctx(m_ctx.fpcr));
		a.cbz(x17, usual);
		a.msr(SR_FPCR, x17);
		a.bind(usual);
	}
	a.br(x16);

	// the target of a jump isn't known yet: x16 = slot
	align();
	Label const unlinked = a.new_label();
	Label const leave = a.new_label();
	a.bind(unlinked);
	a.str(x16, ctx(m_ctx.slot));
	a.mov(w0, u32(R_LINK));
	a.b(leave);

	// target not in the table: w1 = address
	Label const leave_indirect = a.new_label();
	a.bind(leave_indirect);
	a.mov(w0, u32(R_INDIRECT));
	a.b(leave);

	// w17 = number of the record
	Label const leave_meta = a.new_label();
	a.bind(leave_meta);
	a.mov(w0, u32(R_META));
	a.mov(w1, w17);

	// leave: w0 = reason, w1 = argument
	a.bind(leave);
	a.mrs(x2, SR_NZCV);
	a.str(w2, ctx(m_ctx.nzcv));
	a.str(w1, ctx(m_ctx.arg));
	a.str(w28, ctx(m_ctx.cycles));
	a.ldr(x17, ctx(m_ctx.gpr));
	a.stp(w19, w20, ptr(x17));
	a.stp(w21, w22, ptr(x17, 8));
	a.stp(w23, w24, ptr(x17, 16));
	a.stp(w25, w26, ptr(x17, 24));
	a.stp(d8, d9, ctx(m_ctx.fpr[0]));
	a.stp(d10, d11, ctx(m_ctx.fpr[2]));
	a.stp(d12, d13, ctx(m_ctx.fpr[4]));
	a.stp(d14, d15, ctx(m_ctx.fpr[6]));
	{
		Label const usual = a.new_label();
		a.ldr(x17, ctx(m_ctx.fpcr));
		a.cbz(x17, usual);
		a.msr(SR_FPCR, xzr);
		a.bind(usual);
	}
	a.ldp(x19, x20, ptr(sp, 16));
	a.ldp(x21, x22, ptr(sp, 32));
	a.ldp(x23, x24, ptr(sp, 48));
	a.ldp(x25, x26, ptr(sp, 64));
	a.ldp(x27, x28, ptr(sp, 80));
	a.ldp(d8, d9, ptr(sp, 96));
	a.ldp(d10, d11, ptr(sp, 112));
	a.ldp(d12, d13, ptr(sp, 128));
	a.ldp(d14, d15, ptr(sp, 144));
	a.ldp(x29, x30, ptr_post(sp, 176));
	a.ret(x30);

	// accesses the long way: w0 = address, x1 = value, w17 = number of the record;
	// keeps everything but x1 to x3 and x8 to x17
	Label reads[4], writes[4];
	static void *const helpers[2][4] =
	{
		{
			reinterpret_cast<void *>(&read_helper<u8>), reinterpret_cast<void *>(&read_helper<u16>),
			reinterpret_cast<void *>(&read_helper<u32>), reinterpret_cast<void *>(&read_helper<u64>)
		},
		{
			reinterpret_cast<void *>(&write_helper<u8>), reinterpret_cast<void *>(&write_helper<u16>),
			reinterpret_cast<void *>(&write_helper<u32>), reinterpret_cast<void *>(&write_helper<u64>)
		}
	};
	for (int write = 0; write < 2; write++)
	{
		for (int size = 0; size < 4; size++)
		{
			align();
			Label const entry = a.new_label();
			(write ? writes : reads)[size] = entry;
			a.bind(entry);
			a.stp(x29, x30, ptr_pre(sp, -80));
			a.stp(x0, x4, ptr(sp, 16));
			a.stp(x5, x6, ptr(sp, 32));
			a.mrs(x2, SR_NZCV);
			a.stp(x7, x17, ptr(sp, 48));
			a.str(x2, ptr(sp, 64));
			a.str(w28, ctx(m_ctx.cycles));
			Label const usual = a.new_label();
			a.ldr(x9, ctx(m_ctx.fpcr));
			a.cbz(x9, usual);
			a.msr(SR_FPCR, xzr);
			a.bind(usual);
			if (write)
				a.mov(x3, x1);
			a.mov(w1, w0);
			a.mov(w2, w17);
			a.ldr(x0, ctx(m_ctx.self));
			a.mov(x16, uint64_t(helpers[write][size]));
			a.blr(x16);
			if (!write)
				a.mov(x1, x0);
			Label const usual2 = a.new_label();
			a.ldr(x9, ctx(m_ctx.fpcr));
			a.cbz(x9, usual2);
			a.msr(SR_FPCR, x9);
			a.bind(usual2);
			a.ldr(w28, ctx(m_ctx.cycles));
			a.ldr(x2, ptr(sp, 64));
			a.ldp(x12, x13, ctx(m_ctx.fast_read));
			a.ldp(x7, x17, ptr(sp, 48));
			a.msr(SR_NZCV, x2);
			a.ldp(x5, x6, ptr(sp, 32));
			a.ldp(x0, x4, ptr(sp, 16));
			a.ldp(x29, x30, ptr_post(sp, 80));
			a.ldr(w16, ctx(m_ctx.status));
			a.tbnz(w16, 0, leave_meta);
			a.ret(x30);
		}
	}

	u8 *const base = m_code_top;
	auto const address = [&ch, base] (Label const &label) { return reinterpret_cast<void *>(base + ch.label_offset(label)); };
	m_enter = reinterpret_cast<u32 (*)(context *, void *)>(address(enter));
	m_leave = address(leave);
	m_leave_meta = address(leave_meta);
	m_leave_indirect = address(leave_indirect);
	m_unlinked = address(unlinked);
	for (int size = 0; size < 4; size++)
	{
		m_read[size] = address(reads[size]);
		m_write[size] = address(writes[size]);
	}
	place(ch);
}


//-------------------------------------------------
//  accesses the long way
//-------------------------------------------------

inline void i386_drc::impl::begin_access(meta const &m)
{
	m_ctx.status = 0;
	m_cpu.m_cycles = m_ctx.cycles - m.cycles;
	m_cpu.m_eip = m_cpu.m_pc = m.pc;
#if I386_DRC_STATS
	m_stat_helper++;
#endif
}

inline void i386_drc::impl::end_access(meta const &m)
{
	m_ctx.cycles = m_cpu.m_cycles + m.cycles;
	if (m_ctx.cycles <= m.limit || m_leave_request)
		m_ctx.status = 2;
}

template <typename T>
u64 i386_drc::impl::read_helper(impl *self, u32 ea, u32 index)
{
	meta const &m = self->m_metas[index];
	self->begin_access(m);
	if (ea < 0x1000 && !self->m_cpu.m_fast_low)
	{
		// for the interpreter, which knows the limit of the segment
		self->m_ctx.status = 1;
		return 0;
	}
	u64 value = 0;
	try
	{
		if constexpr (sizeof(T) == 1)
			value = self->m_cpu.READ8(ea);
		else if constexpr (sizeof(T) == 2)
			value = self->m_cpu.READ16(ea);
		else if constexpr (sizeof(T) == 4)
			value = self->m_cpu.READ32(ea);
		else
			value = self->m_cpu.READ64(ea);
	}
	catch (uint64_t)
	{
		self->m_ctx.status = 1;
		return 0;
	}
	self->end_access(m);
	return value;
}

template <typename T>
void i386_drc::impl::write_helper(impl *self, u32 ea, u32 index, u64 value)
{
	meta const &m = self->m_metas[index];
	self->begin_access(m);
	if (ea < 0x1000 && !self->m_cpu.m_fast_low)
	{
		self->m_ctx.status = 1;
		return;
	}
	try
	{
		if constexpr (sizeof(T) == 1)
			self->m_cpu.WRITE8(ea, value);
		else if constexpr (sizeof(T) == 2)
			self->m_cpu.WRITE16(ea, value);
		else if constexpr (sizeof(T) == 4)
			self->m_cpu.WRITE32(ea, value);
		else
			self->m_cpu.WRITE64(ea, value);
	}
	catch (uint64_t)
	{
		self->m_ctx.status = 1;
		return;
	}
	self->end_access(m);
}


//-------------------------------------------------
//  flags and x87 registers have two forms
//-------------------------------------------------

void i386_drc::impl::flags_to_drc()
{
	if (m_flags_in_drc)
		return;
	m_flags_in_drc = true;
	m_ctx.fl_host = (m_cpu.m_SF ? HOST_N : 0) | (m_cpu.m_ZF ? HOST_Z : 0) | (m_cpu.m_CF ? HOST_C : 0) | (m_cpu.m_OF ? HOST_V : 0);
	m_ctx.fl_res = m_cpu.m_PF ? 0 : 1;
	m_ctx.fl_aux = m_cpu.m_AF ? 0x10 : 0;
}

void i386_drc::impl::flags_to_interpreter()
{
	if (!m_flags_in_drc)
		return;
	m_flags_in_drc = false;
	m_cpu.m_SF = BIT(m_ctx.fl_host, 31);
	m_cpu.m_ZF = BIT(m_ctx.fl_host, 30);
	m_cpu.m_CF = BIT(m_ctx.fl_host, 29);
	m_cpu.m_OF = BIT(m_ctx.fl_host, 28);
	m_cpu.m_PF = i386_parity_table[m_ctx.fl_res & 0xff];
	m_cpu.m_AF = BIT(m_ctx.fl_aux, 4);
}

bool i386_drc::impl::fpu_to_drc()
{
	if (m_fpu_in_drc)
		return true;

	// all exceptions masked and none pending, a precision that exists, no trap for the operating system
	u16 const cw = m_cpu.m_x87_cw;
	bool const single = !BIT(cw, 8, 2);
	bool usable = ((cw & 0x3f) == 0x3f) && (single || BIT(cw, 9)) && !BIT(m_cpu.m_x87_sw, 7) && !(m_cpu.m_cr[0] & (i386_device::CR0_TS | i386_device::CR0_EM));
	int const top = (m_cpu.m_x87_sw >> 11) & 7;
	u8 empty = 0;
	auto const flags = softfloat_exceptionFlags;
	for (int n = 0; n < 8; n++)
	{
		extFloat80_t const value = m_cpu.m_x87_reg[n];
		float64_t const number = extF80_to_f64(value);
		std::memcpy(&m_ctx.fpr[n], &number, sizeof(number));
		if (BIT(m_cpu.m_x87_tw, n * 2, 2) == 3)
			empty |= 1 << n;
		else
		{
			extFloat80_t const back = f64_to_extF80(number);
			if (back.signif != value.signif || back.signExp != value.signExp)
				usable = false;
		}
	}
	softfloat_exceptionFlags = flags;
	if (!usable)
	{
		m_ctx.fpstate = FPU_UNUSABLE;
		return false;
	}

	m_ctx.fpstate = top | (empty << 8) | (single ? FPU_SINGLE : 0);
	m_ctx.fsw = (m_cpu.m_x87_sw & 0x80ff) | 0x20; // "a result was rounded": true for every program after a moment
	m_ctx.fcc = m_cpu.m_x87_sw & 0x4700;
	m_ctx.fcw = cw;
	static constexpr u32 modes[4] = { 0, 2 << 22, 1 << 22, 3 << 22 };
	m_ctx.fpcr = modes[BIT(cw, 10, 2)];
	m_fpu_in_drc = true;
	return true;
}

void i386_drc::impl::fpu_to_interpreter()
{
	if (m_fpu_in_drc)
	{
		m_fpu_in_drc = false;
		int const top = m_ctx.fpstate & 7;
		u8 const empty = m_ctx.fpstate >> 8;
		m_cpu.fpu_set_control(m_ctx.fcw);
		m_cpu.m_x87_sw = m_ctx.fsw | m_ctx.fcc | (top << 11);
		u16 tags = 0;
		auto const flags = softfloat_exceptionFlags;
		for (int n = 0; n < 8; n++)
		{
			float64_t number;
			std::memcpy(&number, &m_ctx.fpr[n], sizeof(number));
			m_cpu.m_x87_reg[n] = f64_to_extF80(number);
			int tag = 0;
			if (BIT(empty, n))
				tag = 3;
			else if (!(number.v << 1))
				tag = 1;
			else if (BIT(number.v, 52, 11) == 0x7ff)
				tag = 2;
			tags |= tag << (n * 2);
		}
		softfloat_exceptionFlags = flags;
		m_cpu.m_x87_tw = tags;
	}
	m_ctx.fpstate = FPU_INTERPRETER;
}

// continue where recompiled code has stopped
void i386_drc::impl::apply(meta const &m)
{
	m_cpu.m_cycles = m_ctx.cycles - m.cycles;
	m_cpu.m_eip = m_cpu.m_pc = m.pc;
	u32 const mask = host_flags(m.host);
	u32 const host = m.inverted ? (m_ctx.nzcv ^ HOST_C) : m_ctx.nzcv;
	m_ctx.fl_host = (m_ctx.fl_host & ~mask) | (host & mask);
	if (m.fpu)
	{
		double old[8];
		std::copy(std::begin(m_ctx.fpr), std::end(m_ctx.fpr), std::begin(old));
		for (int n = 0; n < 8; n++)
			m_ctx.fpr[n] = old[m.perm[n]];
		if (m_fpu_in_drc)
			m_ctx.fpstate = m.top | (m.empty << 8) | (m_ctx.fpstate & FPU_SINGLE);
	}
}


//-------------------------------------------------
//  finding and making blocks
//-------------------------------------------------

// touch: do what the processor does when it reads an instruction there
u8 const *i386_drc::impl::fetch_page(u32 pc, bool touch, u32 &physical)
{
	offs_t address = pc;
	if (touch)
	{
		uint32_t error;
		if (!m_cpu.translate_address(m_cpu.m_CPL, device_memory_interface::TR_FETCH, &address, &error))
			return nullptr;
	}
	else if (!m_cpu.i386_translate_address(device_memory_interface::TR_FETCH, true, &address, nullptr))
		return nullptr;
	address &= m_cpu.m_a20_mask;
	physical = address;
	offs_t const page = address & ~offs_t(0xfff);
	u8 *const base = reinterpret_cast<u8 *>(m_cpu.m_program->get_read_ptr(page));
	if (!base || reinterpret_cast<u8 *>(m_cpu.m_program->get_read_ptr(page + 0xffc)) != (base + 0xffc))
		return nullptr;
	return base;
}

i386_drc::impl::block *i386_drc::impl::lookup(u32 pc, bool count)
{
	u32 physical;
	u8 const *const memory = fetch_page(pc, true, physical);
	if (!memory)
		return nullptr;

	auto const page = m_pages.find(physical >> 12);
	if (page != m_pages.end())
	{
		for (block *b = page->second->starts[physical & 0xfff]; b; b = b->next)
		{
			if (b->pc != pc)
				continue;
			if (b->fpu)
			{
				if (!m_fpu_in_drc && m_ctx.fpstate != FPU_UNUSABLE)
					fpu_to_drc();
				if (b->fpstate != m_ctx.fpstate)
					continue;
			}
			if (b->physical2)
			{
				u32 other;
				if (!fetch_page((pc & 0xfffff000) + 0x1000, true, other) || (other >> 12) != b->physical2)
					continue;
			}
			return b;
		}
	}

	if (count)
	{
		u8 &heat = m_heat[(pc ^ (pc >> 14)) & (HEAT - 1)];
		if (++heat < HOT)
			return nullptr;
		heat = HOT;
	}
	return compile(pc, physical);
}

i386_drc::impl::block *i386_drc::impl::compile(u32 pc, u32 physical)
{
	// enough space for the largest block?
	if ((m_code_end - m_code_top) < 0x20000 || m_links.size() > SLOTS - 0x200)
		flush();

	u32 same;
	u8 const *const memory = fetch_page(pc, false, same);
	if (!memory)
		return nullptr;

	m_blocks.emplace_back();
	block &b = m_blocks.back();
	generator g(*this, pc, physical, memory);
	if (g.collect(b))
	{
		CodeHolder ch;
		throw_errors errors;
		ch.init(Environment::host(), uintptr_t(m_code_top));
		ch.set_error_handler(&errors);
		try
		{
			g.generate(ch, b);
			b.code = place(ch);
		}
		catch (emu_fatalerror const &err)
		{
			// a mistake in here shouldn't stop the game: the interpreter can do everything
			osd_printf_error("i386drc: block at %08x left to the interpreter: %s\n", pc, err.what());
			b.code = nullptr;
		}
	}
#if I386_DRC_STATS
	m_stat_compile++;
#endif

	auto &page = m_pages[physical >> 12];
	if (!page)
		page = std::make_unique<code_page>();
	page->blocks.push_back(&b);
	for (auto const &range : b.ranges)
		for (u32 n = range.first; n <= range.second; n++)
			page->bytes.set(n);
	block **last = &page->starts[physical & 0xfff];
	while (*last)
		last = &(*last)->next;
	*last = &b;
	if (b.physical2)
	{
		auto &page2 = m_pages[b.physical2];
		if (!page2)
			page2 = std::make_unique<code_page>();
		page2->spans.push_back(&b);
	}

	// from now on writes to this page have to be noticed
	bool fresh = false;
	for (u32 const p : { physical >> 12, b.physical2 })
	{
		if (p && !m_code_map[p])
		{
			m_code_map[p] = 1;
			fresh = true;
		}
	}
	if (fresh)
		m_cpu.fast_flush();
	return &b;
}

void i386_drc::impl::set_slot(u32 slot, block *b)
{
	m_slots[slot] = b->code;
	if (m_links[slot].registered != b)
	{
		m_links[slot].registered = b;
		b->links.push_back(slot);
	}
	if (!m_links[slot].same_page)
		m_linked.push_back(slot);
}

// the block is gone: its code stays in memory, but nothing leads to it any more
void i386_drc::impl::invalidate(block *b)
{
	for (u32 const slot : b->links)
		if (m_slots[slot] == b->code)
			m_slots[slot] = m_unlinked;
	b->links.clear();
	jump &j = m_jumps[b->pc & (JUMPS - 1)];
	if (j.code == b->code)
		j.pc = ~u64(0);
	b->code = nullptr;
	b->pc = 0xffffffff;
	if (m_active)
		m_leave_request = true;
}

// the pages may be somewhere else now: jumps to other pages have to look again
void i386_drc::impl::reset_links()
{
	for (u32 const slot : m_linked)
		m_slots[slot] = m_unlinked;
	m_linked.clear();
	for (u32 const n : m_jumps_used)
		m_jumps[n].pc = ~u64(0);
	m_jumps_used.clear();
#if I386_DRC_STATS
	m_stat_mapping++;
#endif
}

void i386_drc::impl::code_written(offs_t physical, unsigned size)
{
	auto const found = m_pages.find(physical >> 12);
	if (found == m_pages.end())
		return;

	code_page &page = *found->second;
	unsigned const first = physical & 0xfff;
	unsigned const last = std::min(first + size - 1, 0xfffU);
	if (first < 15 && !page.spans.empty())
	{
		// instructions that begin in the page before
		std::vector<block *> spans;
		spans.swap(page.spans);
		for (block *b : spans)
			if (b->code)
				invalidate(b);
	}

	bool hit = false;
	for (unsigned n = first; n <= last; n++)
		hit = hit || page.bytes.test(n);
	if (hit)
	{
		std::vector<block *> rest;
		for (block *b : page.blocks)
		{
			bool overlap = false;
			for (auto const &range : b->ranges)
				overlap = overlap || (first <= range.second && last >= range.first);
			if (!overlap)
			{
				rest.push_back(b);
				continue;
			}
			block **link = &page.starts[b->physical & 0xfff];
			while (*link && *link != b)
				link = &(*link)->next;
			if (*link)
				*link = b->next;
			invalidate(b);
		}
		page.blocks.swap(rest);
		page.bytes.reset();
		for (block *b : page.blocks)
			for (auto const &range : b->ranges)
				for (u32 n = range.first; n <= range.second; n++)
					page.bytes.set(n);
	}

	if (page.blocks.empty() && page.spans.empty())
	{
		// just data from now on
		m_code_map[physical >> 12] = 0;
		m_pages.erase(found);
		m_cpu.fast_flush();
	}
}

void i386_drc::impl::flush()
{
	assert(!m_active);
	m_generation++;
	m_blocks.clear();
	m_pages.clear();
	m_metas.clear();
	m_links.clear();
	m_linked.clear();
	m_jumps_used.clear();
	std::fill_n(m_code_map.get(), 0x100000, 0);
	for (u32 n = 0; n < JUMPS; n++)
		m_jumps[n].pc = ~u64(0);
	m_code_top = m_code_first;
	m_cpu.fast_flush();
}


//-------------------------------------------------
//  main loop
//-------------------------------------------------

// All segments start at 0 and have no limit. The data segments may also expand down to a limit inside of the first page:
// Phar Lap's TNT and ETS catch null pointers that way. Then the interpreter does all accesses to this page.
bool i386_drc::impl::flat()
{
	auto const &cs = m_cpu.m_sreg[CS];
	if (!cs.d || cs.base || cs.limit != 0xffffffff || !(cs.flags & 2))
		return false;
	if (!(m_cpu.m_cr[0] & i386_device::CR0_PE) || m_cpu.m_VM || !m_cpu.m_sreg[SS].d)
		return false;
	bool low = false;
	for (int const n : { DS, ES, SS })
	{
		auto const &segment = m_cpu.m_sreg[n];
		if (segment.base || !segment.valid)
			return false;
		if (segment.limit == 0xffffffff && (segment.flags & 0x0e) == 0x02)
			continue;
		if (segment.limit > 0xfff || (segment.flags & 0x0e) != 0x06 || !segment.d)
			return false;
		low = true;
	}
	if (low && m_cpu.m_fast_low)
	{
		m_cpu.m_fast_low = false;
		m_cpu.fast_flush();
	}
	return true;
}

// false if something else has to be done before or after the next instruction
bool i386_drc::impl::ready()
{
	return !(m_cpu.m_irq_state && m_cpu.m_IF)
			&& !(m_cpu.m_smi_latched && !m_cpu.m_smm)
			&& !m_cpu.m_TF && !m_cpu.m_RF && m_cpu.m_auto_clear_RF
			&& !m_cpu.m_delayed_interrupt_enable && !m_cpu.m_lock
			&& !(m_cpu.m_dr[7] & 0xff)
			&& flat();
}

void i386_drc::impl::interpret()
{
	flags_to_interpreter();
#if I386_DRC_STATS
	m_stat_interpret++;
#endif
	m_cpu.execute_one();
}

void i386_drc::impl::run()
{
#if I386_DRC_STATS
	m_stat_run++;
#endif
#if I386_DRC_VERIFY
	select_verify();
#endif
	while (m_cpu.m_cycles > 0)
	{
		if (!m_cpu.m_sreg[CS].d)
		{
			flags_to_interpreter();
			m_cpu.execute_16bit();
			continue;
		}
		if (ready())
		{
			block *const b = lookup(m_cpu.m_eip, true);
			if (b && b->code)
			{
				if (m_fpu_in_drc && (m_cpu.m_cr[0] & (i386_device::CR0_TS | i386_device::CR0_EM)))
					fpu_to_interpreter();
#if I386_DRC_VERIFY
				if (!m_verify || !verify(b))
#endif
				execute(b);
				continue;
			}
#if I386_DRC_STATS
			if (b)
				count_bad(0);
#endif
		}
		interpret();
	}
	flags_to_interpreter();
}

// stays in recompiled code as long as possible
void i386_drc::impl::execute(block *b)
{
	flags_to_drc();
	int const user = (m_cpu.m_CPL == 3) ? 1 : 0;
	m_ctx.fast_read = m_cpu.m_fast_read[user];
	m_ctx.fast_write = m_cpu.m_fast_write[user];
	m_ctx.cycles = m_cpu.m_cycles;
	void *code = b->code;
	for (;;)
	{
#if I386_DRC_STATS
		m_stat_enter++;
#endif
		m_active = true;
		u32 const reason = m_enter(&m_ctx, code);
		m_active = false;
		m_leave_request = false;
		m_cpu.m_cycles = m_ctx.cycles;
#if I386_DRC_STATS
		m_stat_reason[reason]++;
#endif

		if (reason == R_META)
		{
			meta const &m = m_metas[m_ctx.arg];
			apply(m);
			bool const again = m.interpret;
			if (m_flush_request)
			{
				m_flush_request = false;
				flush();
			}
			if (again)
			{
#if I386_DRC_STATS
				count_bad(1);
#endif
				interpret();
			}
			return;
		}

		if (reason == R_INTERPRET)
		{
			m_cpu.m_eip = m_cpu.m_pc = m_ctx.arg;
			if (m_cpu.m_cycles > 0)
			{
#if I386_DRC_STATS
				count_bad(0);
#endif
				interpret();
			}
			return;
		}

		if (reason == R_CYCLES)
		{
			// the rest of the time slice
			m_cpu.m_eip = m_cpu.m_pc = m_ctx.arg;
			for (int n = 0; n < 64 && m_cpu.m_cycles > 0; n++)
				interpret();
			return;
		}

		// the next block isn't linked
		u32 const slot = (reason == R_LINK) ? (reinterpret_cast<void **>(m_ctx.slot) - m_slots) : 0;
		u32 const pc = (reason == R_LINK) ? m_links[slot].target : m_ctx.arg;
		bool const variant = (reason == R_LINK) && m_links[slot].variant;
		m_cpu.m_eip = m_cpu.m_pc = pc;
		if (variant)
			fpu_to_drc();
		u32 const generation = m_generation;
		block *const next = lookup(pc, !variant);
		if (!next || !next->code)
			return;
#if I386_DRC_VERIFY
		if (m_verify)
			return;
#endif
		if (reason == R_INDIRECT)
		{
			u32 const n = pc & (JUMPS - 1);
			m_jumps[n].pc = pc;
			m_jumps[n].code = next->code;
			m_jumps_used.push_back(n);
		}
		else if (generation == m_generation)
		{
			// variants must only lead to later ones, or they might go round in circles
			bool good = !variant;
			if (variant)
				for (block *later = m_links[slot].owner->next; later && !good; later = later->next)
					good = later == next;
			if (good)
				set_slot(slot, next);
		}
		code = next->code;
	}
}


#if I386_DRC_VERIFY

// The environment variables DRC_VERIFY_FROM and DRC_VERIFY_UNTIL (seconds of emulated time) limit the test to one part of a
// program. Everything else runs at full speed.
void i386_drc::impl::select_verify()
{
	static char const *const from = osd_getenv("DRC_VERIFY_FROM");
	static char const *const until = osd_getenv("DRC_VERIFY_UNTIL");
	double const now = m_cpu.machine().time().as_double();
	bool const on = (!from || now >= atof(from)) && (!until || now < atof(until));
	if (on != m_verify)
	{
		// from now on the blocks must not lead to each other, or the other way around
		flush();
		m_verify = on;
		osd_printf_info("i386drc: %.3f s, comparison %s (%d blocks compared, %d skipped, %d different)\n", now, on ? "on" : "off", m_verified, m_skipped, m_failed);
	}
}

// executes a block both ways and compares; the result of the interpreter counts.
// Returns false if nothing has been done.
bool i386_drc::impl::verify(block *b)
{
	struct image
	{
		u32 reg[8]; u32 eip; int cycles;
		u32 flags;
		double fpr[8]; u32 fpstate; u32 fsw, fcw;
	};
	auto const take = [this] (image &i)
	{
		flags_to_interpreter();
		std::copy_n(m_cpu.m_reg.d, 8, i.reg);
		i.eip = m_cpu.m_eip;
		i.cycles = m_cpu.m_cycles;
		i.flags = m_cpu.get_flags();
	};
	auto const take_fpu = [this] (image &i)
	{
		fpu_to_drc();
		std::copy_n(m_ctx.fpr, 8, i.fpr);
		i.fpstate = m_ctx.fpstate;
		i.fsw = m_ctx.fsw | m_ctx.fcc;
		i.fcw = m_ctx.fcw;
	};

	if (m_cpu.m_cycles <= b->limit)
		return false;

	image before, first, second;
	if (b->fpu)
	{
		if (!fpu_to_drc())
			return false;
		take_fpu(before);
	}
	take(before);

	// the interpreter
	auto &journal = m_cpu.m_journal;
	journal.clear();
	m_cpu.m_journal_on = true;
	m_cpu.m_journal_skip = false;
	unsigned count = 0;
	u32 const mode = m_cpu.m_sreg[CS].selector;
	while (count < b->pcs.size() && m_cpu.m_eip == b->pcs[count])
	{
		m_cpu.execute_one();
		count++;
		if (m_cpu.m_journal_skip || m_cpu.m_sreg[CS].selector != mode || !b->code)
			break;
	}
	m_cpu.m_journal_on = false;
	if (m_cpu.m_journal_skip || m_cpu.m_sreg[CS].selector != mode || !b->code)
	{
		m_skipped++;
		return true;
	}
	take(first);
	if (b->fpu)
		take_fpu(first);

	// back
	std::vector<u8> written;
	for (auto const &j : journal)
	{
		u8 now[8];
		std::memcpy(now, j.where, j.size);
		written.insert(written.end(), now, now + j.size);
	}
	std::vector<u8> after;
	for (auto j = journal.rbegin(); j != journal.rend(); ++j)
		std::memcpy(j->where, j->old, j->size);
	std::copy_n(before.reg, 8, m_cpu.m_reg.d);
	m_cpu.m_eip = m_cpu.m_pc = before.eip;
	m_cpu.m_cycles = before.cycles;
	m_cpu.set_flags(before.flags);
	if (b->fpu)
	{
		fpu_to_drc();
		std::copy_n(before.fpr, 8, m_ctx.fpr);
		m_ctx.fpstate = before.fpstate;
		m_ctx.fsw = before.fsw & ~0x4700;
		m_ctx.fcc = before.fsw & 0x4700;
		m_ctx.fcw = before.fcw;
		static constexpr u32 modes[4] = { 0, 2 << 22, 1 << 22, 3 << 22 };
		m_ctx.fpcr = modes[BIT(m_ctx.fcw, 10, 2)];
		m_fpu_in_drc = true;
	}

	// recompiled code
	flags_to_drc();
	int const user = (m_cpu.m_CPL == 3) ? 1 : 0;
	m_ctx.fast_read = m_cpu.m_fast_read[user];
	m_ctx.fast_write = m_cpu.m_fast_write[user];
	m_ctx.cycles = m_cpu.m_cycles;
	m_active = true;
	u32 const reason = m_enter(&m_ctx, b->code);
	m_active = false;
	m_leave_request = false;
	m_cpu.m_cycles = m_ctx.cycles;
	bool left = false;
	switch (reason)
	{
	case R_META:
		{
			meta const m = m_metas[m_ctx.arg];
			apply(m);
			left = m.interpret;
		}
		break;
	case R_LINK:
		m_cpu.m_eip = m_links[reinterpret_cast<void **>(m_ctx.slot) - m_slots].target;
		break;
	default:
		m_cpu.m_eip = m_ctx.arg;
		break;
	}
	m_cpu.m_pc = m_cpu.m_eip;
	if (left)
	{
		// the interpreter finishes it
		for (unsigned n = 0; n < b->pcs.size() && (m_cpu.m_eip != first.eip || m_cpu.m_cycles != first.cycles); n++)
			interpret();
	}
	take(second);
	if (b->fpu)
		take_fpu(second);

	// compare
	bool same = !std::memcmp(first.reg, second.reg, sizeof(first.reg)) && first.eip == second.eip && first.cycles == second.cycles;
	u32 mask = 0;
	{
		// only the flags that somebody may still read
		u32 physical;
		u8 const *const memory = fetch_page(first.eip, false, physical);
		u8 live = F_ALL;
		if (memory && !left)
		{
			generator g(*this, first.eip, physical, memory);
			live = g.live_at(first.eip, 2);
		}
		mask = ((live & F_C) ? 1 : 0) | ((live & F_P) ? 4 : 0) | ((live & F_A) ? 0x10 : 0) | ((live & F_Z) ? 0x40 : 0) | ((live & F_S) ? 0x80 : 0) | ((live & F_O) ? 0x800 : 0) | ~0x8d5;
	}
	same = same && !((first.flags ^ second.flags) & mask);
	if (b->fpu)
	{
		same = same && first.fpstate == second.fpstate && !((first.fsw ^ second.fsw) & 0xc700) && first.fcw == second.fcw;
		for (int n = 0; n < 8; n++)
			if (!BIT(first.fpstate, 8 + n) && std::memcmp(&first.fpr[n], &second.fpr[n], 8) && !(std::isnan(first.fpr[n]) && std::isnan(second.fpr[n])))
				same = false;
	}
	std::size_t at = 0;
	bool memory_same = true;
	for (auto const &j : journal)
	{
		if (std::memcmp(j.where, &written[at], j.size))
			memory_same = false;
		at += j.size;
	}
	m_verified++;
	if (!same || !memory_same)
	{
		m_failed++;
		if (m_failed < 40)
		{
			osd_printf_info("i386drc: block %08x-%08x (%d instructions, left with %d) differs%s\n", b->pc, b->pcs.back(), count, reason, memory_same ? "" : ", memory too");
			osd_printf_info("  before %08x %08x %08x %08x %08x %08x %08x %08x fl %08x cyc %d fp %08x\n", before.reg[0], before.reg[1], before.reg[2], before.reg[3], before.reg[4], before.reg[5], before.reg[6], before.reg[7], before.flags, before.cycles, b->fpu ? before.fpstate : 0);
			for (image const *i : { &first, &second })
			{
				osd_printf_info("  %s eip %08x %08x %08x %08x %08x %08x %08x %08x %08x fl %08x cyc %d mask %08x\n", (i == &first) ? "int" : "drc", i->eip, i->reg[0], i->reg[1], i->reg[2], i->reg[3], i->reg[4], i->reg[5], i->reg[6], i->reg[7], i->flags, i->cycles, mask);
				if (b->fpu)
					osd_printf_info("      fp %08x sw %04x cw %04x %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g\n", i->fpstate, i->fsw, i->fcw, i->fpr[0], i->fpr[1], i->fpr[2], i->fpr[3], i->fpr[4], i->fpr[5], i->fpr[6], i->fpr[7]);
			}
		}
	}

	// go on with the interpreter's result
	at = 0;
	for (auto const &j : journal)
	{
		std::memcpy(j.where, &written[at], j.size);
		at += j.size;
	}
	std::copy_n(first.reg, 8, m_cpu.m_reg.d);
	m_cpu.m_eip = m_cpu.m_pc = first.eip;
	m_cpu.m_cycles = first.cycles;
	m_flags_in_drc = false;
	m_cpu.set_flags(first.flags);
	if (b->fpu)
	{
		fpu_to_drc();
		std::copy_n(first.fpr, 8, m_ctx.fpr);
		m_ctx.fpstate = first.fpstate;
		m_ctx.fsw = first.fsw & ~0x4700;
		m_ctx.fcc = first.fsw & 0x4700;
		m_ctx.fcw = first.fcw;
	}
	return true;
}

#endif // I386_DRC_VERIFY


#if I386_DRC_STATS

// which instruction: opcode, and part of the second byte
void i386_drc::impl::count_bad(int why)
{
	u32 key = 0;
	u8 b[4] = { };
	for (int n = 0; n < 4; n++)
		m_cpu.fast_read(m_cpu.m_eip + n, b[n]);
	key = (why << 28) | (b[0] << 16) | (b[1] << 8) | ((b[0] == 0x0f || b[0] == 0x66 || b[0] == 0xf3 || b[0] == 0xf2) ? b[2] : 0);
	m_stat_bad[key]++;
}

void i386_drc::impl::print_stats()
{
	osd_printf_info("i386drc: %d slices, %d entries, %d interpreted, %d device accesses, %d compiled, %d mapping changes\n", m_stat_run, m_stat_enter, m_stat_interpret, m_stat_helper, m_stat_compile, m_stat_mapping);
	osd_printf_info("i386drc: left for cycles %d, link %d, indirect %d, interpreter %d, record %d; %d bytes of code, %d links, %d records\n", m_stat_reason[0], m_stat_reason[1], m_stat_reason[2], m_stat_reason[3], m_stat_reason[4], m_code_top - m_code, m_links.size(), m_metas.size());
	std::vector<std::pair<u64, u32> > list;
	for (auto const &x : m_stat_bad)
		list.emplace_back(x.second, x.first);
	std::sort(list.rbegin(), list.rend());
	for (std::size_t n = 0; n < list.size() && n < 40; n++)
		osd_printf_info("  %07x %d\n", list[n].second, list[n].first);
}

#endif // I386_DRC_STATS


/***************************************************************************
    interface
***************************************************************************/

i386_drc::i386_drc(i386_device &cpu) : m_impl(std::make_unique<impl>(cpu)) { }
i386_drc::~i386_drc() { }
void i386_drc::run() { m_impl->run(); }
void i386_drc::mapping_changed() { m_impl->reset_links(); }
void i386_drc::code_written(offs_t physical, unsigned size) { m_impl->code_written(physical, size); }
void i386_drc::fpu_to_interpreter() { m_impl->fpu_to_interpreter(); }

void i386_drc::code_flush()
{
	if (m_impl->m_active)
		m_impl->m_flush_request = m_impl->m_leave_request = true;
	else
		m_impl->flush();
}

#else // other hosts

struct i386_drc::impl { };

i386_drc::i386_drc(i386_device &cpu) { }
i386_drc::~i386_drc() { }
void i386_drc::run() { }
void i386_drc::mapping_changed() { }
void i386_drc::code_written(offs_t physical, unsigned size) { }
void i386_drc::fpu_to_interpreter() { }
void i386_drc::code_flush() { }

#endif // defined(__APPLE__) && defined(__aarch64__)
