// license:BSD-3-Clause
// copyright-holders:Ville Linde
/* Ricoh RF5C400 emulator */

#ifndef MAME_SOUND_RF5C400_H
#define MAME_SOUND_RF5C400_H

#pragma once

#include "dirom.h"

//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************


// ======================> rf5c400_device

class rf5c400_device : public device_t,
					   public device_sound_interface,
					   public device_rom_interface<25, 1, 0, ENDIANNESS_LITTLE>
{
public:
	static constexpr feature_type imperfect_features() { return feature::SOUND; } // unemulated and/or unverified effects and envelopes

	rf5c400_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	// Volume and envelope scales, filter, chorus and reverb as worked out from the sound program of the
	// Konami Cobra and NWK-TR games, and from a recording of a real board.  Off by default: the older
	// tables were adjusted to the other games by ear.
	void set_detailed(bool state) { m_detailed = state; }

	uint16_t rf5c400_r(offs_t offset, uint16_t mem_mask = ~0);
	void rf5c400_w(offs_t offset, uint16_t data, uint16_t mem_mask = ~0);

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;
	virtual void device_clock_changed() override;
	virtual void device_post_load() override;

	// sound stream update overrides
	virtual void sound_stream_update(sound_stream &stream) override;

	// device_rom_interface overrides
	virtual void rom_bank_pre_change() override;

private:
	struct rf5c400_channel
	{
		rf5c400_channel() { }

		uint16_t startH = 0;
		uint16_t startL = 0;
		uint16_t freq = 0;
		uint16_t endL = 0;
		uint16_t endHloopH = 0;
		uint16_t loopL = 0;
		uint16_t pan = 0;
		uint16_t effect = 0;
		uint16_t volume = 0;

		uint16_t attack = 0;
		uint16_t decay = 0;
		uint16_t release = 0;

		uint16_t cutoff = 0;
		float filter[2] = { 0.0f, 0.0f };

		uint64_t pos = 0;
		uint64_t step = 0;
		uint16_t keyon = 0;

		uint8_t env_phase = 0;
		double env_level = 0.0;
		double env_step = 0.0;
		double env_scale = 0.0;
	};

	class envelope_tables
	{
	public:
		envelope_tables();
		void init(uint32_t clock);
		double ar(rf5c400_channel const &chan) const { return m_ar[decode80(chan.attack >> 8)]; }
		double dr(rf5c400_channel const &chan) const { return m_dr[decode80(chan.decay >> 8)]; }
		double rr(rf5c400_channel const &chan) const { return m_rr[decode80(chan.release >> 8)]; }
	private:
		static constexpr uint8_t decode80(uint8_t val) { return (val & 0x80) ? ((val & 0x7f) + 0x1f) : val; }
		double m_ar[0x9f];
		double m_dr[0x9f];
		double m_rr[0x9f];
	};

	uint8_t decode80(uint8_t val);

	sound_stream *m_stream;

	envelope_tables m_env_tables;

	rf5c400_channel m_channels[32];

	uint16_t m_rf5c400_status = 0;
	uint32_t m_ext_mem_address = 0;
	uint16_t m_ext_mem_data = 0;
	uint16_t m_req_channel;

	// Detailed model
	static constexpr unsigned BLOCK_SIZE = 64;          // samples that are rendered at a time
	static constexpr unsigned CHORUS_SIZE = 0x8000;
	static constexpr unsigned ECHO_SIZE = 0x1000;
	static constexpr unsigned REVERB_DELAY_SIZE = 0x8000;
	static constexpr unsigned ALLPASS_SIZE = 0x800;
	static constexpr unsigned COMBS = 4;
	static constexpr unsigned COMB_SIZE = 0x2000;

	void update_detailed(sound_stream &stream);
	void render_channel(rf5c400_channel &channel, int samples, float *left, float *right, float *chorus, float *reverb);
	void render_effects(int samples, float *left, float *right, float *chorus, float *reverb);
	void update_reverb_settings();

	bool m_detailed = false;
	uint16_t m_effect_regs[0x40]{};
	std::unique_ptr<float []> m_attenuation;            // for volume, pan and effect sends
	std::unique_ptr<float []> m_cutoff;                 // for the low-pass filter: tan(pi * frequency / sample rate)

	int32_t m_effect_tail = 0;                          // samples until the effects have died away
	uint32_t m_effect_pos = 0;                          // where all delay lines are written
	std::unique_ptr<float []> m_chorus_line;
	uint32_t m_lfo_phase[2]{};
	std::unique_ptr<float []> m_echo_line;              // two, one after the other
	std::unique_ptr<float []> m_reverb_delay;           // delays the input
	std::unique_ptr<float []> m_allpass_line;           // two, one after the other
	std::unique_ptr<float []> m_comb_line;              // COMBS of them, one after the other
	float m_reverb_input[3][2]{};                       // state of the low-pass filters in front of the reverb

	// derived from the registers
	float m_reverb_feedback = 0.0f;
	uint32_t m_reverb_predelay = 0;
	float m_reverb_prefilter[2]{ 1.0f, 1.0f };
};

DECLARE_DEVICE_TYPE(RF5C400, rf5c400_device)

#endif // MAME_SOUND_RF5C400_H
