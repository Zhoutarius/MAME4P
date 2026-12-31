// license:BSD-3-Clause
// copyright-holders:Alex Marshall,nimitz,austere
#ifndef MAME_SOUND_ICS2115_H
#define MAME_SOUND_ICS2115_H

#pragma once

#include <vector>


//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// ======================> ics2115_device

class ics2115_device : public device_t, public device_sound_interface, public device_memory_interface
{
public:
	static constexpr feature_type imperfect_features() { return feature::SOUND; } // noise format, DMA, MIDI and emulation modes are missing

	// construction/destruction
	ics2115_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	auto irq() { return m_irq_cb.bind(); }

	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);

	// 16-bit read / write handlers (when /IOCS16 is low)
	u16 word_r(offs_t offset, u16 mem_mask);
	void word_w(offs_t offset, u16 data, u16 mem_mask);
	TIMER_CALLBACK_MEMBER(timer_cb);

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_clock_changed() override;

	// device_sound_interface overrides
	virtual void sound_stream_update(sound_stream &stream) override;

	// device_memory_interface configuration
	virtual space_config_vector memory_space_config() const override;

	address_space_config m_data_config;

private:
	static constexpr u16 revision = 0x1;

	struct ics2115_voice {
		struct {
			u32 acc, start, end; // address counters (20.9 fixed point, shifted left by 3)
			u16 fc;              // frequency (6.9 fixed point)
			u8 saddr;
		} osc;

		struct {
			s32 add;
			s32 start, end;
			s32 acc;             // logarithm of the volume, 26 bits
			u16 regacc;
			u8 incr;
			u8 pan, mode;
		} vol;

		union {
			struct {
				u8 ulaw       : 1;   // compressed sample format
				u8 sixteenbit : 1;   // 16 bit sample format, 8 bit linear if neither is set
				u8            : 1;
				u8 loop       : 1;   // loop enable
				u8 loop_bidir : 1;   // bi-directional loop enable
				u8 irq        : 1;   // enable IRQ generation
				u8 invert     : 1;   // invert direction
				u8 irq_pending: 1;   // (read only?) IRQ pending
				// IRQ on variable?
			} bitflags;
			u8 value;
		} osc_conf;

		union {
			struct {
				u8 done       : 1;   // indicates ramp has stopped
				u8 stop       : 1;   // stops the ramp
				u8 rollover   : 1;   // set by software, cleared when the ramp reaches its end
				u8 loop       : 1;   // loop enable
				u8 loop_bidir : 1;   // bi-directional loop enable
				u8 irq        : 1;   // enable IRQ generation
				u8 invert     : 1;   // invert direction
				u8 irq_pending: 1;   // (read only?) IRQ pending
				// noenvelope == (done | stop)
			} bitflags;
			u8 value;
		} vol_ctrl;

		union {
			struct {
				u8 done       : 1;   // sample has ended
				u8 stop       : 1;   // keyed off
				u8            : 6;
			} bitflags;
			u8 value;
		} osc_ctrl;

		bool osc_irq, vol_irq; // latched until the voice is reported in register 0x0f

		u16 regs[0x20]; // channel registers
		bool playing() const { return !osc_ctrl.bitflags.done && !osc_ctrl.bitflags.stop; }
		bool ramping() const { return !vol_ctrl.bitflags.done && !vol_ctrl.bitflags.stop; }
		void update_ramp_step(const u32 (&volinc_frac)[32]);
		bool update_volume_envelope();
		bool update_oscillator();
		u32 samples_to_irq() const;
	};

	struct ics2115_timer {
		u8 scale, preset;
		emu_timer *timer;
	};

	// internal register helper functions
	u16 reg_read();
	void reg_write(u16 data, u16 mem_mask);
	void restart_timer(int timer);
	void acknowledge_timer(int timer);
	void keyon();
	void recalc_irq();
	int find_irq_voice() const;
	void schedule_voice_irq();
	TIMER_CALLBACK_MEMBER(voice_irq_cb);

	// stream helper functions
	bool fill_output(ics2115_voice& voice, int samples);
	s32 get_sample(ics2115_voice& voice);
	u8 read_sample(ics2115_voice& voice, u32 addr) { return m_cache.read_byte((voice.osc.saddr << 20) | (addr & 0xfffff)); }

	sound_stream *m_stream;

	// internal state
	memory_access<24, 0, 0, ENDIANNESS_LITTLE>::cache m_cache;
	required_region_ptr<u8> m_rom;
	devcb_write_line m_irq_cb;

	s16 m_ulaw[256];
	u16 m_volume[4096];
	u32 m_volinc_frac[32];

	ics2115_voice m_voice[32];
	ics2115_timer m_timer[2];
	emu_timer *m_voice_irq_timer;
	std::vector<s32> m_mix[2];

	u8 m_active_osc;
	u8 m_osc_select;
	u8 m_reg_select;
	u8 m_irq_enabled;    // voice interrupt gate
	u8 m_irq_pending;    // timers that have fired
	u8 m_timer_irq;      // timers that have fired with their interrupt enabled
	u8 m_last_irq_voice;
	u8 m_sys_ctrl;
	bool m_irq_on;

	u16 m_regs[0x40] = { }; // global registers
};


// device type definition
DECLARE_DEVICE_TYPE(ICS2115, ics2115_device)

#endif // MAME_SOUND_ICS2115_H
