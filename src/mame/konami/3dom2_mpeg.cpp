// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    3DO M2 BDA MPEG Video Decoder

    Decodes the pictures of an MPEG-1 video stream (ISO/IEC 11172-2) from
    their first slice on. Software parses the headers, sets up the registers
    for every picture, and passes the slices on in buffers.

    What the registers do was worked out from the MPEG driver on the disc of
    Battle Tryst, the only known game that uses the unit.

    - While an I or P picture is being decoded, the unit converts the
      reference picture before it to RGB, since that one is due to be shown.
      B pictures are converted as they are decoded, from a strip buffer that
      holds two rows of macroblocks.

    - The emulated unit first collects all the data of a picture, and then
      does everything at once when decoding would be finished. The game draws
      from one and the same output buffer all the time, even while the next
      picture goes there, so this way it always finds a complete one.

    - Decoding ends at the first start code that isn't a slice. Software then
      wants to have back what was read too much: the value of the start code
      from MPEG_PARSER, and what follows it from MPEG_BITSTREAM, byte by byte.
      It counts on two bytes at least, and more if the parser hasn't used up
      its FIFO. Here it always has.

    TODO:
    - The game only uses RGB output with 32 bits per pixel. YUV and 16 bits
      follow the setup code of the driver, but are untested. Scaling from 352
      to 320 or 384 pixels (bits 16 to 18 of MPEG_OUT_FORMAT) is missing.
    - It isn't known how chroma is scaled up, how long decoding takes, and how
      reference pictures are laid out in memory. Software can't see the last.
    - Interrupts 1, 2, 3 and 6 are never raised. The driver gives up on a
      picture after 2, and takes 6 for the end of one. Invalid data is skipped
      up to the next slice.

***************************************************************************/

#include "emu.h"
#include "3dom2.h"

#include "endianness.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <string_view>

#define LOG_REGS    (1U << 1)
#define LOG_PICTURE (1U << 2)

#define VERBOSE     (0)
#include "logmacro.h"


// Device type definition
DEFINE_DEVICE_TYPE(M2_MPEG, m2_mpeg_device, "m2mpeg", "3DO MPEG Decoder")


//**************************************************************************
//  VARIABLE LENGTH CODES
//**************************************************************************

namespace {

struct vlc_code
{
	std::string_view    code;
	int16_t             value;
};

struct vlc_entry
{
	int16_t             value = 0;
	uint8_t             length = 0; // 0 if there is no such code
};

//-------------------------------------------------
//  make_vlc_table - make a table with the code
//  that each value of the next bits starts with.
//  Codes that are too long for it are left out.
//
//  With LeadingZeros, the table is for the bits
//  that follow so many zeros, and only has the
//  codes that start with them.
//-------------------------------------------------

template <unsigned Bits, unsigned LeadingZeros = 0, size_t N>
consteval std::array<vlc_entry, 1U << Bits> make_vlc_table(const vlc_code (&codes)[N])
{
	std::array<vlc_entry, 1U << Bits> table{ };

	for (const vlc_code &source : codes)
	{
		const unsigned length = source.code.size();
		if (length > Bits + LeadingZeros || source.code.find('1') < LeadingZeros)
			continue;

		uint32_t code = 0;
		for (const char bit : source.code)
			code = (code << 1) | (bit - '0');

		const unsigned unused = Bits + LeadingZeros - length;
		for (uint32_t i = 0; i < (1U << unused); i++)
		{
			vlc_entry &entry = table[(code << unused) | i];
			if (entry.length != 0)
				throw "Two codes start with the same bits";
			entry.value = source.value;
			entry.length = length;
		}
	}
	return table;
}

// Macroblock address increment (table B.1)
constexpr int16_t INCREMENT_STUFFING = -1;
constexpr int16_t INCREMENT_ESCAPE = -2;

constexpr vlc_code s_increment_codes[] =
{
	{ "1",            1 }, { "011",          2 }, { "010",          3 }, { "0011",         4 },
	{ "0010",         5 }, { "00011",        6 }, { "00010",        7 }, { "0000111",      8 },
	{ "0000110",      9 }, { "00001011",    10 }, { "00001010",    11 }, { "00001001",    12 },
	{ "00001000",    13 }, { "00000111",    14 }, { "00000110",    15 }, { "0000010111",  16 },
	{ "0000010110",  17 }, { "0000010101",  18 }, { "0000010100",  19 }, { "0000010011",  20 },
	{ "0000010010",  21 }, { "00000100011", 22 }, { "00000100010", 23 }, { "00000100001", 24 },
	{ "00000100000", 25 }, { "00000011111", 26 }, { "00000011110", 27 }, { "00000011101", 28 },
	{ "00000011100", 29 }, { "00000011011", 30 }, { "00000011010", 31 }, { "00000011001", 32 },
	{ "00000011000", 33 }, { "00000001111", INCREMENT_STUFFING }, { "00000001000", INCREMENT_ESCAPE }
};

// Coded block pattern (table B.3)
constexpr vlc_code s_pattern_codes[] =
{
	{ "111",       60 }, { "1101",       4 }, { "1100",       8 }, { "1011",      16 },
	{ "1010",      32 }, { "10011",     12 }, { "10010",     48 }, { "10001",     20 },
	{ "10000",     40 }, { "01111",     28 }, { "01110",     44 }, { "01101",     52 },
	{ "01100",     56 }, { "01011",      1 }, { "01010",     61 }, { "01001",      2 },
	{ "01000",     62 }, { "001111",    24 }, { "001110",    36 }, { "001101",     3 },
	{ "001100",    63 }, { "0010111",    5 }, { "0010110",    9 }, { "0010101",   17 },
	{ "0010100",   33 }, { "0010011",    6 }, { "0010010",   10 }, { "0010001",   18 },
	{ "0010000",   34 }, { "00011111",   7 }, { "00011110",  11 }, { "00011101",  19 },
	{ "00011100",  35 }, { "00011011",  13 }, { "00011010",  49 }, { "00011001",  21 },
	{ "00011000",  41 }, { "00010111",  14 }, { "00010110",  50 }, { "00010101",  22 },
	{ "00010100",  42 }, { "00010011",  15 }, { "00010010",  51 }, { "00010001",  23 },
	{ "00010000",  43 }, { "00001111",  25 }, { "00001110",  37 }, { "00001101",  26 },
	{ "00001100",  38 }, { "00001011",  29 }, { "00001010",  45 }, { "00001001",  53 },
	{ "00001000",  57 }, { "00000111",  30 }, { "00000110",  46 }, { "00000101",  54 },
	{ "00000100",  58 }, { "000000111", 31 }, { "000000110", 47 }, { "000000101", 55 },
	{ "000000100", 59 }, { "000000011", 27 }, { "000000010", 39 }
};

// Motion vector codes without their sign (table B.4)
constexpr vlc_code s_motion_codes[] =
{
	{ "1",           0 }, { "01",          1 }, { "001",         2 }, { "0001",        3 },
	{ "000011",      4 }, { "0000101",     5 }, { "0000100",     6 }, { "0000011",     7 },
	{ "000001011",   8 }, { "000001010",   9 }, { "000001001",  10 }, { "0000010001", 11 },
	{ "0000010000", 12 }, { "0000001111", 13 }, { "0000001110", 14 }, { "0000001101", 15 },
	{ "0000001100", 16 }
};

// Sizes of DC differences (table B.5)
constexpr vlc_code s_luma_dc_codes[] =
{
	{ "100", 0 }, { "00", 1 }, { "01", 2 }, { "101", 3 }, { "110", 4 }, { "1110", 5 }, { "11110", 6 }, { "111110", 7 }, { "1111110", 8 }
};

constexpr vlc_code s_chroma_dc_codes[] =
{
	{ "00", 0 }, { "01", 1 }, { "10", 2 }, { "110", 3 }, { "1110", 4 }, { "11110", 5 }, { "111110", 6 }, { "1111110", 7 }, { "11111110", 8 }
};

// Runs and levels without their sign (table B.5c). The first code of a block that isn't intra coded is
// different: it can't be an end of block, so run 0 with level 1 is just "1".
constexpr int16_t run_level(int run, int level) { return (run << 8) | level; }
constexpr int16_t COEFF_END = -1;
constexpr int16_t COEFF_ESCAPE = -2;

constexpr vlc_code s_coeff_codes[] =
{
	{ "10",               COEFF_END },
	{ "000001",           COEFF_ESCAPE },
	{ "11",               run_level( 0,  1) }, { "011",              run_level( 1,  1) },
	{ "0100",             run_level( 0,  2) }, { "0101",             run_level( 2,  1) },
	{ "00101",            run_level( 0,  3) }, { "00111",            run_level( 3,  1) },
	{ "00110",            run_level( 4,  1) }, { "000110",           run_level( 1,  2) },
	{ "000111",           run_level( 5,  1) }, { "000101",           run_level( 6,  1) },
	{ "000100",           run_level( 7,  1) }, { "0000110",          run_level( 0,  4) },
	{ "0000100",          run_level( 2,  2) }, { "0000111",          run_level( 8,  1) },
	{ "0000101",          run_level( 9,  1) }, { "00100110",         run_level( 0,  5) },
	{ "00100001",         run_level( 0,  6) }, { "00100101",         run_level( 1,  3) },
	{ "00100100",         run_level( 3,  2) }, { "00100111",         run_level(10,  1) },
	{ "00100011",         run_level(11,  1) }, { "00100010",         run_level(12,  1) },
	{ "00100000",         run_level(13,  1) }, { "0000001010",       run_level( 0,  7) },
	{ "0000001100",       run_level( 1,  4) }, { "0000001011",       run_level( 2,  3) },
	{ "0000001111",       run_level( 4,  2) }, { "0000001001",       run_level( 5,  2) },
	{ "0000001110",       run_level(14,  1) }, { "0000001101",       run_level(15,  1) },
	{ "0000001000",       run_level(16,  1) }, { "000000011101",     run_level( 0,  8) },
	{ "000000011000",     run_level( 0,  9) }, { "000000010011",     run_level( 0, 10) },
	{ "000000010000",     run_level( 0, 11) }, { "000000011011",     run_level( 1,  5) },
	{ "000000010100",     run_level( 2,  4) }, { "000000011100",     run_level( 3,  3) },
	{ "000000010010",     run_level( 4,  3) }, { "000000011110",     run_level( 6,  2) },
	{ "000000010101",     run_level( 7,  2) }, { "000000010001",     run_level( 8,  2) },
	{ "000000011111",     run_level(17,  1) }, { "000000011010",     run_level(18,  1) },
	{ "000000011001",     run_level(19,  1) }, { "000000010111",     run_level(20,  1) },
	{ "000000010110",     run_level(21,  1) }, { "0000000011010",    run_level( 0, 12) },
	{ "0000000011001",    run_level( 0, 13) }, { "0000000011000",    run_level( 0, 14) },
	{ "0000000010111",    run_level( 0, 15) }, { "0000000010110",    run_level( 1,  6) },
	{ "0000000010101",    run_level( 1,  7) }, { "0000000010100",    run_level( 2,  5) },
	{ "0000000010011",    run_level( 3,  4) }, { "0000000010010",    run_level( 5,  3) },
	{ "0000000010001",    run_level( 9,  2) }, { "0000000010000",    run_level(10,  2) },
	{ "0000000011111",    run_level(22,  1) }, { "0000000011110",    run_level(23,  1) },
	{ "0000000011101",    run_level(24,  1) }, { "0000000011100",    run_level(25,  1) },
	{ "0000000011011",    run_level(26,  1) }, { "00000000011111",   run_level( 0, 16) },
	{ "00000000011110",   run_level( 0, 17) }, { "00000000011101",   run_level( 0, 18) },
	{ "00000000011100",   run_level( 0, 19) }, { "00000000011011",   run_level( 0, 20) },
	{ "00000000011010",   run_level( 0, 21) }, { "00000000011001",   run_level( 0, 22) },
	{ "00000000011000",   run_level( 0, 23) }, { "00000000010111",   run_level( 0, 24) },
	{ "00000000010110",   run_level( 0, 25) }, { "00000000010101",   run_level( 0, 26) },
	{ "00000000010100",   run_level( 0, 27) }, { "00000000010011",   run_level( 0, 28) },
	{ "00000000010010",   run_level( 0, 29) }, { "00000000010001",   run_level( 0, 30) },
	{ "00000000010000",   run_level( 0, 31) }, { "000000000011000",  run_level( 0, 32) },
	{ "000000000010111",  run_level( 0, 33) }, { "000000000010110",  run_level( 0, 34) },
	{ "000000000010101",  run_level( 0, 35) }, { "000000000010100",  run_level( 0, 36) },
	{ "000000000010011",  run_level( 0, 37) }, { "000000000010010",  run_level( 0, 38) },
	{ "000000000010001",  run_level( 0, 39) }, { "000000000010000",  run_level( 0, 40) },
	{ "000000000011111",  run_level( 1,  8) }, { "000000000011110",  run_level( 1,  9) },
	{ "000000000011101",  run_level( 1, 10) }, { "000000000011100",  run_level( 1, 11) },
	{ "000000000011011",  run_level( 1, 12) }, { "000000000011010",  run_level( 1, 13) },
	{ "000000000011001",  run_level( 1, 14) }, { "0000000000010011", run_level( 1, 15) },
	{ "0000000000010010", run_level( 1, 16) }, { "0000000000010001", run_level( 1, 17) },
	{ "0000000000010000", run_level( 1, 18) }, { "0000000000010100", run_level( 6,  3) },
	{ "0000000000011010", run_level(11,  2) }, { "0000000000011001", run_level(12,  2) },
	{ "0000000000011000", run_level(13,  2) }, { "0000000000010111", run_level(14,  2) },
	{ "0000000000010110", run_level(15,  2) }, { "0000000000010101", run_level(16,  2) },
	{ "0000000000011111", run_level(27,  1) }, { "0000000000011110", run_level(28,  1) },
	{ "0000000000011101", run_level(29,  1) }, { "0000000000011100", run_level(30,  1) },
	{ "0000000000011011", run_level(31,  1) }
};

constexpr auto s_increment_table = make_vlc_table<11>(s_increment_codes);
constexpr auto s_pattern_table = make_vlc_table<9>(s_pattern_codes);
constexpr auto s_motion_table = make_vlc_table<10>(s_motion_codes);
constexpr auto s_luma_dc_table = make_vlc_table<7>(s_luma_dc_codes);
constexpr auto s_chroma_dc_table = make_vlc_table<8>(s_chroma_dc_codes);
constexpr auto s_coeff_table = make_vlc_table<8>(s_coeff_codes);            // all codes that start with fewer than six zeros
constexpr auto s_coeff_long_table = make_vlc_table<10, 6>(s_coeff_codes);   // and the others

// Where the coefficients go, which are sent in zigzag order
constexpr uint8_t s_zigzag[64] =
{
	 0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
	12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

constexpr uint32_t START_CODE_PREFIX = 0x000001;

constexpr bool is_slice(uint8_t start_code)
{
	return start_code >= 0x01 && start_code <= 0xaf;
}

inline uint8_t clip_pixel(int32_t value)
{
	return std::clamp(value, 0, 255);
}

} // anonymous namespace


//-------------------------------------------------
//  bit_reader - reads the bits of a slice. The
//  start code that follows the slice must be there
//  too, since up to three bytes of it can be read.
//-------------------------------------------------

class m2_mpeg_device::bit_reader
{
public:
	bit_reader(const uint8_t *data, uint32_t size) : m_data(data), m_size(size) { }

	// Up to 25 bits; zeros after the end
	uint32_t peek(unsigned count) const
	{
		const uint32_t byte = m_pos >> 3;
		if (byte >= m_size)
			return 0;

		const uint8_t *const data = &m_data[byte];
		const uint32_t word = (uint32_t(data[0]) << 24) | (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
		return (word << (m_pos & 7)) >> (32 - count);
	}

	void skip(unsigned count)
	{
		m_pos += count;
	}

	uint32_t get(unsigned count)
	{
		const uint32_t result = peek(count);
		skip(count);
		return result;
	}

	// Returns false if there is no code for the next bits
	template <size_t N>
	bool get_code(const std::array<vlc_entry, N> &table, int32_t &value)
	{
		const vlc_entry &entry = table[peek(std::countr_zero(N))];
		value = entry.value;
		skip(entry.length);
		return entry.length != 0;
	}

private:
	const uint8_t * m_data;
	uint32_t        m_size;
	uint32_t        m_pos = 0;
};


//**************************************************************************
//  MPEG DEVICE
//**************************************************************************

//-------------------------------------------------
//  m2_mpeg_device - constructor
//-------------------------------------------------

m2_mpeg_device::m2_mpeg_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, M2_MPEG, tag, owner, clock),
	m_bda(nullptr),
	m_int_handler(*this),
	m_timer(nullptr)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void m2_mpeg_device::device_start()
{
	// Find our parent
	m_bda = downcast<m2_bda_device *>(owner());

	m_timer = timer_alloc(FUNC(m2_mpeg_device::next_step), this);
	m_data = make_unique_clear<uint8_t []>(DATA_SIZE);

	std::fill(std::begin(m_regs), std::end(m_regs), 0);
	stop();

	// Register state for saving
	save_item(NAME(m_regs));
	save_item(NAME(m_state));
	save_pointer(NAME(m_data), DATA_SIZE);
	save_item(NAME(m_data_size));
	save_item(NAME(m_last_bytes));
	save_item(NAME(m_tail));
	save_item(NAME(m_tail_size));
	save_item(NAME(m_tail_pos));
}


//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void m2_mpeg_device::device_reset()
{
	std::fill(std::begin(m_regs), std::end(m_regs), 0);
	stop();
	update_interrupts();
}


//-------------------------------------------------
//  read
//-------------------------------------------------

uint32_t m2_mpeg_device::read(offs_t offset)
{
	const uint32_t byte_offs = offset * 4;
	uint32_t data = 0;

	if (byte_offs < sizeof(m_regs))
		data = reg(byte_offs);

	if (byte_offs == MPEG_BITSTREAM)
	{
		if (m_tail_pos < m_tail_size)
			data = m_tail[m_tail_pos] << 8;
		if (m_tail_pos + 1 < m_tail_size)
			data |= m_tail[m_tail_pos + 1];
	}

	if (!machine().side_effects_disabled())
		LOGMASKED(LOG_REGS, "%s: read %03x: %08x\n", machine().describe_context(), byte_offs, data);
	return data;
}


//-------------------------------------------------
//  write
//-------------------------------------------------

void m2_mpeg_device::write(offs_t offset, uint32_t data)
{
	const uint32_t byte_offs = offset * 4;

	LOGMASKED(LOG_REGS, "%s: write %03x: %08x\n", machine().describe_context(), byte_offs, data);

	if (byte_offs >= sizeof(m_regs))
		return;

	switch (byte_offs)
	{
		case MPEG_ID:
		case MPEG_FIFO_COUNT:
		case MPEG_BITSTREAM:
		case MPEG_PARSER:
			break;

		case MPEG_CONTROL:
			reg(MPEG_CONTROL) = data;
			if (!(data & CONTROL_ENABLE))
				stop();
			else if (m_state == STATE_STOPPED)
				m_state = STATE_READING;
			else if (m_state == STATE_DONE && (data & CONTROL_SKIP_BYTE) && m_tail_pos < m_tail_size)
				m_tail_pos++;
			break;

		case MPEG_INT_ENABLE:
			reg(MPEG_INT_ENABLE) = data & INT_MASK;
			update_interrupts();
			break;

		case MPEG_INT_STATUS:
			reg(MPEG_INT_STATUS) &= ~data;
			update_interrupts();
			break;

		case MPEG_DMA_NEXT_COUNT:
			reg(MPEG_DMA_NEXT_COUNT) = data & 0xffff;
			if (reg(MPEG_DMA_COUNT) == 0)
				start_dma();
			break;

		default:
			reg(byte_offs) = data;
			break;
	}
}


//-------------------------------------------------
//  stop - abandon the current picture
//-------------------------------------------------

void m2_mpeg_device::stop()
{
	m_timer->adjust(attotime::never);
	m_state = STATE_STOPPED;
	m_data_size = 0;
	m_last_bytes = ~uint32_t(0);
	m_tail[0] = m_tail[1] = 0;
	m_tail_size = 0;
	m_tail_pos = 0;
	reg(MPEG_DMA_COUNT) = 0;
	reg(MPEG_DMA_NEXT_COUNT) = 0;
	reg(MPEG_PARSER) = 0;
}


//-------------------------------------------------
//  update_interrupts
//-------------------------------------------------

void m2_mpeg_device::update_interrupts()
{
	m_int_handler((reg(MPEG_INT_STATUS) & reg(MPEG_INT_ENABLE)) ? ASSERT_LINE : CLEAR_LINE);
}


/***************************************************************************
    BITSTREAM INPUT
***************************************************************************/

//-------------------------------------------------
//  start_dma - go on to the next buffer, if there
//  is one
//-------------------------------------------------

void m2_mpeg_device::start_dma()
{
	if ((m_state != STATE_READING && m_state != STATE_ENDING) || reg(MPEG_DMA_NEXT_COUNT) == 0)
		return;

	reg(MPEG_DMA_ADDR) = reg(MPEG_DMA_NEXT_ADDR);
	reg(MPEG_DMA_COUNT) = reg(MPEG_DMA_NEXT_COUNT);
	reg(MPEG_DMA_NEXT_COUNT) = 0;
	m_timer->adjust(clocks_to_attotime(16 + uint64_t(reg(MPEG_DMA_COUNT)) * CLOCKS_PER_BYTE));
}


//-------------------------------------------------
//  next_step - a buffer has been read, or the
//  picture has been decoded
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(m2_mpeg_device::next_step)
{
	if (m_state == STATE_DECODING)
	{
		decode_picture();
		m_state = STATE_DONE;
		reg(MPEG_INT_STATUS) |= INT_PICTURE_DONE | INT_OUTPUT_DONE;
	}
	else
	{
		read_buffer();
		if (m_state == STATE_DECODING)
		{
			m_timer->adjust(clocks_to_attotime(uint64_t(mb_width() * mb_height()) * CLOCKS_PER_MACROBLOCK));
			return;
		}
		reg(MPEG_INT_STATUS) |= INT_DMA_DONE;
		start_dma();
	}
	update_interrupts();
}


//-------------------------------------------------
//  read_buffer - collect the slices from the
//  current buffer, and find the end of the picture
//-------------------------------------------------

void m2_mpeg_device::read_buffer()
{
	while (reg(MPEG_DMA_COUNT) != 0 && m_state != STATE_DECODING)
	{
		const uint8_t data = m_bda->read_bus8(reg(MPEG_DMA_ADDR));
		reg(MPEG_DMA_ADDR)++;
		reg(MPEG_DMA_COUNT)--;

		if (m_state == STATE_ENDING)
		{
			m_tail[m_tail_size++] = data;
			if (m_tail_size == std::size(m_tail))
				m_state = STATE_DECODING;
			continue;
		}

		if (m_data_size < DATA_SIZE)
			m_data[m_data_size++] = data;

		m_last_bytes = (m_last_bytes << 8) | data;
		if ((m_last_bytes >> 8) == START_CODE_PREFIX && !is_slice(data))
		{
			reg(MPEG_PARSER) = data << 8;
			m_state = STATE_ENDING;
		}
	}
}


/***************************************************************************
    DECODING
***************************************************************************/

//-------------------------------------------------
//  decode_picture - decode the slices that have
//  been collected, and convert the picture that is
//  due to be shown
//-------------------------------------------------

void m2_mpeg_device::decode_picture()
{
	uint32_t macroblocks = 0;
	uint32_t slice = 0; // where the data of the current slice starts
	uint32_t last_bytes = ~uint32_t(0);

	m_strip_row = 0;
	for (uint32_t pos = 0; pos < m_data_size; pos++)
	{
		last_bytes = (last_bytes << 8) | m_data[pos];
		if ((last_bytes >> 8) != START_CODE_PREFIX)
			continue;

		if (slice != 0)
			macroblocks += decode_slice(m_data[slice - 1], &m_data[slice], pos - 3 - slice);
		slice = is_slice(m_data[pos]) ? (pos + 1) : 0;
	}

	if (reg(MPEG_DECODE_DEST) & DEST_STRIP_BUFFER)
	{
		output_row(m_strip_row);
	}
	else
	{
		for (uint32_t mby = 0; mby < mb_height(); mby++)
			output_row(mby);
	}

	LOGMASKED(LOG_PICTURE, "%s: picture %08x, size %08x, %u macroblocks in %u bytes decoded to %08x, %08x shown at %08x\n",
			machine().time().as_string(6), reg(MPEG_PICTURE), reg(MPEG_SIZE), macroblocks, m_data_size, reg(MPEG_DECODE_DEST), reg(MPEG_OUT_SOURCE), reg(MPEG_OUT_ADDR));
}


//-------------------------------------------------
//  decode_slice - decode a slice, as far as it is
//  valid. Returns the number of macroblocks.
//-------------------------------------------------

uint32_t m2_mpeg_device::decode_slice(uint8_t code, const uint8_t *data, uint32_t size)
{
	// Macroblock types (table B.2)
	static constexpr vlc_code i_codes[] =
	{
		{ "1",      MB_INTRA },
		{ "01",     MB_INTRA | MB_QUANT }
	};
	static constexpr vlc_code p_codes[] =
	{
		{ "1",      MB_FORWARD | MB_PATTERN },
		{ "01",     MB_PATTERN },
		{ "001",    MB_FORWARD },
		{ "00011",  MB_INTRA },
		{ "00010",  MB_FORWARD | MB_PATTERN | MB_QUANT },
		{ "00001",  MB_PATTERN | MB_QUANT },
		{ "000001", MB_INTRA | MB_QUANT }
	};
	static constexpr vlc_code b_codes[] =
	{
		{ "10",     MB_FORWARD | MB_BACKWARD },
		{ "11",     MB_FORWARD | MB_BACKWARD | MB_PATTERN },
		{ "010",    MB_BACKWARD },
		{ "011",    MB_BACKWARD | MB_PATTERN },
		{ "0010",   MB_FORWARD },
		{ "0011",   MB_FORWARD | MB_PATTERN },
		{ "00011",  MB_INTRA },
		{ "00010",  MB_FORWARD | MB_BACKWARD | MB_PATTERN | MB_QUANT },
		{ "000011", MB_FORWARD | MB_PATTERN | MB_QUANT },
		{ "000010", MB_BACKWARD | MB_PATTERN | MB_QUANT },
		{ "000001", MB_INTRA | MB_QUANT }
	};
	static constexpr vlc_code d_codes[] =
	{
		{ "1",      MB_INTRA }
	};
	static constexpr std::array<vlc_entry, 64> type_tables[] = { make_vlc_table<6>(i_codes), make_vlc_table<6>(p_codes), make_vlc_table<6>(b_codes), make_vlc_table<6>(d_codes) };

	const uint32_t picture = reg(MPEG_PICTURE);
	const uint32_t width = mb_width();
	const uint32_t count = width * mb_height();
	uint32_t address = (code - 1) * width;
	uint32_t macroblocks = 0;

	bit_reader bits(data, size);
	slice_state slice;
	slice.type = picture & 7;
	if (slice.type < PICTURE_I || slice.type > PICTURE_D)
		return 0;

	auto const reset_dc = [&slice] () { std::fill(std::begin(slice.dc), std::end(slice.dc), 128 * 8); };
	reset_dc();

	slice.quant = bits.get(5);
	while (bits.get(1)) // extra_information_slice
		bits.skip(8);

	auto const store =
			[&] (macroblock &mb)
			{
				store_macroblock(mb, address % width, address / width);
				address++;
				macroblocks++;
			};

	bool first = true;
	while (bits.peek(23) != 0)
	{
		macroblock mb;
		int32_t value;

		// How far to go
		uint32_t increment = 0;
		do
		{
			if (!bits.get_code(s_increment_table, value))
				return macroblocks;
			if (value == INCREMENT_ESCAPE)
				increment += 33;
		} while (value < 0);
		increment += value;

		if (first)
		{
			address += increment - 1;
			first = false;
		}
		else
		{
			// Macroblocks that were left out are predicted from the same place, or in B pictures like the one before them
			for ( ; increment > 1; increment--)
			{
				if (address >= count || (slice.type != PICTURE_P && slice.type != PICTURE_B))
					return macroblocks;

				if (slice.type == PICTURE_P)
				{
					slice.mb_flags = MB_FORWARD;
					slice.forward = motion_vector();
				}
				reset_dc();
				predict(mb, slice, address % width, address / width);
				store(mb);
			}
		}
		if (address >= count)
			return macroblocks;

		// Macroblock header
		if (!bits.get_code(type_tables[slice.type - 1], value))
			return macroblocks;
		slice.mb_flags = value;

		if (slice.mb_flags & MB_QUANT)
			slice.quant = bits.get(5);

		if (slice.mb_flags & MB_INTRA)
			slice.forward = slice.backward = motion_vector();
		else
			reset_dc();

		if (slice.mb_flags & MB_FORWARD)
		{
			if (!read_motion_vector(bits, slice.forward, BIT(picture, 16, 3)))
				return macroblocks;
		}
		else if (slice.type == PICTURE_P)
		{
			slice.forward = motion_vector();
		}

		if ((slice.mb_flags & MB_BACKWARD) && !read_motion_vector(bits, slice.backward, BIT(picture, 24, 3)))
			return macroblocks;

		const bool intra = slice.mb_flags & MB_INTRA;
		if (intra)
			value = 0x3f;
		else if (!(slice.mb_flags & MB_PATTERN))
			value = 0;
		else if (!bits.get_code(s_pattern_table, value))
			return macroblocks;

		// Prediction and what is added to it
		if (!intra)
			predict(mb, slice, address % width, address / width);

		for (uint32_t block = 0; block < 6; block++)
		{
			if (!BIT(value, 5 - block))
				continue;

			int32_t coeffs[64] = { };
			if (!read_block(bits, slice, (block < 4) ? 0 : (block - 3), intra, coeffs))
				return macroblocks;
			inverse_dct(coeffs);

			uint8_t *dest = &mb[(block < 4) ? ((block >> 1) * 128 + (block & 1) * 8) : (block * 64)];
			const uint32_t stride = (block < 4) ? 16 : 8;
			for (uint32_t y = 0; y < 8; y++, dest += stride)
				for (uint32_t x = 0; x < 8; x++)
					dest[x] = clip_pixel((intra ? 0 : dest[x]) + coeffs[y * 8 + x]);
		}

		if (slice.type == PICTURE_D)
			bits.skip(1); // end_of_macroblock

		store(mb);
	}

	return macroblocks;
}


//-------------------------------------------------
//  read_motion_vector - read the difference to
//  the last motion vector
//-------------------------------------------------

bool m2_mpeg_device::read_motion_vector(bit_reader &bits, motion_vector &vector, uint32_t range)
{
	const int32_t limit = 16 << range;

	for (int32_t *const component : { &vector.x, &vector.y })
	{
		int32_t code;
		if (!bits.get_code(s_motion_table, code))
			return false;
		if (code == 0)
			continue;

		const bool negative = bits.get(1);
		int32_t delta = ((code - 1) << range) + 1;
		if (range != 0)
			delta += bits.get(range);

		// Wraps around at the ends of the range
		*component += negative ? -delta : delta;
		if (*component < -limit)
			*component += limit * 2;
		else if (*component >= limit)
			*component -= limit * 2;
	}
	return true;
}


//-------------------------------------------------
//  read_block - read the coefficients of a block
//  and undo the quantisation
//-------------------------------------------------

bool m2_mpeg_device::read_block(bit_reader &bits, slice_state &slice, uint32_t component, bool intra, int32_t (&coeffs)[64])
{
	const uint32_t *const matrix = &reg(intra ? MPEG_INTRA_MATRIX : MPEG_INTER_MATRIX);
	int32_t index = -1;

	auto const add_coeff =
			[&] (int32_t run, int32_t level)
			{
				index += run + 1;
				if (index > 63)
					return false;

				const int32_t sign = (level < 0) ? -1 : 1;
				int32_t coeff = (level * 2 + (intra ? 0 : sign)) * int32_t(slice.quant * (matrix[index] & 0xff)) / 16;
				if (!(coeff & 1) && coeff != 0)
					coeff -= sign; // always odd, so that errors in the inverse DCT don't add up
				coeffs[s_zigzag[index]] = std::clamp(coeff, -2048, 2047);
				return true;
			};

	if (intra)
	{
		int32_t size;
		if (!((component == 0) ? bits.get_code(s_luma_dc_table, size) : bits.get_code(s_chroma_dc_table, size)))
			return false;
		if (size != 0)
		{
			int32_t diff = bits.get(size);
			if (!BIT(diff, size - 1))
				diff -= (1 << size) - 1;
			slice.dc[component] += diff * 8;
		}
		coeffs[0] = slice.dc[component];
		index = 0;

		if (slice.type == PICTURE_D)
			return true;
	}
	else if (bits.peek(1))
	{
		// The first code is special, see s_coeff_codes
		bits.skip(1);
		add_coeff(0, bits.get(1) ? -1 : 1);
	}

	while (true)
	{
		const uint32_t next = bits.peek(16);
		const vlc_entry &entry = (next >= 0x400) ? s_coeff_table[next >> 8] : s_coeff_long_table[next];
		if (entry.length == 0)
			return false;
		bits.skip(entry.length);

		int32_t run, level;
		if (entry.value == COEFF_END)
		{
			return true;
		}
		else if (entry.value == COEFF_ESCAPE)
		{
			run = bits.get(6);
			level = util::sext(bits.get(8), 8);
			if (level == 0)
				level = bits.get(8);
			else if (level == -128)
				level = int32_t(bits.get(8)) - 256;
		}
		else
		{
			run = entry.value >> 8;
			level = entry.value & 0xff;
			if (bits.get(1))
				level = -level;
		}

		if (!add_coeff(run, level))
			return false;
	}
}


//-------------------------------------------------
//  inverse_dct - 8 x 8 inverse discrete cosine
//  transform
//-------------------------------------------------

void m2_mpeg_device::inverse_dct(int32_t (&block)[64])
{
	// cos(n * pi / 16) / 2, in units of 1 / 65536
	static constexpr int64_t C1 = 32138, C2 = 30274, C3 = 27246, C4 = 23170, C5 = 18205, C6 = 12540, C7 = 6393;

	auto const transform =
			[] (int32_t *data, uint32_t step, uint32_t shift)
			{
				const int64_t x0 = data[0 * step], x1 = data[1 * step], x2 = data[2 * step], x3 = data[3 * step];
				const int64_t x4 = data[4 * step], x5 = data[5 * step], x6 = data[6 * step], x7 = data[7 * step];
				const int64_t round = int64_t(1) << (shift - 1);

				const int64_t e0 = (x0 + x4) * C4 + round;
				const int64_t e1 = (x0 - x4) * C4 + round;
				const int64_t e2 = x2 * C2 + x6 * C6;
				const int64_t e3 = x2 * C6 - x6 * C2;
				const int64_t o0 = x1 * C1 + x3 * C3 + x5 * C5 + x7 * C7;
				const int64_t o1 = x1 * C3 - x3 * C7 - x5 * C1 - x7 * C5;
				const int64_t o2 = x1 * C5 - x3 * C1 + x5 * C7 + x7 * C3;
				const int64_t o3 = x1 * C7 - x3 * C5 + x5 * C3 - x7 * C1;

				data[0 * step] = (e0 + e2 + o0) >> shift;
				data[7 * step] = (e0 + e2 - o0) >> shift;
				data[1 * step] = (e1 + e3 + o1) >> shift;
				data[6 * step] = (e1 + e3 - o1) >> shift;
				data[2 * step] = (e1 - e3 + o2) >> shift;
				data[5 * step] = (e1 - e3 - o2) >> shift;
				data[3 * step] = (e0 - e2 + o3) >> shift;
				data[4 * step] = (e0 - e2 - o3) >> shift;
			};

	// Rows, keeping six bits of fraction, and then columns
	for (uint32_t i = 0; i < 8; i++)
	{
		int32_t *const row = &block[i * 8];
		if (row[0] | row[1] | row[2] | row[3] | row[4] | row[5] | row[6] | row[7])
			transform(row, 1, 10);
	}
	for (uint32_t i = 0; i < 8; i++)
		transform(&block[i], 8, 22);
}


//-------------------------------------------------
//  predict - fetch the prediction of a macroblock
//-------------------------------------------------

void m2_mpeg_device::predict(macroblock &mb, const slice_state &slice, uint32_t mbx, uint32_t mby)
{
	const bool backward = slice.mb_flags & MB_BACKWARD;
	const bool forward = (slice.mb_flags & MB_FORWARD) || !backward; // P pictures leave out the flag for a vector of 0

	auto const half_pixels =
			[] (motion_vector vector, bool full_pel)
			{
				if (full_pel)
				{
					vector.x *= 2;
					vector.y *= 2;
				}
				return vector;
			};

	if (forward)
		fetch_prediction(mb, reg(MPEG_FORWARD_REF), half_pixels(slice.forward, BIT(reg(MPEG_PICTURE), 20)), mbx, mby);
	if (backward)
	{
		macroblock other;
		fetch_prediction(forward ? other : mb, reg(MPEG_BACKWARD_REF), half_pixels(slice.backward, BIT(reg(MPEG_PICTURE), 28)), mbx, mby);
		if (forward)
			for (uint32_t i = 0; i < mb.size(); i++)
				mb[i] = (mb[i] + other[i] + 1) >> 1;
	}
}


//-------------------------------------------------
//  fetch_prediction - fetch a macroblock from a
//  reference picture
//-------------------------------------------------

void m2_mpeg_device::fetch_prediction(macroblock &mb, uint32_t frame, motion_vector vector, uint32_t mbx, uint32_t mby)
{
	frame &= ~7;
	fetch_plane(&mb[0], 16, frame, 0, mbx * 32 + vector.x, mby * 32 + vector.y);
	fetch_plane(&mb[256], 8, frame, 1, mbx * 16 + vector.x / 2, mby * 16 + vector.y / 2);
	fetch_plane(&mb[320], 8, frame, 2, mbx * 16 + vector.x / 2, mby * 16 + vector.y / 2);
}


//-------------------------------------------------
//  fetch_plane - fetch a block from a plane of a
//  reference picture, given its position in half
//  pixels
//-------------------------------------------------

void m2_mpeg_device::fetch_plane(uint8_t *dest, uint32_t size, uint32_t frame, uint32_t plane, int32_t x, int32_t y)
{
	const uint32_t luma_width = mb_width() * 16;
	const uint32_t width = (plane == 0) ? luma_width : (luma_width / 2);
	const uint32_t rows = (plane == 0) ? 16 : 8; // in a row of macroblocks
	const uint32_t row_size = luma_width * 24;
	const uint32_t plane_offs = (plane == 0) ? 0 : (luma_width * (12 + plane * 4));

	// Valid vectors don't lead outside the picture
	x = std::clamp<int32_t>(x, 0, (width - size) * 2);
	y = std::clamp<int32_t>(y, 0, (mb_height() * rows - size) * 2);
	const uint32_t half_x = x & 1;
	const uint32_t half_y = y & 1;
	x >>= 1;
	y >>= 1;

	uint8_t pixels[17][17];
	for (uint32_t i = 0; i < size + half_y; i++)
	{
		const uint32_t line = y + i;
		read_ram(frame + (line / rows) * row_size + plane_offs + (line % rows) * width + x, pixels[i], size + half_x);
	}

	for (uint32_t i = 0; i < size; i++, dest += size)
	{
		const uint8_t *const upper = pixels[i];
		const uint8_t *const lower = pixels[i + half_y];

		if (half_x && half_y)
			for (uint32_t j = 0; j < size; j++)
				dest[j] = (upper[j] + upper[j + 1] + lower[j] + lower[j + 1] + 2) >> 2;
		else if (half_x || half_y)
			for (uint32_t j = 0; j < size; j++)
				dest[j] = (upper[j] + lower[j + half_x] + 1) >> 1;
		else
			std::copy_n(upper, size, dest);
	}
}


//-------------------------------------------------
//  store_macroblock - write a finished macroblock
//-------------------------------------------------

void m2_mpeg_device::store_macroblock(const macroblock &mb, uint32_t mbx, uint32_t mby)
{
	// Convert the rows that are complete before the strip buffer is used again
	if (reg(MPEG_DECODE_DEST) & DEST_STRIP_BUFFER)
		for ( ; m_strip_row < mby; m_strip_row++)
			output_row(m_strip_row);

	const uint32_t width = mb_width() * 16;
	const uint32_t addr = frame_row_addr(MPEG_DECODE_DEST, mby);

	auto const pack =
			[] (const uint8_t *source)
			{
				uint64_t data;
				std::memcpy(&data, source, sizeof(data));
				return big_endianize_int64(data);
			};

	for (uint32_t y = 0; y < 16; y++)
	{
		write_ram64(addr + y * width + mbx * 16, pack(&mb[y * 16]));
		write_ram64(addr + y * width + mbx * 16 + 8, pack(&mb[y * 16 + 8]));
	}
	for (uint32_t y = 0; y < 8; y++)
	{
		write_ram64(addr + 16 * width + y * (width / 2) + mbx * 8, pack(&mb[256 + y * 8]));
		write_ram64(addr + 20 * width + y * (width / 2) + mbx * 8, pack(&mb[320 + y * 8]));
	}
}


/***************************************************************************
    FRAME BUFFERS AND OUTPUT
***************************************************************************/

//-------------------------------------------------
//  frame_row_addr - address of a row of
//  macroblocks in the buffer that is given by a
//  register: 16 rows of Y, 8 of Cb and 8 of Cr.
//
//  In a strip buffer, only the current row and
//  the one before it exist.
//-------------------------------------------------

uint32_t m2_mpeg_device::frame_row_addr(uint32_t reg_offs, uint32_t mby)
{
	const uint32_t row_size = mb_width() * 16 * 24;

	if (reg(MPEG_DECODE_DEST) & DEST_STRIP_BUFFER)
	{
		const uint32_t strip_size = 0x4000 << (reg(MPEG_DECODE_DEST) & 3);
		mby = (row_size * 2 <= strip_size) ? (mby & 1) : 0;
	}
	return (reg(reg_offs) & ~7) + mby * row_size;
}


//-------------------------------------------------
//  output_row - convert a row of macroblocks
//-------------------------------------------------

void m2_mpeg_device::output_row(uint32_t mby)
{
	const uint32_t window = reg(MPEG_OUT_WINDOW);
	const uint32_t left = BIT(window, 24, 7);
	const uint32_t top = BIT(window, 16, 7);
	const uint32_t right = std::min<uint32_t>(BIT(window, 8, 7), mb_width() - 1);
	const uint32_t bottom = std::min<uint32_t>(BIT(window, 0, 7), mb_height() - 1);
	if (mby < top || mby > bottom || left > right)
		return;

	const uint32_t format = reg(MPEG_OUT_FORMAT);
	const uint32_t stride = (format & 0x1ff) * 32;
	const uint32_t alpha = reg(MPEG_OUT_ALPHA) & 0xff; // the top bit is the destination select bit
	const uint32_t width = mb_width() * 16;
	const uint32_t pixels = (right - left + 1) * 16;
	const uint32_t source = frame_row_addr(MPEG_OUT_SOURCE, mby);
	uint32_t dest = reg(MPEG_OUT_ADDR) + (mby - top) * 16 * stride;

	uint8_t luma[128 * 16], cb[128 * 8], cr[128 * 8];

	for (uint32_t y = 0; y < 16; y++, dest += stride)
	{
		read_ram(source + y * width + left * 16, luma, pixels);
		if (!(y & 1))
		{
			read_ram(source + 16 * width + (y / 2) * (width / 2) + left * 8, cb, pixels / 2);
			read_ram(source + 20 * width + (y / 2) * (width / 2) + left * 8, cr, pixels / 2);
		}

		for (uint32_t x = 0; x < pixels; x++)
		{
			int32_t r = luma[x];
			int32_t g = cb[x / 2];
			int32_t b = cr[x / 2];

			if (format & FORMAT_RGB)
			{
				// ITU-R BT.601, in units of 1 / 65536
				const int32_t scaled_y = (luma[x] - 16) * 76309 + 32768;
				const int32_t u = cb[x / 2] - 128;
				const int32_t v = cr[x / 2] - 128;
				r = clip_pixel((scaled_y + v * 104597) >> 16);
				g = clip_pixel((scaled_y - u * 25675 - v * 53279) >> 16);
				b = clip_pixel((scaled_y + u * 132201) >> 16);
			}

			if (format & FORMAT_16BPP)
			{
				// A 4 x 4 matrix of signed numbers, two rows in each register
				const uint32_t row = reg(BIT(y, 1) ? MPEG_OUT_DITHER1 : MPEG_OUT_DITHER0) >> (BIT(y, 0) ? 0 : 16);
				const int32_t dither = util::sext(row >> ((~x & 3) * 4), 4);
				r = clip_pixel(r + dither) >> 3;
				g = clip_pixel(g + dither) >> 3;
				b = clip_pixel(b + dither) >> 3;
				m_bda->write_bus16(dest + x * 2, (BIT(alpha, 7) << 15) | (r << 10) | (g << 5) | b);
			}
			else
			{
				m_bda->write_bus32(dest + x * 4, (alpha << 24) | (r << 16) | (g << 8) | b);
			}
		}
	}
}


/***************************************************************************
    MEMORY ACCESS
***************************************************************************/

//-------------------------------------------------
//  read_ram - read bytes from RAM, eight at a time
//-------------------------------------------------

void m2_mpeg_device::read_ram(uint32_t addr, uint8_t *dest, uint32_t count)
{
	const uint64_t *const ram = reinterpret_cast<const uint64_t *>(m_bda->ram_ptr());
	const uint32_t mask = m_bda->ram_end() - m_bda->ram_start();

	while (count != 0)
	{
		const uint64_t data = big_endianize_int64(ram[(addr & mask) / 8]);
		const uint32_t offset = addr & 7;
		const uint32_t bytes = std::min(count, 8 - offset);
		std::memcpy(dest, reinterpret_cast<const uint8_t *>(&data) + offset, bytes);
		addr += bytes;
		dest += bytes;
		count -= bytes;
	}
}


//-------------------------------------------------
//  write_ram64 - write eight bytes to RAM, at an
//  aligned address
//-------------------------------------------------

void m2_mpeg_device::write_ram64(uint32_t addr, uint64_t data)
{
	uint64_t *const ram = reinterpret_cast<uint64_t *>(m_bda->ram_ptr());
	const uint32_t mask = m_bda->ram_end() - m_bda->ram_start();

	ram[(addr & mask) / 8] = data;
}
