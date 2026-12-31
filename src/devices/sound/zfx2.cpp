// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    Zoom ZFX-2 effects processor

    A 24-bit signal processor that turns the four outputs of the ZSG-2
    (reverb send, chorus send, left, right) into the final stereo sound.
    There is no public documentation. Everything here was worked out from
    the program that Psychic Force 2012 (Taito Wolf) loads into it, and from
    the reverbs of the G-NET games for the TMS57002, which have the same
    design and similar tables. MAME's notes call the two chips functionally
    identical; this program shows that they aren't. Instructions that
    Psychic Force 2012 doesn't use aren't known, and are reported in the log.

    Host port
    ---------
    Chip select (low), clock and data, lowest bit of a byte first. Words are
    sent with their highest byte first. The first byte is the command:

    03  write coefficients: any number of groups of 00, address, 3 bytes
    05  write coefficients from address 0 on, 3 bytes each
    0c  load the program: 12 bytes of settings (not known), then 4 bytes
        for each instruction

    Memories
    --------
    - 512 (or more) instructions of 32 bits, run once for each sample
    - 256 coefficients of 24 bits
    - 256 data words of 24 bits. As in the TMS57002, they move up by one
      with each sample: what is stored at 42 is at 43 in the next sample.
    - an external DRAM for delays. Its addresses move in the same way, so an
      address minus the one of the write is the delay in samples. Addresses
      are read from the coefficients. Accesses are 9 instructions apart,
      enough for the 6 cycles that 24 bits need on the 4-bit DRAM.

    Instructions
    ------------
    31-24  calculation
           02  ALU = data              82  ALU = coefficient
           60  ALU = data - ALU        24  ALU = ALU + coefficient
           a0  ALU = data + A          44  ALU = |ALU|
           c2  ALU = ALU + 1
           14  A = data * coef         10  A = coefficient * ALU
           78  A = A +- data * coef    12  A = A + coef * ALU
           3a  A = data                50  A = unsigned coefficient * ALU
           91  load a pointer          aa  external memory
           33, 7d  start and end of the program

    23-16  done on the side, before the calculation
           04  store A, or B if bit 12 is set
           80  store the ALU           84  store the low half of A
           10  the sum also goes to B  14  both 04 and 10
           01  subtract the product (with 78)
           a8  scale A by 4 from the next instruction on if bit 12 is set,
               else by 1
           48, c8  input 0/1, 2/3 (bit 8 set: the first of the two)
           0a  output (bit 8 set: right)
           20  store the word that the external memory has fetched

           With 91: 20 and 28 first and second coefficient pointer, 2a what
           the second one can be changed by, 08 where fetched words go.
           With aa: 20 store the word fetched before, 10 write, 14 store A
           or B and write it.

    15-8   flags. Bit 13 is set if bits 7-0 are a coefficient address, bit
           15 if the second pointer supplies it instead (with bit 0 set, the
           pointer changes after use). For data * coef, bit 11 selects the
           second pointer, and bit 10 increments the pointer after use.

    7-0    address. The order of its bits, from the lowest to the highest,
           is 7, 2, 6, 3, 1, 5, 4, 0.

    Results of a multiplication can be stored two instructions later, those
    of the ALU in the next one.

    The program of Psychic Force 2012
    ---------------------------------
    - Chorus: two taps, 10 to 26 ms, moved by a triangle wave of 0.39 Hz in
      opposite directions.
    - Reverb: a low-pass, 40 ms of delay, two all-pass filters in a row, six
      comb filters of 71 to 145 ms that split their feedback into a low and
      a high band with a gain for each, and for each side six taps of the
      combs and two more all-pass filters.
    - Coefficients 51 to 54 mix left and right (command 71 of the sound
      program: stereo or mono), 55 is the master volume (command 70).

    TODO:
    - Rounding, saturation, and whether the ALU wraps around are guesses.
    - The settings at the start of the program, and pointer 91/00.

***************************************************************************/

#include "emu.h"
#include "zfx2.h"

#include <algorithm>

#define LOG_PROGRAM (1U << 1)

//#define VERBOSE (LOG_GENERAL | LOG_PROGRAM)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(ZFX2, zfx2_device, "zfx2", "Zoom ZFX-2")


namespace {

constexpr s32 FULL_SCALE = 0x800000;

inline s32 saturate(s64 value)
{
	return s32(std::clamp<s64>(value, -FULL_SCALE, FULL_SCALE - 1));
}

} // anonymous namespace


zfx2_device::zfx2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, ZFX2, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, m_stream(nullptr)
	, m_program_length(0)
	, m_base(0)
	, m_cs(1), m_clk(1), m_din(0)
	, m_shift(0), m_bits(0)
	, m_command(0)
	, m_count(0)
	, m_address(0)
	, m_word(0)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void zfx2_device::device_start()
{
	m_stream = stream_alloc(4, 2, clock() / 768);
	m_delay = make_unique_clear<s32[]>(DELAY_SIZE);

	std::fill(std::begin(m_header), std::end(m_header), 0);
	std::fill(std::begin(m_program), std::end(m_program), 0);
	std::fill(std::begin(m_coef), std::end(m_coef), 0);
	std::fill(std::begin(m_data), std::end(m_data), 0);

	save_item(NAME(m_header));
	save_item(NAME(m_program));
	save_item(NAME(m_program_length));
	save_item(NAME(m_coef));
	save_item(NAME(m_data));
	save_pointer(NAME(m_delay), DELAY_SIZE);
	save_item(NAME(m_base));
	save_item(NAME(m_cs));
	save_item(NAME(m_clk));
	save_item(NAME(m_din));
	save_item(NAME(m_shift));
	save_item(NAME(m_bits));
	save_item(NAME(m_command));
	save_item(NAME(m_count));
	save_item(NAME(m_address));
	save_item(NAME(m_word));
}


//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void zfx2_device::device_reset()
{
	m_stream->update();

	// silent until the host has loaded a program
	m_program_length = 0;
	m_steps.clear();
	std::fill(std::begin(m_data), std::end(m_data), 0);
	std::fill_n(m_delay.get(), DELAY_SIZE, 0);
	m_base = 0;

	m_bits = 0;
	m_count = 0;
	m_command = 0;
}


void zfx2_device::device_post_load()
{
	decode();
}


//-------------------------------------------------
//  host port
//-------------------------------------------------

void zfx2_device::cs_w(int state)
{
	if (bool(state) == bool(m_cs))
		return;

	m_cs = state ? 1 : 0;
	if (!m_cs)
	{
		m_bits = 0;
		m_count = 0;
		m_command = 0;
	}
	else if (m_command == COMMAND_PROGRAM)
	{
		decode();
	}
}

void zfx2_device::data_w(int state)
{
	m_din = state ? 1 : 0;
}

void zfx2_device::clk_w(int state)
{
	bool const rising = state && !m_clk;
	m_clk = state ? 1 : 0;
	if (!rising || m_cs)
		return;

	m_shift = (m_shift >> 1) | (m_din << 7);
	if (++m_bits == 8)
	{
		m_bits = 0;
		host_byte(m_shift);
	}
}

void zfx2_device::host_byte(u8 data)
{
	if (!m_count++)
	{
		m_command = data;
		if (data == COMMAND_PROGRAM)
		{
			m_stream->update();
			m_program_length = 0;
			m_steps.clear();
		}
		else if (data != COMMAND_COEF && data != COMMAND_COEF_BLOCK)
			logerror("unknown command %02x\n", data);
		return;
	}

	unsigned const index = m_count - 2;
	m_word = (m_word << 8) | data;

	switch (m_command)
	{
	case COMMAND_COEF:
		if ((index % 5) == 1)
		{
			m_address = data;
		}
		else if ((index % 5) == 4)
		{
			m_stream->update();
			m_coef[m_address] = util::sext(m_word, 24);
			LOG("coefficient %02x = %06x\n", m_address, m_word & 0xffffff);
		}
		break;

	case COMMAND_COEF_BLOCK:
		if ((index % 3) == 2)
		{
			m_stream->update();
			m_coef[(index / 3) & 0xff] = util::sext(m_word, 24);
		}
		break;

	case COMMAND_PROGRAM:
		if (index < HEADER_SIZE)
		{
			m_header[index] = data;
		}
		else if (((index - HEADER_SIZE) & 3) == 3)
		{
			if (m_program_length < PROGRAM_SIZE)
				m_program[m_program_length++] = m_word;
			else
				logerror("program is too long\n");
		}
		break;
	}
}


//-------------------------------------------------
//  decode - translate the program. It has no
//  branches, so all pointers are known here.
//-------------------------------------------------

void zfx2_device::decode()
{
	m_steps.clear();

	u8 pointer[2] = { 0, 0 };
	u8 change = 0;
	u8 fetched = 0;
	u8 shift = 0;
	int a_changed = -2, b_changed = -2;

	for (int pc = 0; pc < m_program_length; pc++)
	{
		u32 const word = m_program[pc];
		u8 const calc = word >> 24;
		u8 const side = word >> 16;
		u8 const mode = word >> 8;
		u8 const address = bitswap<8>(u8(word), 0, 4, 5, 1, 3, 6, 2, 7);

		// results of the instruction just before this one aren't ready yet
		bool const old_a = a_changed == (pc - 1);
		bool const old_b = b_changed == (pc - 1);

		auto const unknown =
				[this, pc, word] ()
				{
					logerror("unknown instruction %03x: %08x\n", pc, word);
				};
		auto const add =
				[this, shift] (op what, u8 reg, u8 coef = 0, bool old = false)
				{
					m_steps.push_back(step{ what, reg, coef, shift, old });
				};
		auto const store_result =
				[&add, mode, address, old_a, old_b] ()
				{
					if ((mode & 0x21) == 0x21)
						add(op::STORE_A_COEF, 0, address, old_a);
					else if (BIT(mode, 4))
						add(op::STORE_B, address, 0, old_b);
					else
						add(op::STORE_A, address, 0, old_a);
				};

		if (calc == 0x7d) // end
			break;

		if (calc == 0x33) // start
			continue;

		if (calc == 0x91)
		{
			switch (side)
			{
			case 0x00: break; // 40, not known
			case 0x08: fetched = address; break;
			case 0x20: pointer[0] = address; break;
			case 0x28: pointer[1] = address; break;
			case 0x2a: change = address; break;
			default: unknown(); break;
			}
			continue;
		}

		if (calc == 0xaa)
		{
			if (BIT(side, 4))
			{
				if (BIT(side, 2))
					store_result();
				add(op::WRITE, address, address);
			}
			else
			{
				if (BIT(side, 5))
					add(op::FETCHED, fetched++);
				add(op::FETCH, 0, address);
			}
			continue;
		}

		// side operation
		switch (side)
		{
		case 0x00:
		case 0x01:
		case 0x10:
		case 0xa8:
			break;
		case 0x04:
		case 0x14:
			store_result();
			break;
		case 0x0a:
			add(op::OUTPUT, BIT(mode, 0), 0, old_a);
			break;
		case 0x20:
			add(op::FETCHED, fetched++);
			break;
		case 0x48:
		case 0xc8:
			add(op::INPUT, address, (BIT(side, 7) << 1) | BIT(~mode, 0));
			break;
		case 0x80:
			if ((mode & 0x21) == 0x21)
				add(op::STORE_ALU_COEF, 0, address);
			else
				add(op::STORE_ALU, address);
			break;
		case 0x84:
			add(op::STORE_LOW_COEF, 0, address, old_a);
			break;
		case 0x68: // these two are at the start of the program, not known
		case 0xe4:
			break;
		default:
			unknown();
			break;
		}

		// calculation
		bool a_changes = false;
		switch (calc)
		{
		case 0x00:
			break;
		case 0x14:
		case 0x78:
			{
				u8 &coef = pointer[BIT(mode, 3)];
				add((calc == 0x14) ? op::MPY : (side == 0x01) ? op::MSU : op::MAC, address, coef);
				coef += BIT(mode, 2);
				a_changes = true;
			}
			break;
		case 0x3a:
			add(op::LOAD_A, address);
			a_changes = true;
			break;
		case 0x10:
			add(op::MPY_ALU, 0, address);
			a_changes = true;
			break;
		case 0x12:
			add(op::MAC_ALU, 0, BIT(mode, 7) ? pointer[1] : address);
			if (BIT(mode, 7) && BIT(word, 0))
				pointer[1] += change;
			a_changes = true;
			break;
		case 0x50:
			add(op::MPYU_ALU, 0, address);
			a_changes = true;
			break;
		case 0x02: add(op::LOAD_ALU, address); break;
		case 0x24: add(op::ADD_ALU_COEF, 0, address); break;
		case 0x44: add(op::ABS_ALU, 0); break;
		case 0x60: add(op::RSUB_ALU, address); break;
		case 0x82: add(op::LOAD_ALU_COEF, 0, address); break;
		case 0xa0: add(op::ADD_ALU_A, address, 0, old_a); break;
		case 0xc2: add(op::INC_ALU, 0); break;
		default:
			unknown();
			break;
		}

		if (a_changes)
		{
			a_changed = pc;
			if (side == 0x10 || side == 0x14)
			{
				add(op::HOLD, 0);
				b_changed = pc;
			}
		}

		if (side == 0xa8)
			shift = BIT(mode, 4) ? 2 : 0;
	}

	LOGMASKED(LOG_PROGRAM, "program of %d instructions, %d steps\n", m_program_length, m_steps.size());
}


//-------------------------------------------------
//  sound_stream_update - run the program once
//  for each sample
//-------------------------------------------------

void zfx2_device::sound_stream_update(sound_stream &stream)
{
	for (int sample = 0; sample < stream.samples(); sample++)
	{
		s32 out[2] = { 0, 0 };

		s64 a = 0, a_old = 0; // products, with 46 fractional bits
		s64 b = 0, b_old = 0;
		s32 alu = 0;
		s32 word = 0;

		auto const data = [this] (u8 address) -> s32 & { return m_data[(address + m_base) & 0xff]; };
		auto const delay = [this] (s32 address) -> s32 & { return m_delay[(address + m_base) & (DELAY_SIZE - 1)]; };
		auto const result = [] (s64 value, u8 shift) { return saturate((value << shift) >> 23); };
		auto const set_a = [&a, &a_old] (s64 value) { a_old = a; a = value; };

		for (step const &s : m_steps)
		{
			switch (s.what)
			{
			case op::STORE_A:        data(s.reg) = result(s.old ? a_old : a, s.shift); break;
			case op::STORE_B:        data(s.reg) = result(s.old ? b_old : b, s.shift); break;
			case op::STORE_A_COEF:   m_coef[s.coef] = result(s.old ? a_old : a, s.shift); break;
			case op::STORE_LOW_COEF: m_coef[s.coef] = util::sext(((s.old ? a_old : a) & 0x7fffff) << 1, 24); break;
			case op::STORE_ALU:      data(s.reg) = saturate(alu); break;
			case op::STORE_ALU_COEF: m_coef[s.coef] = util::sext(alu, 24); break;
			case op::INPUT:          data(s.reg) = saturate(s64(stream.get(s.coef, sample) * double(FULL_SCALE))); break;
			case op::OUTPUT:         out[s.reg] = result(s.old ? a_old : a, s.shift); break;
			case op::FETCHED:        data(s.reg) = word; break;
			case op::FETCH:          word = delay(m_coef[s.coef]); break;
			case op::WRITE:          delay(m_coef[s.coef]) = data(s.reg); break;

			case op::MPY:            set_a(s64(data(s.reg)) * m_coef[s.coef]); break;
			case op::MAC:            set_a(a + s64(data(s.reg)) * m_coef[s.coef]); break;
			case op::MSU:            set_a(a - s64(data(s.reg)) * m_coef[s.coef]); break;
			case op::LOAD_A:         set_a(s64(data(s.reg)) << 23); break;
			case op::MPY_ALU:        set_a(s64(alu) * m_coef[s.coef]); break;
			case op::MAC_ALU:        set_a(a + s64(alu) * m_coef[s.coef]); break;
			case op::MPYU_ALU:       set_a((s64(alu) * (m_coef[s.coef] & 0xffffff)) >> 1); break;
			case op::HOLD:           b_old = b; b = a; break;

			case op::LOAD_ALU:       alu = data(s.reg); break;
			case op::LOAD_ALU_COEF:  alu = m_coef[s.coef]; break;
			case op::ADD_ALU_COEF:   alu = util::sext(alu + m_coef[s.coef], 24); break; // the chorus counts on the wrap-around
			case op::ADD_ALU_A:      alu = data(s.reg) + result(s.old ? a_old : a, s.shift); break;
			case op::RSUB_ALU:       alu = data(s.reg) - alu; break;
			case op::ABS_ALU:        alu = saturate(std::abs(alu)); break;
			case op::INC_ALU:        alu++; break;
			}
		}

		for (int channel = 0; channel < 2; channel++)
			stream.put(channel, sample, sound_stream::sample_t(out[channel]) / FULL_SCALE);

		// data and delay memory move on by one
		m_base--;
	}
}
