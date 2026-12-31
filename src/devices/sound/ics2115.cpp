// license:BSD-3-Clause
// copyright-holders:Alex Marshall, nimitz, austere
/*
    ICS2115 by Raiden II team (c) 2010
    members: austere, nimitz, Alex Marshal

    Original driver by O. Galibert, ElSemi

    Use tab size = 4 for your viewing pleasure.

    Formats, volume ramps, interrupts, timers, pan law and register readback follow measurements
    on PGM boards:
    - https://github.com/laoo/PGMTech
    - https://github.com/MiSTer-devel/Arcade-IGSPGM_MiSTer (Martin Donlon)

    Known differences from the chip:
    - A voice that has ended with its interrupt enabled raises it again after it was reported in
      register 0x0f. Here it is raised once.
    - Registers 0x00-0x3f only take over the low byte when the high byte is written.
    - Register 0x4d bits 0 and 2 are the run gate for timers and interrupts.

    TODO:
    - White noise (sample format 3)
    - Level at which the sum of the voices saturates
    - Verify BYTE/ROMEN pin behavior
    - DRAM, DMA, MIDI interface is unimplemented

*/

#include "emu.h"
#include "ics2115.h"

#include <algorithm>
#include <cmath>

//#define ICS2115_ISOLATE 6

#define LOG_UNK   (1 << 1)
#define LOG_VOICE (1 << 2)
#define LOG_TIMER (1 << 3)

#define VERBOSE (0)

#include "logmacro.h"

#define LOGUNK(...)   LOGMASKED(LOG_UNK,   __VA_ARGS__)
#define LOGVOICE(...) LOGMASKED(LOG_VOICE, __VA_ARGS__)
#define LOGTIMER(...) LOGMASKED(LOG_TIMER, __VA_ARGS__)

// device type definition
DEFINE_DEVICE_TYPE(ICS2115, ics2115_device, "ics2115", "ICS2115 WaveFront Synthesizer")

ics2115_device::ics2115_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, ICS2115, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, device_memory_interface(mconfig, *this)
	, m_data_config("data", ENDIANNESS_LITTLE, 8, 24) // 24 bit address bus, 8 bit data bus(ROM), 11 bit address bus, 8 bit data bus, 4 banks(DRAM)
	, m_stream(nullptr)
	, m_rom(*this, DEVICE_SELF)
	, m_irq_cb(*this)
	, m_active_osc(0)
	, m_osc_select(0)
	, m_reg_select(0)
	, m_irq_enabled(0)
	, m_irq_pending(0)
	, m_timer_irq(0)
	, m_last_irq_voice(0)
	, m_sys_ctrl(0)
	, m_irq_on(false)
{
}

//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void ics2115_device::device_start()
{
	if (m_rom && !has_configured_map(0))
		space(0).install_rom(0, std::min<offs_t>((1 << 24) - 1, m_rom.bytes()), m_rom.target());

	space(0).cache(m_cache);

	m_timer[0].timer = timer_alloc(FUNC(ics2115_device::timer_cb), this);
	m_timer[1].timer = timer_alloc(FUNC(ics2115_device::timer_cb), this);
	m_voice_irq_timer = timer_alloc(FUNC(ics2115_device::voice_irq_cb), this);
	m_stream = stream_alloc(0, 2, clock() / (32 * 32));

	//Exact formula as per patent 5809466
	//This seems to give the ok fit but it is not good enough.
	/*double maxvol = ((1 << volume_bits) - 1) * pow(2., (double)1/0x100);
	for (int i = 0; i < 0x1000; i++)
	    m_volume[i] = floor(maxvol * pow(2.,(double)i/256 - 16) + 0.5);
	*/

	//austere's table, derived from patent 5809466:
	//See section V starting from page 195
	//Subsection F (column 124, page 198) onwards
	/*
	for (int i = 0; i<4096; i++)
	    m_volume[i] = ((0x100 | (i & 0xff)) << (volume_bits-9)) >> (15 - (i>>8));
	*/

	// hardware measured formula
	// exp = i[11:8]
	// mant = i[7:0]
	// exp == 0 : mant >> 7
	// exp > 0 : ceil(((0x100 | mant) << exp) / 512)
	for (int i = 0; i < 4096; i++)
	{
		const u8 exponent = i >> 8;
		const u8 mantissa = i & 0xff;
		if (exponent == 0)
			m_volume[i] = mantissa >> 7;
		else
			m_volume[i] = (((0x100 | mantissa) << (exponent - 1)) + 0xff) >> 8;
	}

	//u-Law table as per MIL-STD-188-113
	u16 lut[8];
	const u16 lut_initial = 33 << 2;   //shift up 2-bits for 16-bit range.
	for (int i = 0; i < 8; i++)
		lut[i] = (lut_initial << i) - lut_initial;

	for (unsigned i = 0; i < 256U; i++)
	{
		const u8 exponent = (~i >> 4) & 0x07;
		const u8 mantissa = ~i & 0x0f;
		const s16 value = lut[exponent] + (mantissa << (exponent + 3));
		m_ulaw[i] = (i & 0x80) ? -value : value;
	}

	// exponential volume increment fraction calculation
	// round(1024*2^(frac/32))
	for (u8 i = 0; i < 32; i++)
	{
		m_volinc_frac[i] = u16(std::round(1024.0 * std::pow(2.0, double(i) / 32.0)));
	}

	save_item(STRUCT_MEMBER(m_timer, scale));
	save_item(STRUCT_MEMBER(m_timer, preset));
	save_item(NAME(m_reg_select));
	save_item(NAME(m_osc_select));
	save_item(NAME(m_irq_enabled));
	save_item(NAME(m_irq_pending));
	save_item(NAME(m_timer_irq));
	save_item(NAME(m_last_irq_voice));
	save_item(NAME(m_sys_ctrl));
	save_item(NAME(m_irq_on));
	save_item(NAME(m_active_osc));
	save_item(NAME(m_regs));
	save_item(STRUCT_MEMBER(m_voice, regs));

	for (int i = 0; i < 32; i++)
	{
		save_item(NAME(m_voice[i].osc_conf.value), i);
		save_item(NAME(m_voice[i].osc_ctrl.value), i);
		save_item(NAME(m_voice[i].vol_ctrl.value), i);
		save_item(NAME(m_voice[i].osc_irq), i);
		save_item(NAME(m_voice[i].vol_irq), i);
		save_item(NAME(m_voice[i].osc.acc), i);
		save_item(NAME(m_voice[i].osc.start), i);
		save_item(NAME(m_voice[i].osc.end), i);
		save_item(NAME(m_voice[i].osc.fc), i);
		save_item(NAME(m_voice[i].osc.saddr), i);
		save_item(NAME(m_voice[i].vol.add), i);
		save_item(NAME(m_voice[i].vol.start), i);
		save_item(NAME(m_voice[i].vol.end), i);
		save_item(NAME(m_voice[i].vol.acc), i);
		save_item(NAME(m_voice[i].vol.regacc), i);
		save_item(NAME(m_voice[i].vol.incr), i);
		save_item(NAME(m_voice[i].vol.pan), i);
		save_item(NAME(m_voice[i].vol.mode), i);
	}
}

//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void ics2115_device::device_reset()
{
	m_irq_enabled = 0;
	m_irq_pending = 0;
	m_timer_irq = 0;
	m_last_irq_voice = 0;
	m_sys_ctrl = 0;
	m_active_osc = 31;
	m_stream->set_sample_rate(clock() / ((m_active_osc + 1) * 32));
	m_osc_select = 0;
	m_reg_select = 0;
	m_irq_on = false;
	memset(m_voice, 0, sizeof(m_voice));
	for (int i = 0; i < 2; i++)
	{
		ics2115_timer &timer = m_timer[i];
		timer.timer->adjust(attotime::never, i);
		timer.scale = 0;
		timer.preset = 0;
	}
	m_voice_irq_timer->adjust(attotime::never);
	for (auto & elem : m_voice)
	{
		elem.osc_conf.value = 0;
		elem.osc.fc = 0;
		elem.osc.acc = 0;
		elem.osc.start = 0;
		elem.osc.end = 0;
		elem.osc.saddr = 0;
		elem.vol.acc = 0;
		elem.vol.incr = 0;
		elem.vol.start = 0;
		elem.vol.end = 0;
		elem.vol.pan = 0x7f;
		elem.vol_ctrl.value = 1;
		elem.vol.mode = 0;
		elem.osc_ctrl.value = 3;
	}
	recalc_irq();
}


//-------------------------------------------------
//  device_clock_changed - called if the clock
//  changes
//-------------------------------------------------

void ics2115_device::device_clock_changed()
{
	m_stream->set_sample_rate(clock() / ((m_active_osc + 1) * 32));
}


//-------------------------------------------------
//  memory_space_config - return a description of
//  any address spaces owned by this device
//-------------------------------------------------

device_memory_interface::space_config_vector ics2115_device::memory_space_config() const
{
	return space_config_vector{ std::make_pair(0, &m_data_config) };
}


/*
    Volume ramp, next-state logic from column 126 of patent 5809466.

    The accumulator holds the logarithm of the volume, and moves on every sample, whether the voice is
    keyed on or not: sound programs key a voice off and then wait for the end of its ramp. A step which
    would cross the limit isn't taken. It ends the ramp instead, or continues it from the other limit.
*/
bool ics2115_device::ics2115_voice::update_volume_envelope()
{
	if (!ramping())
		return false;

	// the accumulator wraps around, such a ramp misses its limit
	const s32 next = (vol_ctrl.bitflags.invert ? (vol.acc - vol.add) : (vol.acc + vol.add)) & 0x3ffffff;
	const s32 left = vol_ctrl.bitflags.invert ? (next - vol.start) : (vol.end - next);
	if (left >= 0)
	{
		vol.acc = next;
		return false;
	}

	vol_ctrl.bitflags.rollover = 0;
	if (!vol_ctrl.bitflags.loop)
		vol_ctrl.bitflags.done = 1;
	else if (vol_ctrl.bitflags.loop_bidir)
		vol_ctrl.bitflags.invert ^= 1;
	else
		vol.acc = vol_ctrl.bitflags.invert ? (vol.end + left) : (vol.start - left);

	if (!vol_ctrl.bitflags.irq)
		return false;

	vol_ctrl.bitflags.irq_pending = 1;
	vol_irq = true;
	return true;
}

/*
    Volume ramp step, measured:
    mode 0       2^(incr / 32)
    mode 1 and 3 2^((incr + 256) / 32)
    mode 2       incr * 2^10
*/
void ics2115_device::ics2115_voice::update_ramp_step(const u32 (&volinc_frac)[32])
{
	if ((vol.mode & 3) == 2)
	{
		vol.add = vol.incr << 10;
	}
	else
	{
		const u16 e = vol.incr + (BIT(vol.mode, 0) ? 256 : 0);
		vol.add = (volinc_frac[e & 0x1f] << (e >> 5)) >> 10;
	}
}

/*
    Patent 6,246,774 B1, Column 111, Row 25
    LEN   BLEN    DIR     BC      NextAddress
    x     x       0       0       add+fc
    x     x       1       0       add-fc
    0     x       x       1       add
    1     0       0       1       start-(end-(add+fc))
    1     0       1       1       end+((add+fc)-start)
    1     1       0       1       end+(end-(add+fc))
    1     1       1       1       start-((add-fc)-start)
*/
bool ics2115_device::ics2115_voice::update_oscillator()
{
	if (!playing())
		return false;

	const s64 step = osc.fc << 2;
	const s64 next = osc_conf.bitflags.invert ? (s64(osc.acc) - step) : (s64(osc.acc) + step);
	const s64 left = osc_conf.bitflags.invert ? (next - osc.start) : (osc.end - next);
	if (left >= 0)
	{
		osc.acc = u32(next);
		return false;
	}

	if (osc_conf.bitflags.loop)
	{
		if (osc_conf.bitflags.loop_bidir)
			osc_conf.bitflags.invert ^= 1;
		osc.acc = u32(osc_conf.bitflags.invert ? (osc.end + left) : (osc.start - left));
	}
	else
	{
		osc_ctrl.bitflags.done = 1;
	}

	if (!osc_conf.bitflags.irq)
		return false;

	osc_conf.bitflags.irq_pending = 1;
	osc_irq = true;
	return true;
}

// number of samples until the voice raises an interrupt, 0 if it won't
u32 ics2115_device::ics2115_voice::samples_to_irq() const
{
	u64 result = 0;
	auto const check = [&result] (s64 left, s64 step)
	{
		if ((left >= 0) && !step)
			return;
		const u64 samples = (left < 0) ? 1 : ((left / step) + 1);
		if (!result || (samples < result))
			result = samples;
	};
	if (playing() && osc_conf.bitflags.irq)
		check(osc_conf.bitflags.invert ? (s64(osc.acc) - osc.start) : (s64(osc.end) - osc.acc), osc.fc << 2);
	if (ramping() && vol_ctrl.bitflags.irq)
		check(vol_ctrl.bitflags.invert ? (vol.acc - vol.start) : (vol.end - vol.acc), vol.add);
	return u32(result);
}

s32 ics2115_device::get_sample(ics2115_voice& voice)
{
	const u32 curaddr = voice.osc.acc >> 12;
	u32 nextaddr;

	if (voice.playing() && voice.osc_conf.bitflags.loop && !voice.osc_conf.bitflags.loop_bidir &&
			((s64(voice.osc.end) - voice.osc.acc) < (voice.osc.fc << 2)))
	{
		nextaddr = voice.osc.start >> 12;
	}
	else
		nextaddr = curaddr + 2;

	s32 sample1, sample2;
	if (voice.osc_conf.bitflags.ulaw)
	{
		sample1 = m_ulaw[read_sample(voice, curaddr)];
		sample2 = m_ulaw[read_sample(voice, curaddr + 1)];
	}
	else if (!voice.osc_conf.bitflags.sixteenbit)
	{
		sample1 = (s8(read_sample(voice, curaddr))) << 8;
		sample2 = (s8(read_sample(voice, curaddr + 1))) << 8;
	}
	else
	{
		sample1 = read_sample(voice, curaddr + 0) | ((s8(read_sample(voice, curaddr + 1))) << 8);
		sample2 = read_sample(voice, nextaddr+ 0) | ((s8(read_sample(voice, nextaddr+ 1))) << 8);
		//sample2 = read_sample(voice, curaddr + 2) | ((s8(read_sample(voice, curaddr + 3))) << 8);
	}

	//linear interpolation as in US patent 6,246,774 B1, column 2 row 59
	//LEN=1, BLEN=0, DIR=0, start+end interpolation
	const s32 diff = sample2 - sample1;
	const s32 fract = (voice.osc.acc & 0xff8) >> 3;

	//no need for interpolation since it's around 1 note a cycle?
	//if (!fract)
	//    return sample1;

	const s32 sample = ((s32(sample1) << 9) + (diff * fract)) >> 9;
	//sample = sample1;
	return sample;
}

bool ics2115_device::fill_output(ics2115_voice& voice, int samples)
{
	const bool audible = !voice.osc_ctrl.bitflags.stop;
	if (!audible && !voice.ramping())
		return false;

	// measured, indexed by the upper half of the pan position
	static constexpr u16 PAN_LAW[16] = { 0xfff, 508, 364, 304, 248, 200, 168, 140, 116, 96, 76, 56, 40, 28, 12, 0 };
	const u16 pan_left = PAN_LAW[(255 - voice.vol.pan) >> 4];
	const u16 pan_right = PAN_LAW[voice.vol.pan >> 4];

	bool irq_invalid = false;
	voice.update_ramp_step(m_volinc_frac);

	for (int i = 0; i < samples; i++)
	{
		// a voice that has ended holds its last sample until it is keyed off
		if (audible)
		{
			const s32 volacc = (voice.vol.acc >> 14) & 0xfff;
			const s32 vlefti = volacc - pan_left;
			const s32 vrighti = volacc - pan_right;
			const s32 vleft = (vlefti > 0) ? m_volume[vlefti] : 0;
			const s32 vright = (vrighti > 0) ? m_volume[vrighti] : 0;
			const s32 sample = get_sample(voice);

			m_mix[0][i] += (sample * vleft) >> 15;
			m_mix[1][i] += (sample * vright) >> 15;
		}

		if (voice.update_oscillator())
			irq_invalid = true;
		if (voice.update_volume_envelope())
			irq_invalid = true;
	}
	return irq_invalid;
}

void ics2115_device::sound_stream_update(sound_stream &stream)
{
	const int samples = stream.samples();
	for (auto &mix : m_mix)
		mix.assign(samples, 0);

	bool irq_invalid = false;
	for (int osc = 0; osc <= m_active_osc; osc++)
	{
#ifdef ICS2115_ISOLATE
		if (osc != ICS2115_ISOLATE)
			continue;
#endif
		if (fill_output(m_voice[osc], samples))
			irq_invalid = true;
	}

	// The sum must saturate somewhere, but not at the level of a single voice at full volume: kov would
	// spend 8% of its time there, and a recording of a real board shows no sign of it.
	for (int channel = 0; channel < 2; channel++)
		for (int i = 0; i < samples; i++)
			stream.put_int(channel, i, m_mix[channel][i], 32768);

	if (irq_invalid)
		recalc_irq();
}

//Helper Function (Reads off current register)
u16 ics2115_device::reg_read()
{
	m_stream->update();

	u16 ret = 0;
	ics2115_voice &voice = m_voice[m_osc_select];

	// unimplemented bits of the synthesizer registers read as 1, the general registers as an open bus
	switch ((m_reg_select < 0x40) ? (m_reg_select & 0x1f) : m_reg_select)
	{
		case 0x00: // [osc] Oscillator Configuration
			ret = (voice.osc_conf.value << 8) | 0xff;
			break;

		case 0x01: // [osc] Wavesample frequency
			// freq = fc*33075/1024 in 32 voices mode, fc*44100/1024 in 24 voices mode
			ret = voice.osc.fc | 1;
			break;

		case 0x02: // [osc] Wavesample loop start high
			ret = (voice.osc.start >> 16) & 0xffff;
			break;

		case 0x03: // [osc] Wavesample loop start low
			ret = (voice.osc.start & 0xff00) | 0xff;
			break;

		case 0x04: // [osc] Wavesample loop end high
			ret = (voice.osc.end >> 16) & 0xffff;
			break;

		case 0x05: // [osc] Wavesample loop end low
			ret = (voice.osc.end & 0xff00) | 0xff;
			break;

		case 0x06: // [osc] Volume Increment
			ret = (voice.vol.incr << 8) | 0xff;
			break;

		case 0x07: // [osc] Volume Start
			ret = ((voice.vol.start >> 10) & 0xff00) | 0xff;
			break;

		case 0x08: // [osc] Volume End
			ret = ((voice.vol.end >> 10) & 0xff00) | 0xff;
			break;

		case 0x09: // [osc] Volume accumulator
			ret = voice.vol.acc >> 10;
			break;

		case 0x0a: // [osc] Wavesample address
			ret = (voice.osc.acc >> 16) & 0xffff;
			break;

		case 0x0b: // [osc] Wavesample address
			ret = (voice.osc.acc & 0xfff8) | 7;
			break;

		case 0x0c: // [osc] Pan
			ret = (voice.vol.pan << 8) | 0x0fff;
			break;

		/*
		    Sound programs stop a voice by moving both ends of its volume ramp to 1, keying it off
		    and waiting for the ramp's done bit.
		*/
		case 0x0d: // [osc] Volume Envelope Control
			ret = (voice.vol_ctrl.value << 8) | 0xff;
			break;

		case 0x0e: // Active Voices
			ret = 0xe0ff | (m_active_osc << 8);
			break;

		case 0x0f: // [osc] Interrupt source/oscillator
		{
			const int source = find_irq_voice();
			if (source < 0)
			{
				ret = 0xe0ff | (m_last_irq_voice << 8);
			}
			else
			{
				ics2115_voice &v = m_voice[source];
				ret = 0x20ff | (source << 8);
				if (!v.osc_irq)
					ret |= 0x8000;
				if (!v.vol_irq)
					ret |= 0x4000;
				if (!machine().side_effects_disabled())
				{
					v.osc_irq = v.vol_irq = false;
					v.osc_conf.bitflags.irq_pending = 0;
					v.vol_ctrl.bitflags.irq_pending = 0;
					m_last_irq_voice = source;
					recalc_irq();
				}
			}
			break;
		}

		case 0x10: // [osc] Oscillator Control
			ret = 0xfcff | (voice.osc_ctrl.value << 8);
			break;

		case 0x11: // [osc] Wavesample static address 27-20
			ret = (voice.osc.saddr << 8) | 0x3f;
			break;

		case 0x12: // [osc] Volume ramp mode
			ret = 0xf0ff | (voice.vol.mode << 8);
			break;

		case 0x40: // Timer 0 clear irq
		case 0x41: // Timer 1 clear irq
			ret = 0x7878;
			if (!machine().side_effects_disabled())
				acknowledge_timer(m_reg_select & 0x1);
			break;

		case 0x43: // Timer status
			ret = ((m_timer[1].scale & 0xf8) | (m_irq_pending & 3)) * 0x0101;
			break;

		// case 0x48: // Accumulator Monitor Status
		// case 0x49: // Accumulator Monitor Data

		case 0x4a: // IRQ Pending
			ret = 0x0202;
			break;

		case 0x4b: // Address of Interrupting Oscillator
		{
			const int source = find_irq_voice();
			ret = (((source >= 0) && m_voice[source].osc_irq) ? (0x80 | source) : m_last_irq_voice) * 0x0101;
			break;
		}

		case 0x4c: // Chip Revision
			ret = revision;
			break;

		case 0x4d: // System Control
			ret = m_sys_ctrl * 0x0101;
			break;

		case 0x4f: // Oscillator Address being Programmed
			ret = m_osc_select * 0x0101;
			break;

		// case 0x50: // MIDI Data Register
		// case 0x51: // MIDI Status Register
		// case 0x52: // Host Data Register
		// case 0x53: // Host Status Register
		// case 0x54: // MIDI Emulation Interrupt Control
		// case 0x55: // Host Emulation Interrupt Control
		// case 0x56: // Host/MIDI Emulation Interrupt Status
		// case 0x57: // Emulation Mode

		default:
			if (!machine().side_effects_disabled())
				LOGUNK("%s: ICS2115: Unhandled read %x\n", machine().describe_context(), m_reg_select);
			ret = (m_reg_select < 0x40) ? 0xffff : 0x7878;
			break;
	}
	return ret;
}

void ics2115_device::reg_write(u16 data, u16 mem_mask)
{
	m_stream->update();

	ics2115_voice &voice = m_voice[m_osc_select];
	if (m_reg_select < 0x40)
		COMBINE_DATA(&voice.regs[m_reg_select & 0x1f]);
	else if (m_reg_select < 0x80)
		COMBINE_DATA(&m_regs[m_reg_select - 0x40]);

	switch ((m_reg_select < 0x40) ? (m_reg_select & 0x1f) : m_reg_select)
	{
		case 0x00: // [osc] Oscillator Configuration
			if (ACCESSING_BITS_8_15)
			{
				// software can raise the interrupt itself, but only while enabling it
				voice.osc_conf.value = data >> 8;
				if (voice.osc_conf.bitflags.irq && voice.osc_conf.bitflags.irq_pending)
					voice.osc_irq = true;
				else
					voice.osc_conf.bitflags.irq_pending = 0;
				if ((voice.osc_conf.value & 3) == 3)
					LOGUNK("%s: ICS2115: noise isn't implemented [voice = %d]\n", machine().describe_context(), m_osc_select);
				recalc_irq();
			}
			break;

		case 0x01: // [osc] Wavesample frequency
			// freq = fc*33075/1024 in 32 voices mode, fc*44100/1024 in 24 voices mode
			if (ACCESSING_BITS_8_15)
				voice.osc.fc = (voice.osc.fc & 0x00fe) | (data & 0xff00);
			if (ACCESSING_BITS_0_7)
				//last bit not used!
				voice.osc.fc = (voice.osc.fc & 0xff00) | (data & 0x00fe);
			break;

		case 0x02: // [osc] Wavesample loop start high
			if (ACCESSING_BITS_8_15)
				voice.osc.start = (voice.osc.start & 0x00ffffff) | ((data & 0xff00) << 16);
			if (ACCESSING_BITS_0_7)
				voice.osc.start = (voice.osc.start & 0xff00ffff) | ((data & 0x00ff) << 16);
			break;

		case 0x03: // [osc] Wavesample loop start low
			if (ACCESSING_BITS_8_15)
				voice.osc.start = (voice.osc.start & 0xffff00ff) | (data & 0xff00);
			// This is unused?
			//if (ACCESSING_BITS_0_7)
				//voice.osc.start = (voice.osc.start & 0xffffff00) | (data & 0);
			break;

		case 0x04: // [osc] Wavesample loop end high
			if (ACCESSING_BITS_8_15)
				voice.osc.end = (voice.osc.end & 0x00ffffff) | ((data & 0xff00) << 16);
			if (ACCESSING_BITS_0_7)
				voice.osc.end = (voice.osc.end & 0xff00ffff) | ((data & 0x00ff) << 16);
			break;

		case 0x05: // [osc] Wavesample loop end low
			if (ACCESSING_BITS_8_15)
				voice.osc.end = (voice.osc.end & 0xffff00ff) | (data & 0xff00);
			// lsb is unused?
			break;

		case 0x06: // [osc] Volume Increment
			if (ACCESSING_BITS_8_15)
				voice.vol.incr = (data >> 8) & 0xff;
			break;

		case 0x07: // [osc] Volume Start
			if (ACCESSING_BITS_8_15)
				voice.vol.start = (data >> 8) << (10+8);
			break;

		case 0x08: // [osc] Volume End
			if (ACCESSING_BITS_8_15)
				voice.vol.end = (data >> 8) << (10+8);
			break;

		case 0x09: // [osc] Volume accumulator
			if (ACCESSING_BITS_8_15)
				voice.vol.regacc = (voice.vol.regacc & 0x00ff) | (data & 0xff00);
			if (ACCESSING_BITS_0_7)
				voice.vol.regacc = (voice.vol.regacc & 0xff00) | (data & 0x00ff);
			voice.vol.acc = voice.vol.regacc << 10;
			break;

		case 0x0a: // [osc] Wavesample address high
#ifdef ICS2115_ISOLATE
			if (m_osc_select == ICS2115_ISOLATE)
#endif
				LOGVOICE("%s: <%d:oa:H=%x>", machine().describe_context(), m_osc_select, data);
			if (ACCESSING_BITS_8_15)
				voice.osc.acc = (voice.osc.acc & 0x00ffffff) | ((data & 0xff00) << 16);
			if (ACCESSING_BITS_0_7)
				voice.osc.acc = (voice.osc.acc & 0xff00ffff) | ((data & 0x00ff) << 16);
			break;

		case 0x0b: // [osc] Wavesample address low
#ifdef ICS2115_ISOLATE
			if (m_osc_select == ICS2115_ISOLATE)
#endif
				LOGVOICE("%s: <%d:oa:L=%x>", machine().describe_context(), m_osc_select, data);
			if (ACCESSING_BITS_8_15)
				voice.osc.acc = (voice.osc.acc & 0xffff00ff) | (data & 0xff00);
			if (ACCESSING_BITS_0_7)
				voice.osc.acc = (voice.osc.acc & 0xffffff00) | (data & 0x00f8);
			break;

		case 0x0c: // [osc] Pan
			if (ACCESSING_BITS_8_15)
				voice.vol.pan = (data >> 8) & 0xff;
			break;

		case 0x0d: // [osc] Volume Envelope Control
			if (ACCESSING_BITS_8_15)
			{
				// this doesn't raise an interrupt
				voice.vol_ctrl.value = data >> 8;
			}
			break;

		case 0x0e: // Active Voices
			//Does this value get added to 1? Not sure. Could trace for writes of 32.
			if (ACCESSING_BITS_8_15)
			{
				m_active_osc = (data >> 8) & 0x1f; // & 0x1f ? (Guessing)
				m_stream->set_sample_rate(clock() / ((m_active_osc + 1) * 32));
			}
			break;
		//2X8 ?
		case 0x10: // [osc] Oscillator Control
			//Could this be 2X9?
			//[7 R | 6 M2 | 5 M1 | 4-2 Reserve | 1 - Timer 2 Strt | 0 - Timer 1 Strt]

			if (ACCESSING_BITS_8_15)
			{
				voice.osc_ctrl.value = (data >> 8) & 3;
				if (voice.playing())
					keyon();
				else
					LOGVOICE("%s: [%02d STOP]\n", machine().describe_context(), m_osc_select);
			}
			break;

		case 0x11: // [osc] Wavesample static address 27-20
			if (ACCESSING_BITS_8_15)
				//v->Osc.SAddr = data >> 8;
				voice.osc.saddr = data >> 8;
			break;
		case 0x12:
			if (ACCESSING_BITS_8_15)
				voice.vol.mode = (data >> 8) & 0x0f;
			break;
		case 0x40: // Timer 1 Preset
		case 0x41: // Timer 2 Preset
			if (ACCESSING_BITS_0_7)
			{
				const int timer = m_reg_select & 0x1;
				m_timer[timer].preset = data & 0xff;
				restart_timer(timer);
				if (!m_timer[timer].preset)
					acknowledge_timer(timer);
			}
			break;

		case 0x42: // Timer 1 Prescale
			if (ACCESSING_BITS_0_7)
			{
				m_timer[0].scale = data & 0xff;
				restart_timer(0);
			}
			break;

		case 0x43: // Timer 2 Prescale, enable bits of both timers
			if (ACCESSING_BITS_0_7)
			{
				m_timer[1].scale = data & 0xff;
				restart_timer(1);
				m_timer_irq |= m_irq_pending & (m_timer[1].scale >> 3) & 3;
				recalc_irq();
			}
			break;

		// case 0x44: // DMA Start Address Low (11:4)
		// case 0x45: // DMA Start Address Low (19:12)
		// case 0x46: // DMA Start Address Low (21:20)
		// case 0x47: // DMA Control

		case 0x4a: // IRQ Enable
			if (ACCESSING_BITS_0_7)
			{
				m_irq_enabled = data & 0xff;
				recalc_irq();
			}
			break;

		// case 0x4c: // Memory Config

		case 0x4d: // System Control
			if (ACCESSING_BITS_0_7)
				m_sys_ctrl = data & 0x05;
			break;

		case 0x4f: // Oscillator Address being Programmed
			if (ACCESSING_BITS_0_7)
				m_osc_select = data & 0x1f;
			break;

		// case 0x50: // MIDI Data Register
		// case 0x51: // MIDI Control Register
		// case 0x52: // Host Data Register
		// case 0x53: // Host Control Register
		// case 0x54: // MIDI Emulation Interrupt Control
		// case 0x55: // Host Emulation Interrupt Control
		// case 0x57: // Emulation Mode

		default:
			LOGUNK("%s: ICS2115: Unhandled write %x onto %x [voice = %d]\n", machine().describe_context(), data, m_reg_select, m_osc_select);
			break;
	}

	if (m_reg_select < 0x40)
		schedule_voice_irq();
}

u8 ics2115_device::read(offs_t offset)
{
	u8 ret = 0;

	switch (offset)
	{
		case 0:
			m_stream->update();
			if (m_irq_on)
			{
				ret |= 0x80;
				if (m_timer_irq)
					ret |= 1;
				if (find_irq_voice() >= 0) // sample or volume ramp
					ret |= 2;
			}

			break;
		case 1:
			ret = m_reg_select;
			break;
		case 2:
			ret = u8(reg_read());
			break;
		case 3:
			ret = reg_read() >> 8;
			break;
		default:
			LOGUNK("%s: ICS2115: Unhandled memory read at %x\n", machine().describe_context(), offset);
			break;
	}
	return ret;
}

void ics2115_device::write(offs_t offset, u8 data)
{
	switch (offset)
	{
		case 1:
			m_reg_select = data;
			break;
		case 2:
			reg_write(data, 0x00ff);
			break;
		case 3:
			reg_write(data << 8, 0xff00);
			break;
		default:
			LOGUNK("%s: ICS2115: Unhandled memory write %02x to %x\n", machine().describe_context(), data, offset);
			break;
	}
}

u16 ics2115_device::word_r(offs_t offset, u16 mem_mask)
{
	u16 ret = 0;

	switch (offset)
	{
		case 0:
		case 1:
			if (ACCESSING_BITS_0_7)
				ret |= read(offset);
			break;
		case 2:
			ret |= reg_read() & mem_mask;
			break;
		/*
		case 3:
		    TODO : used for byte size only;
		    break;
		*/
		default:
			LOGUNK("%s: ICS2115: Unhandled memory read at %x\n", machine().describe_context(), offset);
			break;
	}
	return ret;
}

void ics2115_device::word_w(offs_t offset, u16 data, u16 mem_mask)
{
	switch (offset)
	{
		case 0:
		case 1:
			if (ACCESSING_BITS_0_7)
				write(offset, data & 0xff);
			break;
		case 2:
			reg_write(data, mem_mask);
			break;
		/*
		case 3:
		    TODO : used for byte size only;
		    break;
		*/
		default:
			LOGUNK("%s: ICS2115: Unhandled memory write %02x to %x\n", machine().describe_context(), data, offset);
			break;
	}
}

void ics2115_device::keyon()
{
#ifdef ICS2115_ISOLATE
	if (m_osc_select != ICS2115_ISOLATE)
		return;
#endif

	LOGVOICE("%s: [%02d vs:%04x ve:%04x va:%04x vi:%02x vc:%02x os:%06x oe:%06x oa:%06x of:%04x SA:%02x oc:%02x][%04x]\n", machine().describe_context(),
			m_osc_select,
			m_voice[m_osc_select].vol.start >> 10,
			m_voice[m_osc_select].vol.end >> 10,
			m_voice[m_osc_select].vol.acc >> 10,
			m_voice[m_osc_select].vol.incr,
			m_voice[m_osc_select].vol_ctrl.value,
			m_voice[m_osc_select].osc.start >> 12,
			m_voice[m_osc_select].osc.end >> 12,
			m_voice[m_osc_select].osc.acc >> 12,
			m_voice[m_osc_select].osc.fc,
			m_voice[m_osc_select].osc.saddr,
			m_voice[m_osc_select].osc_conf.value,
			m_volume[(m_voice[m_osc_select].vol.acc >> 14)]
			);
	//testing memory corruption issue with mame stream
	//LOGVOICE("m_volume[0x%x]=0x%x\n", mastervolume, m_volume[mastervolume]);
}

void ics2115_device::recalc_irq()
{
	const bool irq = m_timer_irq || (m_irq_enabled && (find_irq_voice() >= 0));
	m_irq_on = irq;
	m_irq_cb(irq ? ASSERT_LINE : CLEAR_LINE);
}

// voices take turns, starting after the last one reported
int ics2115_device::find_irq_voice() const
{
	for (int i = 1; i <= 32; i++)
	{
		const int voice = (m_last_irq_voice + i) & 0x1f;
		if ((voice <= m_active_osc) && (m_voice[voice].osc_irq || m_voice[voice].vol_irq))
			return voice;
	}
	return -1;
}

// The stream is only updated a few dozen times per second by itself, which is too late for sounds
// made of several pieces: wake up when the next voice reaches its end.
void ics2115_device::schedule_voice_irq()
{
	u32 next = 0;
	for (int i = 0; i <= m_active_osc; i++)
	{
		m_voice[i].update_ramp_step(m_volinc_frac);
		const u32 samples = m_voice[i].samples_to_irq();
		if (samples && (!next || (samples < next)))
			next = samples;
	}
	m_voice_irq_timer->adjust(next ? (m_stream->sample_period() * next) : attotime::never);
}

TIMER_CALLBACK_MEMBER(ics2115_device::voice_irq_cb)
{
	m_stream->update();
	schedule_voice_irq();
}

TIMER_CALLBACK_MEMBER(ics2115_device::timer_cb)
{
	const int timer_bit = param & 1;
	m_irq_pending |= 1 << timer_bit;
	if (BIT(m_timer[1].scale, 3 + timer_bit))
		m_timer_irq |= 1 << timer_bit;
	recalc_irq();
}

void ics2115_device::acknowledge_timer(int timer)
{
	m_irq_pending &= ~(1 << timer);
	m_timer_irq &= ~(1 << timer);
	recalc_irq();
}

// The first timer has a multiplier and stands still when it is 0, the second one has an enable bit
// instead. A preset of 0 stops either.
void ics2115_device::restart_timer(int timer)
{
	const u8 scale = m_timer[timer].scale;
	const u8 preset = m_timer[timer].preset;
	if (!preset || !(timer ? BIT(scale, 4) : (scale & 0x1f)))
	{
		m_timer[timer].timer->adjust(attotime::never, timer);
		return;
	}

	const u64 period = u64((timer ? 1 : ((scale & 0x1f) + 1)) * (preset + 1)) << (4 + (scale >> 5));
	const attotime tp = attotime::from_ticks(period, clock());
	LOGTIMER("Timer %d period %dns (%dHz)\n", timer, int(tp.as_double() * 1e9), int(1 / tp.as_double()));
	m_timer[timer].timer->adjust(tp, timer, tp);
}
