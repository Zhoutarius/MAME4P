// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    Zoom ZFX-2 effects processor

***************************************************************************/
#ifndef MAME_SOUND_ZFX2_H
#define MAME_SOUND_ZFX2_H

#pragma once

#include <vector>

class zfx2_device : public device_t, public device_sound_interface
{
public:
	// most of the instruction set, rounding and timing aren't known
	static constexpr feature_type imperfect_features() { return feature::SOUND; }

	// inputs 0 to 3 are outputs 0 to 3 of the ZSG-2: reverb send, chorus send, left, right
	// outputs: left, right
	zfx2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// serial host port
	void cs_w(int state);    // low during a transfer
	void clk_w(int state);   // data is taken at the rising edge
	void data_w(int state);  // lowest bit first
	int busy_r() { return 0; }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;

	virtual void sound_stream_update(sound_stream &stream) override;

private:
	static constexpr unsigned PROGRAM_SIZE = 0x200;
	static constexpr unsigned HEADER_SIZE = 12;
	static constexpr unsigned DELAY_SIZE = 0x10000;

	enum : u8
	{
		COMMAND_COEF = 0x03,
		COMMAND_COEF_BLOCK = 0x05,
		COMMAND_PROGRAM = 0x0c
	};

	enum class op : u8
	{
		// done on the side, before the calculation of the same instruction
		STORE_A,        // data = A
		STORE_B,        // data = B
		STORE_A_COEF,   // coefficient = A
		STORE_LOW_COEF, // coefficient = low half of A
		STORE_ALU,      // data = ALU
		STORE_ALU_COEF, // coefficient = ALU
		INPUT,          // data = input
		OUTPUT,         // output = A
		FETCHED,        // data = last word fetched from the delay memory
		FETCH,
		WRITE,          // delay memory = data

		// calculations
		MPY,            // A = data * coefficient
		MAC,            // A += data * coefficient
		MSU,            // A -= data * coefficient
		LOAD_A,         // A = data
		MPY_ALU,        // A = coefficient * ALU
		MAC_ALU,        // A += coefficient * ALU
		MPYU_ALU,       // A = unsigned coefficient * ALU
		HOLD,           // B = A
		LOAD_ALU,       // ALU = data
		LOAD_ALU_COEF,  // ALU = coefficient
		ADD_ALU_COEF,   // ALU += coefficient
		ADD_ALU_A,      // ALU = data + A
		RSUB_ALU,       // ALU = data - ALU
		ABS_ALU,
		INC_ALU
	};

	struct step
	{
		op what;
		u8 reg = 0;      // data address, input or output
		u8 coef = 0;     // coefficient address
		u8 shift = 0;    // scaling of A or B
		bool old = false; // use A or B from before its last change
	};

	void decode();
	void host_byte(u8 data);

	sound_stream *m_stream;

	// program
	u8 m_header[HEADER_SIZE];
	u32 m_program[PROGRAM_SIZE];
	u32 m_program_length;
	std::vector<step> m_steps;

	// memories
	s32 m_coef[0x100];
	s32 m_data[0x100];
	std::unique_ptr<s32[]> m_delay;
	u16 m_base;

	// host port
	u8 m_cs, m_clk, m_din;
	u8 m_shift, m_bits;
	u8 m_command;
	u32 m_count;
	u8 m_address;
	u32 m_word;
};

DECLARE_DEVICE_TYPE(ZFX2, zfx2_device)

#endif // MAME_SOUND_ZFX2_H
