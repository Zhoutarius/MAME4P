// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    Taito Wolf System sound board

    Panasonic MN1020019 sound CPU, Zoom ZSG-2 synthesizer, Zoom ZFX-2 effects
    processor and Fujitsu MB87078 volume controller. A relative of the boards
    in sony/taito_zm.cpp, but with another memory layout, banked sample ROMs,
    and an effects processor that takes its program over a serial line.

    Worked out from the sound program and the PC program of Psychic Force
    2012 (Ver 2.04J).

    Shared RAM (M66220), 40000 on this side
    ---------------------------------------
    00-05   answers to status commands
    06-0b   ROM checksum (command 07)
    15      how far the messages have been read
    16      result of the self-test: 0 = good, bit 2 = work RAM,
            bit 3 = shared RAM (nothing sets bits 0 and 1)
    17      55 = the program has started
    80-ff   messages of the PC, 4 bytes each: command, two parameters, 55.
            The 55 is cleared when the message has been read.

    Commands
    --------
    07          ROM checksum
    60-63 bb    bank of the sample ROMs in window 0-3 (1 MB each)
    70 vv       master volume, 0-7f
    71 xx       0 = stereo, else mono
    8c 9c bc cc ec  MIDI messages for channel c, plus controllers of its own
    s1 nn ff    start song nn - 1, with a fade-in
    s2 ff       stop, with a fade-out
    s3 to sa    pause, state, position, tempo and so on
                (s = 0 or 1, one of two players)

    TODO:
    - Port 4 bit 3 and port 6 bit 3 are set up and never changed.

***************************************************************************/

#include "emu.h"
#include "taitowlf_a.h"


DEFINE_DEVICE_TYPE(TAITO_WOLF_SOUND, taito_wolf_sound_device, "taito_wolf_sound", "Taito Wolf System Sound Board")

taito_wolf_sound_device::taito_wolf_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, TAITO_WOLF_SOUND, tag, owner, clock)
	, device_mixer_interface(mconfig, *this)
	, m_soundcpu(*this, "mn10200")
	, m_zsg2(*this, "zsg2")
	, m_zfx2(*this, "zfx2")
	, m_volume(*this, "volume")
	, m_samples(*this, "zsg2")
	, m_running(0)
	, m_enabled(0)
	, m_ready(0)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void taito_wolf_sound_device::device_start()
{
	m_shared_ram = make_unique_clear<u8[]>(0x100);
	for (int window = 0; window < 4; window++)
		m_sample_bank[window] = window;

	save_pointer(NAME(m_shared_ram), 0x100);
	save_item(NAME(m_sample_bank));
	save_item(NAME(m_running));
	save_item(NAME(m_enabled));
	save_item(NAME(m_ready));
}


//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void taito_wolf_sound_device::device_reset()
{
	// waits for the PC
	m_running = 0;
	m_enabled = 0;
	m_soundcpu->set_input_line(INPUT_LINE_RESET, ASSERT_LINE);
	update_volume();
}

void taito_wolf_sound_device::reset_w(int state)
{
	if (bool(state) == bool(m_running))
		return;

	m_running = state ? 1 : 0;
	if (!m_running)
	{
		m_zsg2->reset();
		m_zfx2->reset();
	}
	m_soundcpu->set_input_line(INPUT_LINE_RESET, m_running ? CLEAR_LINE : ASSERT_LINE);
}

void taito_wolf_sound_device::enable_w(int state)
{
	if (bool(state) != bool(m_enabled))
	{
		m_enabled = state ? 1 : 0;
		update_volume();
	}
}


/***************************************************************************

    Shared RAM

***************************************************************************/

u8 taito_wolf_sound_device::shared_r(offs_t offset)
{
	return m_shared_ram[offset];
}

void taito_wolf_sound_device::shared_w(offs_t offset, u8 data)
{
	m_shared_ram[offset] = data;
}


/***************************************************************************

    Sample ROMs. The ZSG-2 sees the first 4 MB directly, and 1 MB banks in
    four windows after that. In Psychic Force 2012, the first 4 MB are for
    music, banks 4 and 5 for sound effects (windows 0 and 1), and banks 6 to
    19 are the voices of the 14 characters: window 2 for the first player,
    window 3 for the second.

***************************************************************************/

void taito_wolf_sound_device::sample_bank_w(offs_t offset, u16 data, u16 mem_mask)
{
	for (int window = 0; window < 3; window++)
		m_sample_bank[window] = BIT(data, window * 5, 5);
}

void taito_wolf_sound_device::sample_bank3_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_sample_bank[3] = data & 0x1f;
}

u32 taito_wolf_sound_device::sample_r(offs_t offset)
{
	u32 address = offset & 0xfffff;
	if (BIT(offset, 20))
		address = (u32(m_sample_bank[BIT(offset, 18, 2)]) << 18) | (offset & 0x3ffff);
	return (address < m_samples.length()) ? m_samples[address] : 0;
}


/***************************************************************************

    Sound CPU

***************************************************************************/

void taito_wolf_sound_device::sound_map(address_map &map)
{
	map(0x040000, 0x0400ff).rw(FUNC(taito_wolf_sound_device::shared_r), FUNC(taito_wolf_sound_device::shared_w));
	map(0x080000, 0x1fffff).rom().region("mn10200", 0);
	map(0x400000, 0x4007ff).rw(m_zsg2, FUNC(zsg2_device::read), FUNC(zsg2_device::write));
	map(0x600000, 0x600001).w(FUNC(taito_wolf_sound_device::sample_bank_w));
	map(0x610000, 0x610001).w(FUNC(taito_wolf_sound_device::sample_bank3_w));
	map(0x800000, 0x87ffff).ram();
}

void taito_wolf_sound_device::port6_w(u8 data)
{
	// bit 0: ZFX-2 chip select
	// bit 1: ZFX-2 data
	// bit 2: low during the first second, probably mutes the output
	m_zfx2->cs_w(BIT(data, 0));
	m_zfx2->data_w(BIT(data, 1));
	if (m_ready != BIT(data, 2))
	{
		m_ready = BIT(data, 2);
		update_volume();
	}
}

void taito_wolf_sound_device::update_volume()
{
	for (int channel = 0; channel < 2; channel++)
		m_zfx2->set_output_gain(channel, (m_enabled && m_ready) ? m_volume->gain_factor_r(channel) : 0.0f);
}


/***************************************************************************

    Machine config

***************************************************************************/

void taito_wolf_sound_device::device_add_mconfig(machine_config &config)
{
	MN1020019(config, m_soundcpu, DERIVED_CLOCK(1, 2));
	m_soundcpu->set_addrmap(AS_PROGRAM, &taito_wolf_sound_device::sound_map);
	m_soundcpu->read_port<4>().set([this] () -> u8 { return m_zfx2->busy_r() ? 0xff : 0xdf; }); // bit 5
	m_soundcpu->write_port<4>().set([this] (u8 data) { m_zfx2->clk_w(BIT(data, 1)); });
	m_soundcpu->read_port<5>().set_constant(0xff); // bit 0 low: copy the first instruments to RAM, and use only those
	m_soundcpu->write_port<6>().set(FUNC(taito_wolf_sound_device::port6_w));

	ZSG2(config, m_zsg2, DERIVED_CLOCK(1, 1));
	m_zsg2->ext_read().set(FUNC(taito_wolf_sound_device::sample_r));
	m_zsg2->add_route(0, m_zfx2, 1.0, 0); // reverb send
	m_zsg2->add_route(1, m_zfx2, 1.0, 1); // chorus send
	m_zsg2->add_route(2, m_zfx2, 1.0, 2); // left
	m_zsg2->add_route(3, m_zfx2, 1.0, 3); // right

	ZFX2(config, m_zfx2, DERIVED_CLOCK(1, 1));
	// The game sets the master volume to a quarter, and the volume controller to -7.5 dB. This gain only makes
	// it about as loud as the games on related boards.
	m_zfx2->add_route(0, *this, 8.0, 0);
	m_zfx2->add_route(1, *this, 8.0, 1);

	MB87078(config, m_volume);
	m_volume->gain_changed().set([this] (u8 data) { update_volume(); });
}
