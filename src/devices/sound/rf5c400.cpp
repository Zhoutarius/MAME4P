// license:BSD-3-Clause
// copyright-holders:Ville Linde
/*
    Ricoh RF5C400 emulator

    Written by Ville Linde
    Improvements by the hoot development team

    There is no documentation for this chip.  The detailed model (see
    set_detailed) goes by the sound program of the Konami Cobra, NWK-TR and
    Hornet games, which is a GS compatible synthesiser: what it writes for
    well-known GS settings tells what the registers mean.  The numbers come
    from recordings of the line output of two real boards, running Racing Jam:
    Chapter II and Gradius IV.  Over the first minute of Gradius IV (a jingle,
    the title music and the demo), both the sum and the difference of the two
    channels are within 1 to 2 dB of the board in all parts of the spectrum.

    - Volumes, pan and effect sends are attenuations, with 16 steps for a
      factor of 2 (6 dB).  The program has a table with the same 256 steps for
      the volume of the music, which it scales outside of this chip.  With
      them the centre of its pan table is at -3 dB, and a GS volume of 64 at
      -12 dB, as they should be.

    - Samples are interpolated linearly.

    - Attack and release times are a number from 1 to 31, or 32 times that
      number if bit 7 is set: the program goes on with 0x81 after 0x1f.  Both
      are exponential.  An attack of 0x8a gains 66 dB per second and takes
      0.86 seconds.  The end of a release is a bit faster, as if it went for a
      level of -1/128.
      TODO: the times of the release that were measured (see release_samples)
      aren't quite proportional to the number, and only one attack was.

    - Channel register 0x10 has the cutoff of the low-pass filter in bits 0 to
      9, from 0 for open to 0x34f, and its resonance in bits 10 to 15.  It has
      two poles (12 dB per octave) with a Q of about 0.7 without resonance.
      The register is proportional to its time constant: 0x14 is 13.5 kHz and
      0x43 is 3.2 kHz.
      TODO: the scale is less certain above 0x43, the recording has no such
      sound on its own.  The one resonance that was found in a game is 0x1c, in
      Gradius IV, where the Q is about 1.4.  The scale is a guess.

    - Chorus: both channels read the delay line at an offset that an LFO
      changes.  It is subtracted from the left channel and added to the right
      one, so that nothing of it is left in their sum.
        0x22, 0x24  end of the delay for either channel.  The program sets the
                    second one 1 lower, but the delays are the same (1025
                    samples for 0xa041 and 0xa040).
        0x23        start of the delay.  The program subtracts 2 for each step
                    of the depth, so that must be how far the LFO goes.
        0x2c        level (0x1000 = 1)
        0x2e, 0x30  LFO rate, the GS setting as it is.  TODO: unit unverified
        0x2f, 0x31  LFO depth, 32 for each step of the GS setting

    - Reverb: comparing the sum of the two channels of the Gradius IV board, or
      what is in it of the sound without effects, with their difference gives
      the response of the effects, and it has few enough echoes to take it
      apart.  The reverb is a delay, two all-pass filters and four comb filters
      with one output for either channel (a Schroeder reverb).  After removing
      these from the response, only noise is left.
        0x20        time, 0 to 23 for GS settings from 0 to 127.  It is the
                    feedback of the comb filters: 0.59 for 5, 0.77 for 11 and
                    0.83 for 14, or 1.2, 2.3 and 3.1 seconds.
        0x21        end of the delay: 0x5e25 Room 1 and 2, 0x6799 Room 3 and
                    Hall 1, 0x6429 Hall 2, 0x7000 Plate, 0x8000 Delay, 0x9000
                    Panning Delay
        0x2b        level (0x1000 = 1)
        0x32        low-pass filter in front of the reverb, 0 to 7, for each of
                    its two poles
        0x27        level of the chorus in the reverb
      The chorus also makes a few echoes of its own, with a constant level.
      Those on the left are of the sound plus the chorus, those on the right of
      the sound minus the chorus.
      TODO: only the first two types were measured.  The two delays probably
      have feedback of their own.
*/

#include "emu.h"
#include "rf5c400.h"

#include <algorithm>
#include <cmath>

namespace {

int volume_table[256];
double pan_table[256];

void init_static_tables()
{
	std::fill(std::begin(pan_table), std::end(pan_table), 0.0);

	// init volume/pan tables
	double max = 255.0;
	for (int i = 0; i < 256; i++) {
		volume_table[i] = uint16_t(max);
		max /= pow(10.0, double((4.5 / (256.0 / 16.0)) / 20));
	}
	for (int i = 0; i < 0x48; i++) {
		pan_table[i] = sqrt(double(0x47 - i)) / sqrt(double(0x47));
	}
}


// low-pass filter: sin(pi * cutoff frequency / sample rate) = CUTOFF_SCALE / register
constexpr float CUTOFF_SCALE = 15.5f;
constexpr float FILTER_DAMPING = 1.47f;     // 1 / Q without resonance
constexpr float RESONANCE_SCALE = 26.0f;    // steps for a factor of 2


/* PCM type */
enum
{
	TYPE_MASK       = 0x00C0,
	TYPE_16         = 0x0000,
	TYPE_8LOW       = 0x0040,
	TYPE_8HIGH      = 0x0080
};

/* envelope phase */
enum
{
	PHASE_NONE      = 0,
	PHASE_ATTACK,
	PHASE_DECAY,
	PHASE_RELEASE
};

} // anonymous namespace


// device type definition
DEFINE_DEVICE_TYPE(RF5C400, rf5c400_device, "rf5c400", "Ricoh RF5C400")


rf5c400_device::envelope_tables::envelope_tables()
{
	std::fill(std::begin(m_ar), std::end(m_ar), 0.0);
	std::fill(std::begin(m_dr), std::end(m_dr), 0.0);
	std::fill(std::begin(m_rr), std::end(m_rr), 0.0);
}

void rf5c400_device::envelope_tables::init(uint32_t clock)
{
	/* envelope parameter (experimental) */
	static constexpr double ENV_AR_SPEED    = 0.1;
	static constexpr int    ENV_MIN_AR      = 0x02;
	static constexpr int    ENV_MAX_AR      = 0x80;
	static constexpr double ENV_DR_SPEED    = 2.0;
	static constexpr int    ENV_MIN_DR      = 0x20;
	static constexpr int    ENV_MAX_DR      = 0x73;
	static constexpr double ENV_RR_SPEED    = 0.7;
	static constexpr int    ENV_MIN_RR      = 0x20;
	static constexpr int    ENV_MAX_RR      = 0x54;

	double r;

	// attack
	r = 1.0 / (ENV_AR_SPEED * (clock / 384));
	for (int i = 0; i < ENV_MIN_AR; i++)
		m_ar[i] = 1.0;
	for (int i = ENV_MIN_AR; i < ENV_MAX_AR; i++)
		m_ar[i] = r * (ENV_MAX_AR - i) / (ENV_MAX_AR - ENV_MIN_AR);
	for (int i = ENV_MAX_AR; i < 0x9f; i++)
		m_ar[i] = 0.0;

	// decay
	r = -5.0 / (ENV_DR_SPEED * (clock / 384));
	for (int i = 0; i < ENV_MIN_DR; i++)
		m_dr[i] = r;
	for (int i = ENV_MIN_DR; i < ENV_MAX_DR; i++)
		m_dr[i] = r * (ENV_MAX_DR - i) / (ENV_MAX_DR - ENV_MIN_DR);
	for (int i = ENV_MAX_DR; i < 0x9f; i++)
		m_dr[i] = 0.0;

	// release
	r = -5.0 / (ENV_RR_SPEED * (clock / 384));
	for (int i = 0; i < ENV_MIN_RR; i++)
		m_rr[i] = r;
	for (int i = ENV_MIN_RR; i < ENV_MAX_RR; i++)
		m_rr[i] = r * (ENV_MAX_RR - i) / (ENV_MAX_RR - ENV_MIN_RR);
	for (int i = ENV_MAX_RR; i < 0x9f; i++)
		m_rr[i] = 0.0;
}


//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  rf5c400_device - constructor
//-------------------------------------------------

rf5c400_device::rf5c400_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, RF5C400, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, device_rom_interface(mconfig, *this)
	, m_stream(nullptr)
	, m_env_tables()
{
}



//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void rf5c400_device::device_start()
{
	init_static_tables();
	m_env_tables.init(clock());

	// init channel info
	for (rf5c400_channel &chan : m_channels)
	{
		chan.startH = 0;
		chan.startL = 0;
		chan.freq = 0;
		chan.endL = 0;
		chan.endHloopH = 0;
		chan.loopL = 0;
		chan.pan = 0;
		chan.effect = 0;
		chan.volume = 0;
		chan.attack = 0;
		chan.decay = 0;
		chan.release = 0;
		chan.pos = 0;
		chan.step = 0;
		chan.keyon = 0;
		chan.env_phase = PHASE_NONE;
		chan.env_level = 0.0;
		chan.env_step = 0.0;
		chan.env_scale = 1.0;
	}

	m_req_channel = 0;

	save_item(NAME(m_rf5c400_status));
	save_item(NAME(m_ext_mem_address));
	save_item(NAME(m_ext_mem_data));
	save_item(NAME(m_req_channel));

	save_item(STRUCT_MEMBER(m_channels, startH));
	save_item(STRUCT_MEMBER(m_channels, startL));
	save_item(STRUCT_MEMBER(m_channels, freq));
	save_item(STRUCT_MEMBER(m_channels, endL));
	save_item(STRUCT_MEMBER(m_channels, endHloopH));
	save_item(STRUCT_MEMBER(m_channels, loopL));
	save_item(STRUCT_MEMBER(m_channels, pan));
	save_item(STRUCT_MEMBER(m_channels, effect));
	save_item(STRUCT_MEMBER(m_channels, volume));
	save_item(STRUCT_MEMBER(m_channels, attack));
	save_item(STRUCT_MEMBER(m_channels, decay));
	save_item(STRUCT_MEMBER(m_channels, release));
	save_item(STRUCT_MEMBER(m_channels, cutoff));
	save_item(STRUCT_MEMBER(m_channels, pos));
	save_item(STRUCT_MEMBER(m_channels, step));
	save_item(STRUCT_MEMBER(m_channels, keyon));
	save_item(STRUCT_MEMBER(m_channels, env_phase));
	save_item(STRUCT_MEMBER(m_channels, env_level));
	save_item(STRUCT_MEMBER(m_channels, env_step));
	save_item(STRUCT_MEMBER(m_channels, env_scale));

	m_stream = stream_alloc(0, 4, clock() / 384);

	if (m_detailed)
	{
		m_attenuation = std::make_unique<float []>(0x100);
		for (int i = 0; i < 0x100; i++)
			m_attenuation[i] = (i < 0xff) ? exp2f(-i / 16.0f) : 0.0f;

		m_cutoff = std::make_unique<float []>(0x400);
		for (int i = 0; i < 0x400; i++)
		{
			float const x = CUTOFF_SCALE / std::max(i, 1);
			m_cutoff[i] = (x < 1.0f) ? tanf(asinf(x)) : 0.0f; // 0: open
		}

		m_chorus_line = make_unique_clear<float []>(CHORUS_SIZE);
		m_echo_line = make_unique_clear<float []>(2 * ECHO_SIZE);
		m_reverb_delay = make_unique_clear<float []>(REVERB_DELAY_SIZE);
		m_allpass_line = make_unique_clear<float []>(2 * ALLPASS_SIZE);
		m_comb_line = make_unique_clear<float []>(COMBS * COMB_SIZE);
		m_lfo_phase[1] = 0x40000000;
		update_reverb_settings();

		save_item(STRUCT_MEMBER(m_channels, filter));
		save_item(NAME(m_effect_regs));
		save_item(NAME(m_effect_tail));
		save_item(NAME(m_effect_pos));
		save_pointer(NAME(m_chorus_line), CHORUS_SIZE);
		save_item(NAME(m_lfo_phase));
		save_pointer(NAME(m_echo_line), 2 * ECHO_SIZE);
		save_pointer(NAME(m_reverb_delay), REVERB_DELAY_SIZE);
		save_pointer(NAME(m_allpass_line), 2 * ALLPASS_SIZE);
		save_pointer(NAME(m_comb_line), COMBS * COMB_SIZE);
		save_item(NAME(m_reverb_input));
	}
}

//-------------------------------------------------
//  device_post_load - device-specific post-load
//-------------------------------------------------

void rf5c400_device::device_post_load()
{
	if (m_detailed)
		update_reverb_settings();
}

//-------------------------------------------------
//  device_clock_changed - called if the clock
//  changes
//-------------------------------------------------

void rf5c400_device::device_clock_changed()
{
	m_env_tables.init(clock());
	m_stream->set_sample_rate(clock() / 384);
}

//-------------------------------------------------
//  sound_stream_update - handle a stream update
//-------------------------------------------------

void rf5c400_device::sound_stream_update(sound_stream &stream)
{
	if (m_detailed)
	{
		update_detailed(stream);
		return;
	}

	int i, ch;
	uint64_t start, end, loop;
	uint64_t pos;
	uint8_t vol, lvol, rvol, effect_lvol, effect_rvol, type;
	uint8_t env_phase;
	double env_level, env_step, env_rstep;

	for (ch=0; ch < 32; ch++)
	{
		rf5c400_channel *channel = &m_channels[ch];

		start = ((uint32_t)(channel->startH & 0xFF00) << 8) | channel->startL;
		end = ((uint32_t)(channel->endHloopH & 0xFF) << 16) | channel->endL;
		loop = ((uint32_t)(channel->endHloopH & 0xFF00) << 8) | channel->loopL;
		pos = channel->pos;
		vol = channel->volume & 0xFF;
		lvol = channel->pan & 0xFF;
		rvol = channel->pan >> 8;
		effect_lvol = channel->effect & 0xFF;
		effect_rvol = channel->effect >> 8;
		type = (channel->volume >> 8) & TYPE_MASK;

		env_phase = channel->env_phase;
		env_level = channel->env_level;
		env_step = channel->env_step;
		env_rstep = env_step * channel->env_scale;

		if (start == end)
		{
			// This occurs in pop'n music when trying to play a non-existent sample on the sound test menu
			continue;
		}

		for (i=0; i < stream.samples(); i++)
		{
			int16_t tmp;
			int32_t sample;

			if (env_phase == PHASE_NONE) break;

			tmp = read_word((pos>>16)<<1);
			switch ( type )
			{
				case TYPE_16:
					sample = tmp;
					break;
				case TYPE_8LOW:
					sample = (int16_t)(tmp << 8);
					break;
				case TYPE_8HIGH:
					sample = (int16_t)(tmp & 0xFF00);
					break;
				default:
					sample = 0;
					break;
			}

			if ( sample & 0x8000 )
			{
				sample ^= 0x7FFF;
			}

			env_level += env_rstep;
			switch (env_phase)
			{
			case PHASE_ATTACK:
				if (env_level >= 1.0)
				{
					env_phase = PHASE_DECAY;
					env_level = 1.0;
					if ((channel->decay & 0x0080) || (channel->decay == 0x100))
					{
						env_step = 0.0;
					}
					else
					{
						env_step = m_env_tables.dr(*channel);
					}
					env_rstep = env_step * channel->env_scale;
				}
				break;
			case PHASE_DECAY:
				if (env_level <= 0.0)
				{
					env_phase = PHASE_NONE;
					env_level = 0.0;
					env_step = 0.0;
					env_rstep = 0.0;
				}
				break;
			case PHASE_RELEASE:
				if (env_level <= 0.0)
				{
					env_phase = PHASE_NONE;
					env_level = 0.0;
					env_step = 0.0;
					env_rstep = 0.0;
				}
				break;
			}

			sample *= volume_table[vol];
			sample = (sample >> 9) * env_level;
			stream.add_int(0, i, sample * pan_table[lvol], 32768);
			stream.add_int(1, i, sample * pan_table[rvol], 32768);
			stream.add_int(2, i, sample * pan_table[effect_lvol], 32768);
			stream.add_int(3, i, sample * pan_table[effect_rvol], 32768);

			pos += channel->step;
			if ((pos>>16) > end)
			{
				pos -= loop<<16;
				pos &= 0xFFFFFF0000ULL;

				if (pos < (start<<16))
				{
					// This case only shows up in Firebeat games from what I could tell.
					// The loop value will be higher than the actual buffer size.
					// This is used when DMAs will be overwriting the current buffer.
					// It expects the buffer to be looped without any additional commands.
					pos = start<<16;
				}
			}

		}
		channel->pos = pos;

		channel->env_phase = env_phase;
		channel->env_level = env_level;
		channel->env_step = env_step;
	}
}

void rf5c400_device::rom_bank_pre_change()
{
	m_stream->update();
}


/*****************************************************************************
    DETAILED MODEL
*****************************************************************************/

namespace {

// the level that an attack starts with, and the part of its level that it gains with every sample
constexpr double ATTACK_START = 1.0 / 709.0;

double attack_step(uint8_t rate)
{
	int32_t const time = (rate & 0x80) ? ((rate & 0x7f) * 32) : rate;
	return 1.0 / (std::max(time, 1) * 18.1);
}

// samples that a released note takes to get 8.7 dB quieter (a factor of e)
constexpr double RELEASE_END = -1.0 / 128.0;

double release_samples(uint8_t rate)
{
	if (!(rate & 0x80))
		return std::max<int32_t>(rate, 1) * 27.0;

	// measured, and straight lines in between
	static constexpr struct { int32_t rate; double samples; } TIMES[] = {
			{ 0x00, 5400.0 }, { 0x02, 5800.0 }, { 0x0c, 7700.0 }, { 0x11, 14700.0 }, { 0x1b, 23300.0 }, { 0x34, 33300.0 }, { 0x7f, 63300.0 } };
	int32_t const number = rate & 0x7f;
	unsigned i = 1;
	while (number > TIMES[i].rate)
		i++;
	double const fraction = double(number - TIMES[i - 1].rate) / (TIMES[i].rate - TIMES[i - 1].rate);
	return TIMES[i - 1].samples + ((TIMES[i].samples - TIMES[i - 1].samples) * fraction);
}

// approximates sin(2 * pi * phase / 2^32)
inline float lfo_value(uint32_t phase)
{
	float const x = int32_t(phase) * (1.0f / 2147483648.0f);
	return 4.0f * x * (1.0f - fabsf(x));
}

} // anonymous namespace


//-------------------------------------------------
//  update_detailed - render samples in blocks
//-------------------------------------------------

void rf5c400_device::update_detailed(sound_stream &stream)
{
	for (int done = 0; done < stream.samples(); )
	{
		int const samples = std::min<int>(stream.samples() - done, BLOCK_SIZE);
		float left[BLOCK_SIZE] = { };
		float right[BLOCK_SIZE] = { };
		float chorus[BLOCK_SIZE] = { };
		float reverb[BLOCK_SIZE] = { };

		for (rf5c400_channel &channel : m_channels)
		{
			if (channel.env_phase != PHASE_NONE)
				render_channel(channel, samples, left, right, chorus, reverb);
		}

		render_effects(samples, left, right, chorus, reverb);

		for (int i = 0; i < samples; i++)
		{
			stream.put(0, done + i, left[i]);
			stream.put(1, done + i, right[i]);
			stream.put(2, done + i, 0);
			stream.put(3, done + i, 0);
		}
		done += samples;
	}
}


//-------------------------------------------------
//  render_channel - add the output of a channel,
//  and what it sends to the effects
//-------------------------------------------------

void rf5c400_device::render_channel(rf5c400_channel &channel, int samples, float *left, float *right, float *chorus, float *reverb)
{
	uint32_t const start = (uint32_t(channel.startH & 0xff00) << 8) | channel.startL;
	uint32_t const end = (uint32_t(channel.endHloopH & 0x00ff) << 16) | channel.endL;
	uint32_t const loop = (uint32_t(channel.endHloopH & 0xff00) << 8) | channel.loopL;
	uint16_t const type = (channel.volume >> 8) & TYPE_MASK;
	if (start == end)
		return;

	float const volume = m_attenuation[channel.volume & 0xff] * (0.5f / 32768.0f);
	float const left_volume = m_attenuation[channel.pan & 0xff];
	float const right_volume = m_attenuation[channel.pan >> 8];
	float const chorus_volume = m_attenuation[channel.effect >> 8];
	float const reverb_volume = m_attenuation[channel.effect & 0xff];

	// two-pole low-pass filter
	float const g = m_cutoff[channel.cutoff & 0x3ff];
	float const damping = FILTER_DAMPING * exp2f(-float(channel.cutoff >> 10) / RESONANCE_SCALE);
	float const a1 = 1.0f / (1.0f + (g * (g + damping)));
	float const a2 = g * a1;
	float const a3 = g * a2;

	auto const fetch =
			[this, type] (uint32_t address) -> float
			{
				int32_t sample = int16_t(read_word(address << 1));
				switch (type)
				{
					case TYPE_16:                               break;
					case TYPE_8LOW:  sample = int16_t(sample << 8);  break;
					case TYPE_8HIGH: sample = int16_t(sample & 0xff00); break;
					default:         sample = 0;                break;
				}
				return (sample < 0) ? (sample ^ 0x7fff) : sample;   // sign and magnitude
			};

	uint32_t address = ~uint32_t(0);
	float sample0 = 0.0f, sample1 = 0.0f;

	for (int i = 0; i < samples; i++)
	{
		// interpolate between two samples
		uint32_t const new_address = channel.pos >> 16;
		if (new_address != address)
		{
			sample0 = (new_address == (address + 1)) ? sample1 : fetch(new_address);
			address = new_address;
			uint32_t const next = (address < end) ? (address + 1) : std::max((end + 1 - loop) & 0xffffff, start);
			sample1 = fetch(next);
		}
		float sample = sample0 + ((sample1 - sample0) * float(channel.pos & 0xffff) * (1.0f / 65536.0f));

		if (g != 0.0f)
		{
			float const high = sample - channel.filter[1];
			float const band = (a1 * channel.filter[0]) + (a2 * high);
			sample = channel.filter[1] + (a2 * channel.filter[0]) + (a3 * high);
			channel.filter[0] = (2.0f * band) - channel.filter[0];
			channel.filter[1] = (2.0f * sample) - channel.filter[1];
		}
		else
		{
			channel.filter[0] = 0.0f;
			channel.filter[1] = sample;
		}

		if (channel.env_phase == PHASE_ATTACK)
		{
			channel.env_level += channel.env_level * channel.env_step;
			if (channel.env_level >= 1.0)
			{
				channel.env_phase = PHASE_DECAY;
				channel.env_level = 1.0;
				channel.env_step = ((channel.decay & 0x0080) || (channel.decay == 0x100)) ? 0.0 : m_env_tables.dr(channel);
			}
		}
		else
		{
			channel.env_level += (channel.env_phase == PHASE_RELEASE) ? ((channel.env_level - RELEASE_END) * channel.env_step) : channel.env_step;
			if (channel.env_level <= 1.0 / 65536.0)
			{
				channel.env_phase = PHASE_NONE;
				channel.env_level = 0.0;
				channel.env_step = 0.0;
				return;
			}
		}

		float const out = sample * volume * float(channel.env_level);
		left[i] += out * left_volume;
		right[i] += out * right_volume;
		chorus[i] += out * chorus_volume;
		reverb[i] += out * reverb_volume;

		channel.pos += channel.step;
		if ((channel.pos >> 16) > end)
		{
			channel.pos = (channel.pos - (uint64_t(loop) << 16)) & 0xffffffffffULL;
			channel.pos = std::max(channel.pos, uint64_t(start) << 16);
		}
	}
}


//-------------------------------------------------
//  render_effects - add chorus and reverb
//-------------------------------------------------

void rf5c400_device::render_effects(int samples, float *left, float *right, float *chorus, float *reverb)
{
	// nothing to do when everything has died away
	for (int i = 0; i < samples; i++)
	{
		if ((chorus[i] != 0.0f) || (reverb[i] != 0.0f))
		{
			m_effect_tail = m_stream->sample_rate() * 10;
			break;
		}
	}
	if (m_effect_tail <= 0)
		return;
	m_effect_tail -= samples;
	if (m_effect_tail <= 0)
	{
		std::fill_n(m_chorus_line.get(), CHORUS_SIZE, 0.0f);
		std::fill_n(m_echo_line.get(), 2 * ECHO_SIZE, 0.0f);
		std::fill_n(m_reverb_delay.get(), REVERB_DELAY_SIZE, 0.0f);
		std::fill_n(m_allpass_line.get(), 2 * ALLPASS_SIZE, 0.0f);
		std::fill_n(m_comb_line.get(), COMBS * COMB_SIZE, 0.0f);
		std::fill_n(&m_reverb_input[0][0], 3 * 2, 0.0f);
		return;
	}

	float const chorus_level = m_effect_regs[0x2c] * (1.0f / 4096.0f);
	float const chorus_to_reverb = m_effect_regs[0x27] * (1.0f / 4096.0f);
	float const reverb_level = m_effect_regs[0x2b] * (1.0f / 4096.0f);
	float const delay[2] = { float(uint16_t(m_effect_regs[0x22] - m_effect_regs[0x23])), float(uint16_t(m_effect_regs[0x24] - m_effect_regs[0x23] + 1)) };
	float const depth[2] = { m_effect_regs[0x2f] * (1.0f / 16.0f), m_effect_regs[0x31] * (1.0f / 16.0f) };
	uint32_t const rate[2] = { uint32_t(m_effect_regs[0x2e]) << 14, uint32_t(m_effect_regs[0x30]) << 14 };

	// echoes of the chorus: three for either channel, the last one goes back to the start
	static constexpr struct { uint16_t delay; float level; } ECHOES[2][3] = {
			{ { 1612, 2.00f }, { 2196, 2.48f }, { 3346, 3.84f } },
			{ { 1918, 1.44f }, { 2295, 2.40f }, { 2904, 5.36f } } };
	static constexpr float ECHO_FEEDBACK = -0.16f;
	static constexpr float ECHO_SEND = 1.0f / 32.0f; // constant, measured with 0x27 at 0xe0 and 0x6e0

	static constexpr struct { uint16_t length; float level; } ALLPASS[2] = { { 974, 0.7f }, { 1219, 0.6f } };
	static constexpr struct { uint16_t length, output[2]; } COMB[COMBS] = {
			{ 2979, { 1102, 2198 } },
			{ 3361, { 5776, 4931 } },
			{ 3992, { 4439, 3534 } },
			{ 4673, { 2609, 2003 } } };
	static constexpr float COMB_LEVEL = 0.172f;

	for (int i = 0; i < samples; i++)
	{
		// chorus
		m_chorus_line[m_effect_pos % CHORUS_SIZE] = chorus[i];
		float out[2];
		for (int side = 0; side < 2; side++)
		{
			float const offset = std::clamp(delay[side] + (depth[side] * lfo_value(m_lfo_phase[side])), 0.0f, float(CHORUS_SIZE - 2));
			m_lfo_phase[side] += rate[side];
			uint32_t const whole = uint32_t(offset);
			float const newer = m_chorus_line[(m_effect_pos - whole) % CHORUS_SIZE];
			float const older = m_chorus_line[(m_effect_pos - whole - 1) % CHORUS_SIZE];
			out[side] = newer + ((older - newer) * (offset - float(whole)));
		}
		left[i] -= out[0] * chorus_level;
		right[i] += out[1] * chorus_level;

		// low-pass filters in front of the reverb
		float const input[3] = { (chorus[i] + out[1]) * ECHO_SEND, (chorus[i] - out[0]) * ECHO_SEND, reverb[i] + ((out[0] + out[1]) * 0.5f * chorus_to_reverb) };
		for (int j = 0; j < 3; j++)
		{
			m_reverb_input[j][0] += (input[j] - m_reverb_input[j][0]) * m_reverb_prefilter[0];
			m_reverb_input[j][1] += (m_reverb_input[j][0] - m_reverb_input[j][1]) * m_reverb_prefilter[1];
		}

		// echoes of the chorus
		float wet[2] = { 0.0f, 0.0f };
		for (int side = 0; side < 2; side++)
		{
			float *const line = &m_echo_line[side * ECHO_SIZE];
			line[m_effect_pos % ECHO_SIZE] = m_reverb_input[side][1] + (line[(m_effect_pos - ECHOES[side][2].delay) % ECHO_SIZE] * ECHO_FEEDBACK);
			for (auto const &echo : ECHOES[side])
				wet[side] += line[(m_effect_pos - echo.delay) % ECHO_SIZE] * echo.level;
		}

		// the reverb itself: a delay, two all-pass filters
		m_reverb_delay[m_effect_pos % REVERB_DELAY_SIZE] = m_reverb_input[2][1];
		float value = m_reverb_delay[(m_effect_pos - m_reverb_predelay) % REVERB_DELAY_SIZE];
		for (int j = 0; j < 2; j++)
		{
			float *const line = &m_allpass_line[j * ALLPASS_SIZE];
			float const delayed = line[(m_effect_pos - ALLPASS[j].length) % ALLPASS_SIZE];
			value += delayed * ALLPASS[j].level;
			line[m_effect_pos % ALLPASS_SIZE] = value;
			value = delayed - (value * ALLPASS[j].level);
		}

		// and four comb filters side by side, with an output for either channel
		for (unsigned j = 0; j < COMBS; j++)
		{
			float *const line = &m_comb_line[j * COMB_SIZE];
			line[m_effect_pos % COMB_SIZE] = value + (line[(m_effect_pos - COMB[j].length) % COMB_SIZE] * m_reverb_feedback);
			for (int side = 0; side < 2; side++)
				wet[side] += line[(m_effect_pos - COMB[j].output[side]) % COMB_SIZE] * COMB_LEVEL;
		}

		left[i] += wet[0] * reverb_level;
		right[i] += wet[1] * reverb_level;

		m_effect_pos++;
	}
}


//-------------------------------------------------
//  update_reverb_settings - work out the reverb
//  from its registers
//-------------------------------------------------

void rf5c400_device::update_reverb_settings()
{
	m_reverb_feedback = 1.0f - exp2f(-(float(m_effect_regs[0x20] & 0xff) + 3.9f) / 7.0f);
	m_reverb_predelay = std::clamp<int32_t>(m_effect_regs[0x21] - 0x5e25, 0, REVERB_DELAY_SIZE - 1);
	for (int i = 0; i < 2; i++)
		m_reverb_prefilter[i] = exp2f(-0.425f * float((m_effect_regs[0x32] >> (i * 4)) & 0x0f));
}

/*****************************************************************************/

uint16_t rf5c400_device::rf5c400_r(offs_t offset, uint16_t mem_mask)
{
	if (offset < 0x400)
	{
		//osd_printf_debug("%s:rf5c400_r: %08X, %08X\n", machine().describe_context(), offset, mem_mask);

		switch(offset)
		{
			case 0x00:
			{
				return m_rf5c400_status;
			}

			case 0x04:      // unknown read
			{
				return 0;
			}

			case 0x09:      // position read?
			{
				// The game will always call rf5c400_w 0x08 with a channel number and some other value before reading this register.
				// The call to rf5c400_w 0x08 contains additional information, potentially what information it's expecting to be returned here.
				// This implementation assumes all commands want the same information as command 6.
				m_stream->update();

				rf5c400_channel* channel = &m_channels[m_req_channel];
				if (channel->env_phase == PHASE_NONE)
				{
					return 0;
				}

				// pop'n music's SPU program expects to read this register 6 times with the same value between every read before it will send the next DMA request.
				//
				// This register is polled while a streaming BGM is being played.
				// For pop'n music specifically, the game starts off by reading 0x200000 into 0x00780000 - 0x00880000.
				// When 2xxx is found (pos - start = 0x00080000), it will trigger the next DMA of 0x100000 overwriting 0x00780000 - 0x00800000, and continues polling the register until it reads 1xxx next.
				// When 1xxx is found (pos - start = 0x00040000), it will trigger the next DMA of 0x100000 overwriting 0x00800000 - 0x00880000, and continues polling the register until it reads 2xxx next.
				// ... repeat until song is finished, alternating between 2xxx and 1xxx ...
				// This ends up so that it'll always be buffering new sample data into the sections of memory that aren't being used.
				auto start = ((uint32_t)(channel->startH & 0xFF00) << 8) | channel->startL;
				auto ch_offset = (channel->pos >> 16) - start;
				return ch_offset >> 6;
			}

			case 0x13:      // memory read
			{
				return read_word(m_ext_mem_address<<1);
			}

			default:
			{
				//osd_printf_debug("%s:rf5c400_r: %08X, %08X\n", machine().describe_context(), offset, mem_mask);
				return 0;
			}
		}
	}
	else
	{
		//int ch = (offset >> 5) & 0x1f;
		int reg = (offset & 0x1f);

		switch (reg)
		{
		case 0x0F:      // unknown read
			return 0;

		default:
			return 0;
		}
	}
}

void rf5c400_device::rf5c400_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	// the sample memory can be written to without affecting what is playing
	if (m_detailed && ((offset < 0x11) || (offset > 0x14)))
		m_stream->update();

	if (offset < 0x400)
	{
		if (m_detailed && (offset >= 0x20) && (offset < std::size(m_effect_regs)))
		{
			m_effect_regs[offset] = data;
			update_reverb_settings();
		}

		switch(offset)
		{
			case 0x00:
			{
				m_rf5c400_status = data;
				break;
			}

			case 0x01:      // channel control
			{
				int ch = data & 0x1f;
				switch ( data & 0x60 )
				{
					case 0x60:
						m_channels[ch].pos =
							((uint32_t)(m_channels[ch].startH & 0xFF00) << 8) | m_channels[ch].startL;
						m_channels[ch].pos <<= 16;

						m_channels[ch].env_phase = PHASE_ATTACK;
						m_channels[ch].env_level = 0.0;
						m_channels[ch].env_step  = m_env_tables.ar(m_channels[ch]);
						if (m_detailed)
						{
							std::fill(std::begin(m_channels[ch].filter), std::end(m_channels[ch].filter), 0.0f);
							m_channels[ch].env_level = (m_channels[ch].attack & 0x00ff) ? ATTACK_START : 1.0;
							m_channels[ch].env_step = (m_channels[ch].attack & 0x00ff) ? attack_step(m_channels[ch].attack >> 8) : 0.0;
						}
						break;
					case 0x40:
						if (m_channels[ch].env_phase != PHASE_NONE)
						{
							m_channels[ch].env_phase = PHASE_RELEASE;
							if (m_channels[ch].release & 0x0080)
							{
								m_channels[ch].env_step = 0.0;
							}
							else
							{
								m_channels[ch].env_step = m_detailed ? (-1.0 / release_samples(m_channels[ch].release >> 8)) : m_env_tables.rr(m_channels[ch]);
							}
						}
						break;
					default:
						m_channels[ch].env_phase = PHASE_NONE;
						m_channels[ch].env_level = 0.0;
						m_channels[ch].env_step  = 0.0;
						break;
				}
				break;
			}

			case 0x08:
			{
				// There's some other data stuffed in the upper bits beyond the channel: data >> 5
				// The other data might be some kind of register or command. I've seen 0, 4, 5, and 6.
				// Firebeat uses 6 when polling rf5c400_r 0x09.
				m_req_channel = data & 0x1f;
				break;
			}

			case 0x09:      // relative to env attack (0x0c00/ 0x1c00/ 0x1e00)

			case 0x11:      // memory r/w address, bits 15 - 0
			{
				m_ext_mem_address &= ~0xffff;
				m_ext_mem_address |= data;
				break;
			}
			case 0x12:      // memory r/w address, bits 23 - 16
			{
				m_ext_mem_address &= 0xffff;
				m_ext_mem_address |= (uint32_t)(data) << 16;
				break;
			}
			case 0x13:      // memory write data
			{
				m_ext_mem_data = data;
				break;
			}

			case 0x14:      // memory write
			{
				if ((data & 0x3) == 3)
				{
					this->space().write_word(m_ext_mem_address << 1, m_ext_mem_data);
				}
				break;
			}

			case 0x21:      // reverb(character).w
			case 0x32:      // reverb(pre-lpf).w
			case 0x2B:      // reverb(level).w
			case 0x20:      // ???.b : reverb(time).b

			case 0x2C:      // chorus(level).w
			case 0x30:      // chorus(rate).w
			case 0x22:      // chorus(macro).w
			case 0x23:      // chorus(depth).w
			case 0x24:      // chorus(macro).w
			case 0x2F:      // chorus(depth).w
			case 0x27:      // chorus(send level to reverb).w

			default:
			{
				//osd_printf_debug("%s:rf5c400_w: %08X, %08X, %08X\n", machine().describe_context(), data, offset, mem_mask);
				break;
			}
		}
		//osd_printf_debug("%s:rf5c400_w: %08X, %08X, %08X\n", machine().describe_context(), data, offset, mem_mask);
	}
	else
	{
		// channel registers
		int ch = (offset >> 5) & 0x1f;
		int reg = (offset & 0x1f);

		rf5c400_channel *channel = &m_channels[ch];

		switch (reg)
		{
			case 0x00:      // sample start address, bits 23 - 16
			{
				channel->startH = data;
				break;
			}
			case 0x01:      // sample start address, bits 15 - 0
			{
				channel->startL = data;
				break;
			}
			case 0x02:      // sample playing frequency
			{
				channel->step = ((data & 0x1fff) << (data >> 13)) * 4;
				channel->freq = data;
				break;
			}
			case 0x03:      // sample end address, bits 15 - 0
			{
				channel->endL = data;
				break;
			}
			case 0x04:      // sample end address, bits 23 - 16 , sample loop 23 - 16
			{
				channel->endHloopH = data;
				break;
			}
			case 0x05:      // sample loop offset, bits 15 - 0
			{
				channel->loopL = data;
				break;
			}
			case 0x06:      // channel volume
			{
				channel->pan = data;
				break;
			}
			case 0x07:      // effect depth
			{
				// 0xCCRR: CC = chorus send depth, RR = reverb send depth

				// Note: beatmania III uses this register differently?
				//  When effects are off, it writes 0xe0e0 to this register:
				//    Changed ch 30 reg 6 to volume 18176 -> l: 71, r: 0
				//    Changed ch 30 reg 7 to volume 57568 -> 0xe0e0
				//    Changed ch 31 reg 6 to volume 71    -> l: 0, r: 71
				//    Changed ch 31 reg 7 to volume 57568 -> 0xe0e0
				//  When effects are on, it writes reg 6 information here:
				//    Changed ch 30 reg 6 to volume 57568 -> 0xe0e0
				//    Changed ch 30 reg 7 to volume 18176 -> l: 71, r: 0
				//    Changed ch 31 reg 6 to volume 57568 -> 0xe0e0
				//    Changed ch 31 reg 7 to volume 71    -> l: 0, r: 71
				//
				// I've observed values of 0xff instead of 0xe0 in some games like Gradius 4,
				// so 0xe0 is not some kind of max value.
				//
				// When effects are enabled the audio is redirected to an external
				// PCB board for effect processing before returning to the sound PCB.
				//
				// That makes me think that the effects are not internal and that
				// this register is just used to adjust the volume of the channels
				// being routed externally.
				//
				// Whether the effect is a chorus or reverb or something else would
				// depend on how the PCB is using these external channels.
				channel->effect = data;
				break;
			}
			case 0x08:      // volume, flag
			{
				channel->volume = data;
				break;
			}
			case 0x09:      // env attack
			{
				// 0x0100: max speed                  (in case of attack <= 0x40)
				// 0xXX40: XX = attack-0x3f (encoded) (in case of attack > 0x40)
				//
				channel->attack = data;
				break;
			}
			case 0x0A:      // relative to env attack ?
			{
				// always 0x0100/0x140
				break;
			}
			case 0x0B:      // relative to env decay ?
			{
				// always 0x0100/0x140/0x180
				break;
			}
			case 0x0C:      // env decay
			{
				// 0xXX70: XX = decay (encoded) (in case of decay > 0x71)
				// 0xXX80: XX = decay (encoded) (in case of decay <= 0x71)
				channel->decay = data;
				break;
			}
			case 0x0D:      // relative to env release ?
			{
				// always 0x0100/0x140
				break;
			}
			case 0x0E:      // env release
			{
				// 0xXX70: XX = release-0x1f (encoded) (0x01 if release <= 0x20)
				channel->release = data;
				break;
			}
			case 0x0F:      // unknown write
			{
				// always 0x0000
				break;
			}
			case 0x10:      // resonance, cutoff freq.
			{
				// bit 15-12: resonance
				// bit 11-0 : cutoff frequency
				channel->cutoff = data;
				break;
			}
		}
	}
}
