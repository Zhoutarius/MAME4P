// license:BSD-3-Clause
// copyright-holders:
/***************************************************************************

    Yamaha YMF740C (DS-1L), PCI audio controller

    The PCI audio part plays up to 32 slots of samples from main memory.
    The two programs that the driver loads into the chip, for its DSP and
    for its controller, are not executed: this is a simulation of what they
    do together. Every driver loads the same ones from Yamaha.

    Names of the registers and of the control data are from the BSD and
    Linux drivers.

    PLAYCTRLBASE points to a table in main memory: the number of slots, then
    the address of the control data of each slot, 0 if it's not in use.
    There are two banks of control data for every slot. Each frame of 256
    samples uses the bank in CTRLSELECT and stores the new state (position,
    loops, volumes, filter) in the other one when it ends. Then the banks
    change places, and STATUS raises an interrupt. The driver has one frame
    of time to write new values into the bank that is used next.

    An empty slot (PgLoopEnd = 0) is skipped, its state isn't stored either.
    Midway's driver for Hydro Thunder depends on that: it stops a sound by
    clearing one bank after the other, and starts a new one the same way.

    Control data, 32-bit words:

    00  Format          31 = 8 bits, unsigned; 16 = stereo; 0 = this slot
                        plays the right channel of it
    04  LoopDefault     how often to play the loop, 0 = for ever
    08  PgBase          address of the samples
    0c  PgLoop          first sample of the loop
    10  PgLoopEnd       first sample after the loop
    14  PgLoopFrac
    18  PgDeltaEnd      pitch at the end of the frame, 0x10000000 = 48 kHz
    1c  LpfKEnd         filter at the end of the frame
    20  EgGainEnd       volumes at the end of the frame, 0x40000000 = 1
    24  LchGainEnd
    28  RchGainEnd
    2c  Effect1GainEnd  volumes for the three effect slots
    30  Effect2GainEnd
    34  Effect3GainEnd
    38  LpfQ            filter

    and from here on the state, in the same units:

    3c  Status          0 = the slot has played its last sample
    40  NumOfFrames
    44  LoopCount
    48  PgStart         position
    4c  PgStartFrac
    50  PgDelta
    54  LpfK
    58  EgGain
    5c  LchGain
    60  RchGain
    64  Effect1Gain
    68  Effect2Gain
    6c  Effect3Gain
    70  LpfD1           memory of the filter
    74  LpfD2

    Interpolation and filter were worked out from a table for LpfK and LpfQ
    that all drivers contain. With linear interpolation and a state variable
    filter

        low = D2 + K * D1
        high = in - low - Q * D1
        band = D1 + K * high

    all of its sample rates get the same frequency response: flat up to 0.3
    times the sample rate (+- 0.5 dB), -3 dB at 0.4 times and -9 dB at half
    the sample rate. K = Q = 1, the values for 48 kHz, pass the signal on
    unchanged. No other common filter has these properties.

    Compared with a recording of both outputs of a Hydro Thunder board
    (YouTube trs-uTRO3S0, "Get Ready" screen): from 56 Hz to 11 kHz, the
    level of all bands agrees within 0.6 dB.

    TODO:
    - effect slots, recording, S/PDIF, timer, the SoundBlaster and the MPU-401;
    - how the FM synthesizer is mixed (LEGACYOUTVOL);
    - what MODE bit 1 does exactly. Drivers set it at the end of their
      interrupt handler. Here the banks don't change places without it, so
      that chip and driver agree about them after a late interrupt.

***************************************************************************/

#include "emu.h"
#include "ymf740c.h"

#include "speaker.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#define LOG_REG  (1U << 1)
#define LOG_AC97 (1U << 2)
#define LOG_SLOT (1U << 3)
#define LOG_LATE (1U << 4)

#define VERBOSE (0)
//#define LOG_OUTPUT_FUNC osd_printf_info

#include "logmacro.h"


DEFINE_DEVICE_TYPE(YMF740C, ymf740c_device,   "ymf740c",   "Yamaha YMF740C DS-1L")


ymf740c_device::ymf740c_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: pci_card_device(mconfig, type, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, m_opl3(*this, "opl3")
	, m_stream(nullptr)
	, m_frame_timer(nullptr)
{
}

ymf740c_device::ymf740c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: ymf740c_device(mconfig, YMF740C, tag, owner, clock)
{
	// Subsystem has write once at $44~$47
	// NOTE: by default it really wants 0x107a000c ("Networth" DS-XG PCI Audio CODEC)
	set_ids(0x1073000c, 0x03, 0x040100, 0x107a000c);
}

void ymf740c_device::device_add_mconfig(machine_config &config)
{
	SPEAKER(config, "speaker", 2).front();
	add_route(0, "speaker", 1.0, 0);
	add_route(1, "speaker", 1.0, 1);

	// YMF289B compatible with no Power Management capability,
	// which is a 3.3V version of OPL3
	YMF262(config, m_opl3, XTAL(14'318'181));
	m_opl3->add_route(0, "speaker", 1.0, 0);
	m_opl3->add_route(1, "speaker", 1.0, 1);
	m_opl3->add_route(2, "speaker", 1.0, 0);
	m_opl3->add_route(3, "speaker", 1.0, 1);
}

void ymf740c_device::device_start()
{
	pci_card_device::device_start();

	add_map(32*1024, M_MEM, FUNC(ymf740c_device::map));

	// INTA#
	intr_pin = 1;

	minimum_grant = 0x05;
	maximum_latency = 0x19;

	m_stream = stream_alloc(0, 2, SAMPLE_RATE);
	m_frame_timer = timer_alloc(FUNC(ymf740c_device::next_frame), this);

	std::fill(std::begin(m_slot_address), std::end(m_slot_address), 0);
	std::fill(&m_slot_state[0][0], &m_slot_state[0][0] + sizeof(m_slot_state) / sizeof(u32), 0);
	std::fill(&m_buffer[0][0], &m_buffer[0][0] + sizeof(m_buffer) / sizeof(s16), 0);

	save_item(NAME(m_legacy_audio_control));
	save_item(NAME(m_ds1_control));
	save_item(NAME(m_power_control));
	save_item(NAME(m_ac97_regs));
	save_item(NAME(m_ac97_data));
	save_item(NAME(m_ac97_address));
	save_item(NAME(m_ac97_status_data));
	save_item(NAME(m_ac97_status_address));
	save_item(NAME(m_ac97_pending));
	save_item(NAME(m_volume));
	save_item(NAME(m_status));
	save_item(NAME(m_bank));
	save_item(NAME(m_mode));
	save_item(NAME(m_config));
	save_item(NAME(m_work_size));
	save_item(NAME(m_map_of_rec));
	save_item(NAME(m_map_of_effect));
	save_item(NAME(m_play_base));
	save_item(NAME(m_rec_base));
	save_item(NAME(m_effect_base));
	save_item(NAME(m_work_base));
	save_item(NAME(m_slot_address));
	save_item(NAME(m_slot_state));
	save_item(NAME(m_buffer));
	save_item(NAME(m_buffer_read));
	save_item(NAME(m_buffer_count));
}

void ymf740c_device::device_reset()
{
	pci_card_device::device_reset();

	command = 0x0000;
	command_mask = 0x146;
	status = 0x0210;

	m_legacy_audio_control = 0x0000'907f;
	m_ds1_control = 0x0001;
	std::fill(std::begin(m_power_control), std::end(m_power_control), 0);

	std::fill(std::begin(m_ac97_regs), std::end(m_ac97_regs), 0);
	m_ac97_regs[0x02 / 2] = m_ac97_regs[0x04 / 2] = m_ac97_regs[0x06 / 2] = 0x8000;
	m_ac97_regs[0x0c / 2] = m_ac97_regs[0x0e / 2] = 0x8008;
	for (int reg = 0x10; reg <= 0x18; reg += 2)
		m_ac97_regs[reg / 2] = 0x8808;
	m_ac97_regs[0x1c / 2] = 0x8000;
	m_ac97_data = m_ac97_address = m_ac97_status_data = m_ac97_status_address = 0;
	m_ac97_pending = false;

	std::fill(std::begin(m_volume), std::end(m_volume), 0);
	m_status = m_bank = m_mode = m_config = m_work_size = 0;
	m_map_of_rec = m_map_of_effect = 0;
	m_play_base = m_rec_base = m_effect_base = m_work_base = 0;

	m_frame_timer->adjust(attotime::never);
	std::fill(std::begin(m_slot_address), std::end(m_slot_address), 0);
	m_buffer_read = m_buffer_count = 0;

	remap_cb();
}


u8 ymf740c_device::capptr_r()
{
	return 0x50;
}


void ymf740c_device::config_map(address_map &map)
{
	pci_card_device::config_map(map);
	map(0x40, 0x43).lrw32(
		NAME([this] () { return m_legacy_audio_control; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			COMBINE_DATA(&m_legacy_audio_control);
			// bit 14 is hardwired to 0, bits
			m_legacy_audio_control &= ~0x4000;
			remap_cb();
		})
	);
//  map(0x44, 0x47) Subsystem Vendor/Device ID write once
	// DS-1L Control: bit 0 holds the codec in reset, bit 1 wakes it up
	map(0x48, 0x49).lrw16(
		NAME([this] () { return m_ds1_control; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) { COMBINE_DATA(&m_ds1_control); })
	);
	// DS-1L Power Control
	map(0x4a, 0x4b).lrw16(
		NAME([this] () { return m_power_control[0]; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) { COMBINE_DATA(&m_power_control[0]); })
	);
	map(0x4e, 0x4f).lrw16(
		NAME([this] () { return m_power_control[1]; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) { COMBINE_DATA(&m_power_control[1]); })
	);
	// Power Management v1.0, D2 support
	map(0x50, 0x53).lr32(NAME([] () { return 0x0401'0001; }));
//  map(0x54, 0x55) Power Management Control / Status
//  map(0x58, 0x59) ACPI mode
}

void ymf740c_device::map(address_map &map)
{
	map(0x0000, 0x7fff).lrw32(
		NAME([this] (offs_t offset, u32 mem_mask) -> u32 {
			if (!machine().side_effects_disabled())
				LOGMASKED(LOG_REG, "%s: read %04x & %08x\n", machine().describe_context(), offset * 4, mem_mask);
			return 0;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGMASKED(LOG_REG, "%s: write %04x = %08x & %08x\n", machine().describe_context(), offset * 4, data, mem_mask);
		})
	);

	map(0x0060, 0x0067).rw(FUNC(ymf740c_device::ac97_r), FUNC(ymf740c_device::ac97_w));

	// Volumes, 14 bits for each side: legacy audio, native DAC (0x84), and so on
	map(0x0080, 0x00bf).lrw32(
		NAME([this] (offs_t offset) { return m_volume[offset]; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_stream->update();
			COMBINE_DATA(&m_volume[offset]);
			m_volume[offset] &= 0x3fff3fff;
		})
	);

	map(0x0100, 0x0103).rw(FUNC(ymf740c_device::status_r), FUNC(ymf740c_device::status_w));
	map(0x0104, 0x0107).lr32(NAME([this] () { return m_bank; }));
	map(0x0108, 0x010b).lr32(NAME([this] () { return m_mode; })).w(FUNC(ymf740c_device::mode_w));
	map(0x0114, 0x0117).lr32(NAME([this] () { return m_config; })).w(FUNC(ymf740c_device::config_w));

	// sizes of the control data in words
	map(0x0140, 0x0143).lr32(NAME([] () { return u32(SLOT_WORDS); }));
	map(0x0144, 0x0147).lr32(NAME([] () { return u32(4); }));
	map(0x0148, 0x014b).lr32(NAME([] () { return u32(4); }));
	map(0x014c, 0x014f).lrw32(NAME([this] () { return m_work_size; }), NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_work_size); }));
	map(0x0150, 0x0153).lrw32(NAME([this] () { return m_map_of_rec; }), NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_map_of_rec); }));
	map(0x0154, 0x0157).lrw32(NAME([this] () { return m_map_of_effect; }), NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_map_of_effect); }));
	map(0x0158, 0x015b).lrw32(NAME([this] () { return m_play_base; }), NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_play_base); }));
	map(0x015c, 0x015f).lrw32(NAME([this] () { return m_rec_base; }), NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_rec_base); }));
	map(0x0160, 0x0163).lrw32(NAME([this] () { return m_effect_base; }), NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_effect_base); }));
	map(0x0164, 0x0167).lrw32(NAME([this] () { return m_work_base; }), NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_work_base); }));

	// programs of the DSP and the controller
	map(0x1000, 0x107f).noprw();
	map(0x4000, 0x6fff).noprw();
}

void ymf740c_device::fm_map(address_map &map)
{
	map(0x00, 0x03).rw(m_opl3, FUNC(ymf262_device::read), FUNC(ymf262_device::write));
}

void ymf740c_device::map_extra(uint64_t memory_window_start, uint64_t memory_window_end, uint64_t memory_offset, address_space *memory_space,
							uint64_t io_window_start, uint64_t io_window_end, uint64_t io_offset, address_space *io_space)
{
	// assume legacy mapping won't follow PCI bit 0
	if (BIT(m_legacy_audio_control, 1))
	{
		const u16 fm_ranges[4] = { 0x388, 0x398, 0x3a0, 0x3a8 };
		const u16 fm_port = fm_ranges[(m_legacy_audio_control >> 8) & 3];
		io_space->install_device(fm_port, fm_port + 3, *this, &ymf740c_device::fm_map);
	}
}


/*
 * AC'97 codec
 *
 * The command register is sent to the codec with every frame of the link, so address and data can be written in any order.
 */

u16 ymf740c_device::ac97_r(offs_t offset)
{
	if (!machine().side_effects_disabled())
		ac97_execute();
	switch (offset)
	{
	case 0: return m_ac97_data;
	case 1: return m_ac97_address;
	case 2: return m_ac97_status_data;
	default: return m_ac97_status_address; // bit 15 is set while the chip is busy
	}
}

void ymf740c_device::ac97_w(offs_t offset, u16 data, u16 mem_mask)
{
	switch (offset)
	{
	case 0:
		COMBINE_DATA(&m_ac97_data);
		break;
	case 1:
		COMBINE_DATA(&m_ac97_address);
		break;
	default:
		return;
	}
	m_ac97_pending = true;
}

void ymf740c_device::ac97_execute()
{
	if (!m_ac97_pending)
		return;
	m_ac97_pending = false;

	const u8 reg = m_ac97_address & 0x7e;
	if (BIT(m_ac97_address, 15))
	{
		m_ac97_status_address = reg;
		// the four parts of the codec are always ready
		m_ac97_status_data = (reg == 0x26) ? (m_ac97_regs[reg / 2] | 0x000f) : m_ac97_regs[reg / 2];
		LOGMASKED(LOG_AC97, "codec %02x -> %04x\n", reg, m_ac97_status_data);
	}
	else
	{
		LOGMASKED(LOG_AC97, "codec %02x = %04x\n", reg, m_ac97_data);
		m_stream->update();
		m_ac97_regs[reg / 2] = m_ac97_data;
	}
}


/*
 * PCI audio
 */

u32 ymf740c_device::status_r()
{
	return m_status;
}

void ymf740c_device::status_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_status &= ~(data & mem_mask & 0x80000000);
	update_irq();
}

void ymf740c_device::mode_w(offs_t offset, u32 data, u32 mem_mask)
{
	const bool before = running();
	COMBINE_DATA(&m_mode);
	update_running(before);
}

void ymf740c_device::config_w(offs_t offset, u32 data, u32 mem_mask)
{
	const bool before = running();
	COMBINE_DATA(&m_config);
	update_running(before);
}

void ymf740c_device::update_running(bool before)
{
	if (running() == before)
		return;

	m_stream->update();
	if (running())
	{
		LOGMASKED(LOG_REG, "start, slots at %08x\n", m_play_base);
		m_bank = 0;
		// a few samples in advance, the stream may ask for one more or less than a frame
		m_buffer_read = 0;
		m_buffer_count = 4;
		std::fill_n(m_buffer[0], m_buffer_count, 0);
		std::fill_n(m_buffer[1], m_buffer_count, 0);
		begin_frame();
		m_frame_timer->adjust(attotime::from_ticks(FRAME, SAMPLE_RATE), 0, attotime::from_ticks(FRAME, SAMPLE_RATE));
	}
	else
	{
		m_frame_timer->adjust(attotime::never);
		m_buffer_count = 0;
		m_status &= ~0x80000000;
		update_irq();
	}
}

void ymf740c_device::update_irq()
{
	irq_pin_w(0, BIT(m_status, 31));
}

TIMER_CALLBACK_MEMBER(ymf740c_device::next_frame)
{
	ac97_execute();
	m_stream->update();
	end_frame();
	begin_frame();
}

// calculates the sound of the next 256 samples
void ymf740c_device::begin_frame()
{
	s64 left[FRAME], right[FRAME];
	std::fill(std::begin(left), std::end(left), 0);
	std::fill(std::begin(right), std::end(right), 0);

	address_space &space = *get_pci_busmaster_space();
	m_buffer_count = std::min(m_buffer_count, FRAME);
	const u32 slots = m_play_base ? std::min<u32>(space.read_dword(m_play_base), SLOTS) : 0;
	for (unsigned slot = 0; slot < SLOTS; slot++)
	{
		const u32 address = (slot < slots) ? space.read_dword(m_play_base + 4 * (slot + 1)) : 0;
		m_slot_address[slot] = address;
		if (!address)
			continue;

		u32 reg[SLOT_WORDS];
		for (unsigned i = 0; i < SLOT_WORDS; i++)
			reg[i] = space.read_dword(address + 4 * (m_bank * SLOT_WORDS + i));
		if (!reg[PG_LOOP_END])
		{
			m_slot_address[slot] = 0;
			continue;
		}
		play_slot(reg, left, right);
		std::copy(&reg[FIRST_STATE], &reg[SLOT_WORDS], m_slot_state[slot]);
	}

	// 8 more bits than the output
	const s32 volume_left = m_volume[1] & 0x3fff;
	const s32 volume_right = (m_volume[1] >> 16) & 0x3fff;
	for (unsigned i = 0; i < FRAME; i++)
	{
		const unsigned to = (m_buffer_read + m_buffer_count + i) % (FRAME * 2);
		m_buffer[0][to] = std::clamp<s64>((left[i] * volume_left / 0x3fff) >> 8, -0x8000, 0x7fff);
		m_buffer[1][to] = std::clamp<s64>((right[i] * volume_right / 0x3fff) >> 8, -0x8000, 0x7fff);
	}
	m_buffer_count += FRAME;
}

// stores the state of the slots in the other bank and goes there
void ymf740c_device::end_frame()
{
	// If the driver hasn't got around to the other bank yet, this one is used once more.
	const bool ready = BIT(m_mode, 1);
	const u32 to = ready ? (m_bank ^ 1) : m_bank;

	address_space &space = *get_pci_busmaster_space();
	for (unsigned slot = 0; slot < SLOTS; slot++)
		if (m_slot_address[slot])
			for (unsigned i = 0; i < SLOT_WORDS - FIRST_STATE; i++)
				space.write_dword(m_slot_address[slot] + 4 * (to * SLOT_WORDS + FIRST_STATE + i), m_slot_state[slot][i]);

	if (ready)
	{
		m_bank = to;
		m_mode &= ~2;
		m_status |= 0x80000000;
		update_irq();
	}
	else
		LOGMASKED(LOG_LATE, "%s: the driver is late\n", machine().time().as_string(6));
}

void ymf740c_device::play_slot(u32 (&reg)[SLOT_WORDS], s64 *left, s64 *right)
{
	reg[NUM_OF_FRAMES]++;

	const u32 end = reg[PG_LOOP_END];
	const u32 loop = (reg[PG_LOOP] < end) ? reg[PG_LOOP] : 0;
	bool playing = !BIT(reg[STATUS], 0) && reg[PG_START] < end;

	// reads the samples from main memory
	address_space &space = *get_pci_busmaster_space();
	const bool bytes = BIT(reg[FORMAT], 31);
	const bool stereo = BIT(reg[FORMAT], 16);
	const unsigned shift = (bytes ? 0 : 1) + (stereo ? 1 : 0);
	const u32 base = reg[PG_BASE] + ((stereo && BIT(reg[FORMAT], 0)) ? (bytes ? 1 : 2) : 0);
	const u8 *page = nullptr;
	u32 page_address = 1;
	const auto sample =
			[&] (u32 position) -> s32
			{
				const u32 address = base + (position << shift);
				if ((address & ~u32(0xfff)) != page_address)
				{
					page_address = address & ~u32(0xfff);
					page = (std::endian::native == std::endian::little) ? reinterpret_cast<const u8 *>(space.get_read_ptr(page_address)) : nullptr;
				}
				if (bytes)
					return (s32(page ? page[address & 0xfff] : space.read_byte(address)) - 0x80) << 8;
				if (page)
				{
					s16 value;
					std::memcpy(&value, page + (address & 0xffe), 2);
					return value;
				}
				return s16(space.read_word(address & ~1));
			};

	// values that move from one to the other during the frame
	struct ramp
	{
		ramp(u32 from, u32 to, bool is_signed = true)
			: value((is_signed ? s64(s32(from)) : s64(from)) * FRAME)
			, step(is_signed ? (s64(s32(to)) - s32(from)) : (s64(to) - from))
		{
		}
		s64 next() { const s64 result = value / s64(FRAME); value += step; return result; }
		s64 value, step;
	};
	ramp delta(reg[PG_DELTA], reg[PG_DELTA_END], false);
	ramp k(reg[LPF_K], reg[LPF_K_END]);
	ramp gain(reg[EG_GAIN], reg[EG_GAIN_END]);
	ramp gain_left(reg[LCH_GAIN], reg[LCH_GAIN_END]);
	ramp gain_right(reg[RCH_GAIN], reg[RCH_GAIN_END]);
	const s64 q = s32(reg[LPF_Q]);

	u32 position = reg[PG_START];
	u32 fraction = reg[PG_START_FRAC] & 0x0fffffff;
	s64 d1 = s32(reg[LPF_D1]);
	s64 d2 = s32(reg[LPF_D2]);

	if (playing || d1 || d2)
	{
		for (unsigned i = 0; i < FRAME; i++)
		{
			s64 in = 0;
			if (playing)
			{
				const s32 first = sample(position);
				u32 next = position + 1;
				if (next >= end)
					next = (reg[LOOP_DEFAULT] && (reg[LOOP_COUNT] + 1) >= reg[LOOP_DEFAULT]) ? position : loop;
				in = (s64(first) << 8) + ((s64(sample(next) - first) * fraction) >> 20);

				const u64 moved = u64(fraction) + delta.next();
				fraction = moved & 0x0fffffff;
				position += moved >> 28;
				while (position >= end)
				{
					reg[LOOP_COUNT]++;
					if (reg[LOOP_DEFAULT] && reg[LOOP_COUNT] >= reg[LOOP_DEFAULT])
					{
						reg[STATUS] |= 1;
						playing = false;
						position = end;
						break;
					}
					position -= end - loop;
				}
			}

			// the filter
			const s64 kk = k.next();
			const s64 low = d2 + ((kk * d1) >> 30);
			const s64 high = in - low - ((q * d1) >> 30);
			d1 = std::clamp<s64>(d1 + ((kk * high) >> 30), -0x7fffffff, 0x7fffffff);
			d2 = std::clamp<s64>(low, -0x7fffffff, 0x7fffffff);

			const s64 out = (d2 * gain.next()) >> 30;
			left[i] += (out * gain_left.next()) >> 30;
			right[i] += (out * gain_right.next()) >> 30;
		}

		// the filter has run out
		if (!playing && std::abs(d1) < 0x100 && std::abs(d2) < 0x100)
			d1 = d2 = 0;
	}

	reg[PG_START] = position;
	reg[PG_START_FRAC] = fraction;
	reg[PG_DELTA] = reg[PG_DELTA_END];
	reg[LPF_K] = reg[LPF_K_END];
	reg[EG_GAIN] = reg[EG_GAIN_END];
	reg[LCH_GAIN] = reg[LCH_GAIN_END];
	reg[RCH_GAIN] = reg[RCH_GAIN_END];
	reg[EFFECT1_GAIN] = reg[EFFECT1_GAIN_END];
	reg[EFFECT2_GAIN] = reg[EFFECT2_GAIN_END];
	reg[EFFECT3_GAIN] = reg[EFFECT3_GAIN_END];
	reg[LPF_D1] = u32(s32(d1));
	reg[LPF_D2] = u32(s32(d2));
}

void ymf740c_device::sound_stream_update(sound_stream &stream)
{
	// steps of 1.5 dB in both registers; 0 dB is 0 for the master volume and 8 for the PCM volume
	const u16 master = m_ac97_regs[0x02 / 2];
	const u16 pcm = m_ac97_regs[0x18 / 2];
	float gain[2];
	for (int channel = 0; channel < 2; channel++)
	{
		const int steps = BIT(master, channel ? 0 : 8, 6) + BIT(pcm, channel ? 0 : 8, 5) - 8;
		gain[channel] = (BIT(master, 15) || BIT(pcm, 15)) ? 0.0f : std::pow(10.0f, -1.5f * steps / 20.0f);
	}

	for (int i = 0; i < stream.samples(); i++)
	{
		if (!m_buffer_count)
		{
			stream.fill(0, 0.0f, i);
			stream.fill(1, 0.0f, i);
			break;
		}
		stream.put_clamp(0, i, m_buffer[0][m_buffer_read] * gain[0] / 32768.0f);
		stream.put_clamp(1, i, m_buffer[1][m_buffer_read] * gain[1] / 32768.0f);
		m_buffer_read = (m_buffer_read + 1) % (FRAME * 2);
		m_buffer_count--;
	}
}
