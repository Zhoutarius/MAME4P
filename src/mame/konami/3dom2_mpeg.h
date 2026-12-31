// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    3DO M2 BDA MPEG Video Decoder

***************************************************************************/
#ifndef MAME_KONAMI_3DOM2_MPEG_H
#define MAME_KONAMI_3DOM2_MPEG_H

#pragma once

#include <array>
#include <memory>

/***************************************************************************
    FORWARD DECLARATIONS
***************************************************************************/

class m2_bda_device;

/***************************************************************************
    MPEG DEVICE
***************************************************************************/

class m2_mpeg_device : public device_t
{
public:
	m2_mpeg_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	// Static configuration helpers
	auto int_handler() { return m_int_handler.bind(); }

	uint32_t read(offs_t offset);
	void write(offs_t offset, uint32_t data);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	class bit_reader;

	// Register offsets.  Only what the MPEG driver of Battle Tryst does with them is known.
	enum reg_offs : uint32_t
	{
		MPEG_ID             = 0x000,    // 0 selects one matrix entry per register, see MPEG_INTRA_MATRIX
		MPEG_CONTROL        = 0x004,
		MPEG_INT_ENABLE     = 0x008,
		MPEG_INT_STATUS     = 0x00c,    // write 1 to clear
		MPEG_DMA_ADDR       = 0x010,    // bitstream buffer being read
		MPEG_DMA_COUNT      = 0x014,
		MPEG_DMA_NEXT_ADDR  = 0x018,    // bitstream buffer to read after that
		MPEG_DMA_NEXT_COUNT = 0x01c,
		MPEG_FIFO_COUNT     = 0x020,    // bytes read but not parsed
		MPEG_PICTURE        = 0x024,    // picture type and motion vector ranges
		MPEG_BITSTREAM      = 0x028,    // the next 16 bits to parse
		MPEG_SIZE           = 0x02c,    // in macroblocks
		MPEG_FORWARD_REF    = 0x030,
		MPEG_DECODE_DEST    = 0x034,
		MPEG_OUT_FORMAT     = 0x038,
		MPEG_OUT_SOURCE     = 0x03c,
		MPEG_OUT_WINDOW     = 0x040,    // in macroblocks, inclusive
		MPEG_OUT_ADDR       = 0x044,
		MPEG_OUT_DITHER0    = 0x048,
		MPEG_OUT_DITHER1    = 0x04c,
		MPEG_OUT_SIZE       = 0x050,    // same as MPEG_SIZE
		MPEG_BACKWARD_REF   = 0x054,
		MPEG_PARSER         = 0x05c,    // where and why parsing stopped
		MPEG_OUT_ALPHA      = 0x060,
		MPEG_INTRA_MATRIX   = 0x200,    // 64 entries, in zigzag order
		MPEG_INTER_MATRIX   = 0x300
	};

	enum : uint32_t
	{
		CONTROL_ENABLE      = 1U << 0,
		CONTROL_SKIP_BYTE   = 1U << 4,

		INT_DMA_DONE        = 1U << 0,  // the bitstream buffer has been used up
		INT_OUTPUT_DONE     = 1U << 4,
		INT_PICTURE_DONE    = 1U << 5,
		INT_MASK            = 0x7f,

		DEST_STRIP_BUFFER   = 1U << 2,  // decode into a small ring buffer, see frame_row_addr()

		FORMAT_YUV          = 0,
		FORMAT_RGB          = 1U << 12,
		FORMAT_16BPP        = 1U << 20
	};

	enum picture_type : uint32_t
	{
		PICTURE_I           = 1,
		PICTURE_P           = 2,
		PICTURE_B           = 3,
		PICTURE_D           = 4
	};

	enum macroblock_flags : uint8_t
	{
		MB_INTRA            = 1U << 0,
		MB_PATTERN          = 1U << 1,
		MB_BACKWARD         = 1U << 2,
		MB_FORWARD          = 1U << 3,
		MB_QUANT            = 1U << 4
	};

	enum unit_state : uint8_t
	{
		STATE_STOPPED,
		STATE_READING,
		STATE_ENDING,       // seen the start code that ends the picture, but not the two bytes that follow it
		STATE_DECODING,
		STATE_DONE
	};

	struct motion_vector
	{
		int32_t     x = 0;
		int32_t     y = 0;
	};

	// Everything that starts afresh with each slice
	struct slice_state
	{
		uint32_t        type = 0;
		uint32_t        quant = 0;
		int32_t         dc[3] = { };
		motion_vector   forward;        // in half pixels, or in whole ones for full_pel
		motion_vector   backward;
		uint8_t         mb_flags = 0;   // of the last macroblock
	};

	using macroblock = std::array<uint8_t, 6 * 64>; // Y in 16 rows of 16, then Cb and Cr in 8 rows of 8

	static constexpr uint32_t DATA_SIZE = 0x20000;          // much more than a picture of the game's movies can have

	// TODO: Guesses, it isn't known how fast the real unit is
	static constexpr uint32_t CLOCKS_PER_BYTE = 4;
	static constexpr uint32_t CLOCKS_PER_MACROBLOCK = 800;

	uint32_t &reg(uint32_t offset) { return m_regs[offset / 4]; }

	uint32_t mb_width() { return reg(MPEG_SIZE) & 0xff; }
	uint32_t mb_height() { return (reg(MPEG_SIZE) >> 8) & 0xff; }

	void stop();
	void update_interrupts();

	// Bitstream input
	void start_dma();
	TIMER_CALLBACK_MEMBER(next_step);
	void read_buffer();

	// Decoding
	void decode_picture();
	uint32_t decode_slice(uint8_t code, const uint8_t *data, uint32_t size);
	static bool read_motion_vector(bit_reader &bits, motion_vector &vector, uint32_t range);
	bool read_block(bit_reader &bits, slice_state &slice, uint32_t component, bool intra, int32_t (&coeffs)[64]);
	static void inverse_dct(int32_t (&block)[64]);
	void predict(macroblock &mb, const slice_state &slice, uint32_t mbx, uint32_t mby);
	void fetch_prediction(macroblock &mb, uint32_t frame, motion_vector vector, uint32_t mbx, uint32_t mby);
	void fetch_plane(uint8_t *dest, uint32_t size, uint32_t frame, uint32_t plane, int32_t x, int32_t y);
	void store_macroblock(const macroblock &mb, uint32_t mbx, uint32_t mby);

	// Frame buffers and output
	uint32_t frame_row_addr(uint32_t reg_offs, uint32_t mby);
	void output_row(uint32_t mby);

	// Memory access
	void read_ram(uint32_t addr, uint8_t *dest, uint32_t count);
	void write_ram64(uint32_t addr, uint64_t data);

	m2_bda_device *             m_bda;
	devcb_write_line            m_int_handler;

	uint32_t                    m_regs[0x400 / 4];

	emu_timer *                 m_timer;
	uint8_t                     m_state;

	std::unique_ptr<uint8_t []> m_data;             // the slices of the picture
	uint32_t                    m_data_size;
	uint32_t                    m_last_bytes;       // the last four bytes, to recognise start codes
	uint8_t                     m_tail[2];          // the bytes after the start code that ended the picture
	uint8_t                     m_tail_size;
	uint8_t                     m_tail_pos;

	uint32_t                    m_strip_row;        // row of macroblocks in the strip buffer, only used while decoding
};

// device type definition
DECLARE_DEVICE_TYPE(M2_MPEG, m2_mpeg_device)

#endif // MAME_KONAMI_3DOM2_MPEG_H
