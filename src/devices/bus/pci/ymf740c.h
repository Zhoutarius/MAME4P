// license:BSD-3-Clause
// copyright-holders:

#ifndef MAME_BUS_PCI_YMF740C_H
#define MAME_BUS_PCI_YMF740C_H

#pragma once

#include "pci_slot.h"
#include "sound/ymopl.h"

class ymf740c_device : public pci_card_device, public device_sound_interface
{
public:
	ymf740c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	ymf740c_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	virtual void sound_stream_update(sound_stream &stream) override;

	virtual void map_extra(uint64_t memory_window_start, uint64_t memory_window_end, uint64_t memory_offset, address_space *memory_space,
		uint64_t io_window_start, uint64_t io_window_end, uint64_t io_offset, address_space *io_space) override;

	virtual void config_map(address_map &map) override ATTR_COLD;
	virtual u8 capptr_r() override;
private:
	static constexpr unsigned SAMPLE_RATE = 48'000;
	static constexpr unsigned FRAME = 256;          // samples between two interrupts
	static constexpr unsigned SLOTS = 32;

	// playback slot control data in main memory, 32-bit words
	enum
	{
		FORMAT, LOOP_DEFAULT, PG_BASE, PG_LOOP, PG_LOOP_END, PG_LOOP_FRAC,
		PG_DELTA_END, LPF_K_END, EG_GAIN_END, LCH_GAIN_END, RCH_GAIN_END, EFFECT1_GAIN_END, EFFECT2_GAIN_END, EFFECT3_GAIN_END,
		LPF_Q,
		STATUS, NUM_OF_FRAMES, LOOP_COUNT, PG_START, PG_START_FRAC,
		PG_DELTA, LPF_K, EG_GAIN, LCH_GAIN, RCH_GAIN, EFFECT1_GAIN, EFFECT2_GAIN, EFFECT3_GAIN,
		LPF_D1, LPF_D2,
		SLOT_WORDS
	};
	static constexpr unsigned FIRST_STATE = STATUS; // from here on the chip writes everything back

	required_device<ymf262_device> m_opl3;

	sound_stream *m_stream;
	emu_timer *m_frame_timer;

	u32 m_legacy_audio_control;
	u16 m_ds1_control;
	u16 m_power_control[2];

	u16 m_ac97_regs[0x40];
	u16 m_ac97_data, m_ac97_address, m_ac97_status_data, m_ac97_status_address;
	bool m_ac97_pending;

	u32 m_volume[0x10];
	u32 m_status, m_bank, m_mode, m_config, m_work_size;
	u32 m_map_of_rec, m_map_of_effect;
	u32 m_play_base, m_rec_base, m_effect_base, m_work_base;

	u32 m_slot_address[SLOTS];                      // where the state goes after the frame
	u32 m_slot_state[SLOTS][SLOT_WORDS - FIRST_STATE];
	s16 m_buffer[2][FRAME * 2];
	u32 m_buffer_read, m_buffer_count;

	void map(address_map &map) ATTR_COLD;
	void fm_map(address_map &map) ATTR_COLD;

	u16 ac97_r(offs_t offset);
	void ac97_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	void ac97_execute();
	u32 status_r();
	void status_w(offs_t offset, u32 data, u32 mem_mask = ~0);
	void mode_w(offs_t offset, u32 data, u32 mem_mask = ~0);
	void config_w(offs_t offset, u32 data, u32 mem_mask = ~0);

	bool running() const { return BIT(m_mode, 0) && BIT(m_config, 0); }
	void update_running(bool before);
	void update_irq();
	void begin_frame();
	void end_frame();
	void play_slot(u32 (&reg)[SLOT_WORDS], s64 *left, s64 *right);
	TIMER_CALLBACK_MEMBER(next_frame);
};

DECLARE_DEVICE_TYPE(YMF740C, ymf740c_device)

#endif // MAME_BUS_PCI_YMF740C_H
