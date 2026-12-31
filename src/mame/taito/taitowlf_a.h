// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    Taito Wolf System sound board

***************************************************************************/
#ifndef MAME_TAITO_TAITOWLF_A_H
#define MAME_TAITO_TAITOWLF_A_H

#pragma once

#include "cpu/mn10200/mn10200.h"
#include "sound/mb87077.h"
#include "sound/zfx2.h"
#include "sound/zsg2.h"

class taito_wolf_sound_device : public device_t, public device_mixer_interface
{
public:
	taito_wolf_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// the PC's side
	void reset_w(int state);  // low: the sound board is held in reset
	void enable_w(int state); // low: no sound
	u8 shared_r(offs_t offset);
	void shared_w(offs_t offset, u8 data);
	void volume_w(offs_t offset, u8 data) { m_volume->data_w(offset, data); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	required_device<mn1020019_device> m_soundcpu;
	required_device<zsg2_device> m_zsg2;
	required_device<zfx2_device> m_zfx2;
	required_device<mb87078_device> m_volume;
	required_region_ptr<u32> m_samples;

	std::unique_ptr<u8[]> m_shared_ram;
	u8 m_sample_bank[4];
	u8 m_running;
	u8 m_enabled;
	u8 m_ready;

	void sound_map(address_map &map) ATTR_COLD;

	void sample_bank_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	void sample_bank3_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	u32 sample_r(offs_t offset);

	void port6_w(u8 data);
	void update_volume();
};

DECLARE_DEVICE_TYPE(TAITO_WOLF_SOUND, taito_wolf_sound_device)

#endif // MAME_TAITO_TAITOWLF_A_H
