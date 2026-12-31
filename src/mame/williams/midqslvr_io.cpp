// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    I/O boards of the Midway Quicksilver II games

    The microcontrollers of the boards are not dumped. This is a simulation
    of what they do, from the drivers in the games' programs. These have
    symbol tables, the names below are from there.

    The board is connected to COM1, 38400 baud, 8 bits, no parity. Diego and
    Magicbus speak the same language, with messages of 8 and 16 bytes.

    Frames (_slip_transmit, _mb_slip_transmit): SLIP. A frame has 0xc0 at both ends. Inside,
    0xdb 0xdc stands for 0xc0 and 0xdb 0xdd for 0xdb.

    Check bytes (_check_transmit, _mb_check_transmit): Fletcher's checksum with end-around
    carry. Both sums over the message and its two check bytes are 0xff.

    Diego, message from the PC, 8 bytes (_diego_io_flush)

    0  ------xx  answer to the security question
       -----x--  first two bits of it
       ----x---  random
       ---x----  changes with each new pulse for a coin meter
       --x-----  acknowledges the last two bits of the question
       -x------  changes with each new access to the EEPROM
       x-------  parity, the message has an even number of set bits
    1  ------xx  number of the coin meter (1 to 3)
       xxxxxx--  random
    2            motor of the steering wheel, signed
    3            lamps
    4            LEDs on the board
    5  -xxxxxxx  address in the EEPROM
       x-------  1 = read, 0 = write
    6            data for the EEPROM
    7            random

    Message to the PC, 8 bytes (_diego_io_receive)

    0  ------xx  two bits of the security question
       -----x--  first two bits of it
       ---x----  the coin meter was moved: same as in the message from the PC
       --x-----  changes with each new pair of bits of the question
       -x------  the access to the EEPROM is done: same as in the message from the PC
       x-------  parity, as above
    1  -------x  bit 2 of coin slot 3
       ----xxx-  coin slot 4
       -xxx----  coin slot 5 (bill validator)
    2  -----xxx  coin slot 1. 0 until the first coin, then 1 to 7 and again from 1
       --xxx---  coin slot 2
       xx------  bits 0 and 1 of coin slot 3
    3            A/D converter, channel 1 (steering wheel)
    4            A/D converter, channel 0 (throttle)
    5            data from the EEPROM
    6            switches, 0 = pressed
    7            not used by the game

    Hydro Thunder only reads address 0 of the EEPROM, once at the start, and
    calls the result the DIP switches (_diegoio_comm_GetCachedDIPSwitches).
    So the board has to return them there. Everything else in the EEPROM is
    unknown.

    Magicbus, message from the PC, 16 bytes (_mb_flush). _mb_encrypt_transmit
    only adds the parity.

    0   as above, but bit 3 is always 0
    1   number of the coin meter (1 to 3), 0 = none
    2   D/A converter, channel 0: motor of the steering wheel, signed
    3   D/A converter, channel 1, not used by the game
    4   lamps, first group: the game sends the same as in byte 8
    5   LEDs on the board. The game shows a light running to and fro
    6   -xxxxxxx  address in the EEPROM
        x-------  1 = read, 0 = write
    7   data for the EEPROM
    8   lamps, second group
    9   lamps, third group, not used by the game
    10-15  LEDs of the dashboard, 0 = on

    Message to the PC, 16 bytes (_mb_receive)

    0-2    as above
    3      data from the EEPROM
    4      switches: coin door, 0 = pressed
    5-8    A/D converter, channels 0 to 3
    9-14   switches: player panel (9), not used by the game (10 to 14)
    15     not used by the game

    EEPROM of the Magicbus: the first two addresses return the DIP switches.
    0C and 0D are the number of resets by the watchdog (_mb_io_comm_
    GetCachedWatchdogResets). The game only reads it, so the board has to
    count. The game keeps its critical audits at 30 to 37, with a CRC.

    Hydro Thunder sends a message every 33 ms, and one after the other as
    fast as the line allows in the five seconds after it has set up the video
    card. Offroad Thunder sends one every 16 ms. A board that answers every
    message fits all of this.

    Security: the board can send a question of 32 bits, two in each message.
    The game passes it on to a programmable chip on the video card
    (_security_Callback, _sst1InitSigWrite) and returns its answer in the
    same way. What the real boards do if the answer is wrong isn't known.
    These never ask.

    Watchdog: the games stop sending when they hang, and Hydro Thunder also
    on purpose when it wants to start again (_statemgr_Work). Then the board
    resets the PC. DIP switch 8 has to be on for this on the Diego, and off
    on the Magicbus. How long they wait isn't known. Hydro Thunder doesn't
    send anything while it sets up the video card.

***************************************************************************/

#include "emu.h"
#include "midqslvr_io.h"

#include "multibyte.h"

#include <algorithm>

#define LOG_FRAME (1U << 1)
#define LOG_DATA  (1U << 2)

#define VERBOSE (0)
//#define LOG_OUTPUT_FUNC osd_printf_info
#include "logmacro.h"


// a guess, see above
static const attotime WATCHDOG_TIME = attotime::from_seconds(10);


DEFINE_DEVICE_TYPE(MIDWAY_DIEGO,    midway_diego_device,    "midway_diego",    "Midway Diego I/O board")
DEFINE_DEVICE_TYPE(MIDWAY_MAGICBUS, midway_magicbus_device, "midway_magicbus", "Midway Magicbus I/O board")


/*
 * Serial line and framing
 */

midway_serial_io_device::midway_serial_io_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, layout const &board)
	: device_t(mconfig, type, tag, owner, clock)
	, device_serial_interface(mconfig, *this)
	, device_nvram_interface(mconfig, *this)
	, m_layout(board)
	, m_txd_handler(*this)
	, m_dips_cb(*this, 0xff)
	, m_coin_meter_cb(*this)
	, m_watchdog_cb(*this)
{
}

void midway_serial_io_device::device_start()
{
	set_data_frame(1, 8, PARITY_NONE, STOP_BITS_1);
	set_rate(38400);

	m_watchdog_timer = timer_alloc(FUNC(midway_serial_io_device::watchdog_expired), this);

	std::fill(std::begin(m_rx_buffer), std::end(m_rx_buffer), 0);
	std::fill(std::begin(m_tx_buffer), std::end(m_tx_buffer), 0);

	save_item(NAME(m_rx_buffer));
	save_item(NAME(m_rx_count));
	save_item(NAME(m_rx_escape));
	save_item(NAME(m_rx_error));
	save_item(NAME(m_tx_buffer));
	save_item(NAME(m_tx_count));
	save_item(NAME(m_tx_position));
	save_item(NAME(m_answer_due));
	save_item(NAME(m_control));
	save_item(NAME(m_eeprom_data));
	save_item(NAME(m_coin_count));
	save_item(NAME(m_coin_state));
	save_item(NAME(m_eeprom));
}

void midway_serial_io_device::device_reset()
{
	transmit_register_reset();
	receive_register_reset();
	m_txd_handler(1);

	m_rx_count = 0;
	m_rx_escape = false;
	m_rx_error = false;
	m_tx_count = 0;
	m_tx_position = 0;
	m_answer_due = false;
	m_control = 0;
	m_eeprom_data = 0;
	std::fill(std::begin(m_coin_count), std::end(m_coin_count), 0);
	m_coin_state = 0;

	m_watchdog_timer->adjust(attotime::never);
}

void midway_serial_io_device::nvram_default()
{
	std::fill(std::begin(m_eeprom), std::end(m_eeprom), 0xff);
}

bool midway_serial_io_device::nvram_read(util::read_stream &file)
{
	auto const [err, actual] = util::read(file, m_eeprom, sizeof(m_eeprom));
	return !err && (actual == sizeof(m_eeprom));
}

bool midway_serial_io_device::nvram_write(util::write_stream &file)
{
	auto const [err, actual] = util::write(file, m_eeprom, sizeof(m_eeprom));
	return !err;
}

void midway_serial_io_device::tra_callback()
{
	m_txd_handler(transmit_register_get_data_bit());
}

void midway_serial_io_device::tra_complete()
{
	if (m_tx_position < m_tx_count)
		transmit_register_setup(m_tx_buffer[m_tx_position++]);
	else if (m_answer_due)
		answer();
}

void midway_serial_io_device::rcv_complete()
{
	receive_register_extract();
	u8 data = get_received_char();

	if (data == 0xc0)
	{
		// the first one of a frame finds nothing in the buffer
		if (m_rx_count || m_rx_error)
			frame_received();
		m_rx_count = 0;
		m_rx_escape = false;
		m_rx_error = false;
		return;
	}

	if (m_rx_escape)
	{
		m_rx_escape = false;
		if (data == 0xdc)
			data = 0xc0;
		else if (data == 0xdd)
			data = 0xdb;
		else
			m_rx_error = true;
	}
	else if (data == 0xdb)
	{
		m_rx_escape = true;
		return;
	}

	if (m_rx_count < std::size(m_rx_buffer))
		m_rx_buffer[m_rx_count++] = data;
	else
		m_rx_error = true;
}

// ones' complement addition, _check_transmit and _check_receive use it for everything
static u8 check_add(u8 a, u8 b)
{
	const unsigned sum = a + b;
	return (sum > 0xff) ? (sum + 1) : sum;
}

// for the log
[[maybe_unused]] static std::string hex(const u8 *data, unsigned length)
{
	std::string result;
	for (unsigned i = 0; i < length; i++)
		result += util::string_format("%02x ", data[i]);
	return result;
}

// 1 if the number of set bits is odd
static u8 parity(const u8 *data, unsigned length)
{
	u8 all = 0;
	for (unsigned i = 0; i < length; i++)
		all ^= data[i];
	all ^= all >> 4;
	all ^= all >> 2;
	all ^= all >> 1;
	return all & 1;
}

void midway_serial_io_device::frame_received()
{
	u8 sum1 = 0, sum2 = 0;
	for (unsigned i = 0; i < m_rx_count; i++)
	{
		sum1 = check_add(sum1, m_rx_buffer[i]);
		sum2 = check_add(sum2, sum1);
	}
	if (m_rx_error || m_rx_count <= 2 || sum1 != 0xff || sum2 != 0xff)
	{
		LOGMASKED(LOG_FRAME, "bad frame, %d bytes, sums %02x %02x\n", m_rx_count, sum1, sum2);
		return;
	}

	if (m_rx_count != m_layout.length + 2 || parity(m_rx_buffer, m_layout.length))
		LOGMASKED(LOG_FRAME, "bad message, %d bytes\n", m_rx_count - 2);
	else
		message_received(m_rx_buffer);

	if (m_tx_position < m_tx_count || !is_transmit_register_empty())
		m_answer_due = true;
	else
		answer();
}

void midway_serial_io_device::message_received(const u8 *data)
{
	LOGMASKED(LOG_DATA, "from the PC: %s\n", hex(data, m_layout.length));

	m_watchdog_timer->adjust((BIT(m_dips_cb[0](), 7) == m_layout.watchdog_dip) ? WATCHDOG_TIME : attotime::never);

	const u8 changed = data[0] ^ m_control;
	m_control = data[0];

	if (BIT(changed, 4) && (data[1] & 3))
		m_coin_meter_cb(data[1] & 3);

	if (BIT(changed, 6))
	{
		const u8 address = data[m_layout.eeprom_request] & 0x7f;
		if (BIT(data[m_layout.eeprom_request], 7))
			m_eeprom_data = (address < m_layout.dip_banks) ? m_dips_cb[address]() : m_eeprom[address];
		else if (address >= m_layout.dip_banks)
			m_eeprom[address] = data[m_layout.eeprom_request + 1];
	}

	set_outputs(data);
}

TIMER_CALLBACK_MEMBER(midway_serial_io_device::watchdog_expired)
{
	logerror("watchdog\n");
	m_watchdog_cb(1);
	m_watchdog_cb(0);
}

void midway_serial_io_device::answer()
{
	m_answer_due = false;

	u8 message[MAX_MESSAGE + 2] = { };
	message[0] = m_control & 0x70;
	message[1] = BIT(m_coin_count[2], 2) | (m_coin_count[3] << 1) | (m_coin_count[4] << 4);
	message[2] = m_coin_count[0] | (m_coin_count[1] << 3) | (m_coin_count[2] << 6);
	message[m_layout.eeprom_answer] = m_eeprom_data;
	get_inputs(message);

	unsigned length = m_layout.length;
	message[0] |= parity(message, length) << 7;
	LOGMASKED(LOG_DATA, "to the PC: %s\n", hex(message, length));

	u8 sum1 = 0, sum2 = 0;
	for (unsigned i = 0; i < length; i++)
	{
		sum1 = check_add(sum1, message[i]);
		sum2 = check_add(sum2, sum1);
	}
	message[length] = ~check_add(sum1, sum2);
	message[length + 1] = ~check_add(sum1, message[length]);
	length += 2;

	m_tx_count = 0;
	m_tx_buffer[m_tx_count++] = 0xc0;
	for (unsigned i = 0; i < length; i++)
	{
		if (message[i] == 0xc0 || message[i] == 0xdb)
		{
			m_tx_buffer[m_tx_count++] = 0xdb;
			m_tx_buffer[m_tx_count++] = (message[i] == 0xc0) ? 0xdc : 0xdd;
		}
		else
			m_tx_buffer[m_tx_count++] = message[i];
	}
	m_tx_buffer[m_tx_count++] = 0xc0;

	m_tx_position = 0;
	transmit_register_setup(m_tx_buffer[m_tx_position++]);
}

void midway_serial_io_device::coin_switch(unsigned slot, int state)
{
	if (state && !BIT(m_coin_state, slot))
		m_coin_count[slot] = (m_coin_count[slot] < 7) ? (m_coin_count[slot] + 1) : 1;
	if (state)
		m_coin_state |= 1 << slot;
	else
		m_coin_state &= ~(1 << slot);
}


/*
 * Diego
 */

midway_diego_device::midway_diego_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: midway_serial_io_device(mconfig, MIDWAY_DIEGO, tag, owner, clock, { 8, 5, 5, 1, 0 })
	, m_adc_cb(*this, 0x80)
	, m_switches_cb(*this, 0xff)
	, m_wheel_cb(*this)
	, m_lamps_cb(*this)
	, m_leds_cb(*this)
{
}

void midway_diego_device::device_start()
{
	midway_serial_io_device::device_start();

	save_item(NAME(m_wheel));
	save_item(NAME(m_lamps));
	save_item(NAME(m_leds));
}

void midway_diego_device::device_reset()
{
	midway_serial_io_device::device_reset();

	m_wheel_cb(m_wheel = 0);
	m_lamps_cb(m_lamps = 0);
	m_leds_cb(m_leds = 0);
}

void midway_diego_device::set_outputs(const u8 *data)
{
	if (data[2] != m_wheel)
		m_wheel_cb(m_wheel = data[2]);
	if (data[3] != m_lamps)
		m_lamps_cb(m_lamps = data[3]);
	if (data[4] != m_leds)
		m_leds_cb(m_leds = data[4]);
}

void midway_diego_device::get_inputs(u8 *data)
{
	data[3] = m_adc_cb[1]();
	data[4] = m_adc_cb[0]();
	data[6] = m_switches_cb();
}


/*
 * Magicbus
 */

midway_magicbus_device::midway_magicbus_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: midway_serial_io_device(mconfig, MIDWAY_MAGICBUS, tag, owner, clock, { 16, 6, 3, 2, 1 })
	, m_adc_cb(*this, 0x80)
	, m_switches_cb(*this, 0xff)
	, m_dac_cb(*this)
	, m_lamps_cb(*this)
	, m_leds_cb(*this)
{
}

void midway_magicbus_device::device_start()
{
	midway_serial_io_device::device_start();

	save_item(NAME(m_dac));
	save_item(NAME(m_lamps));
	save_item(NAME(m_leds));
}

void midway_magicbus_device::device_reset()
{
	midway_serial_io_device::device_reset();

	for (unsigned i = 0; i < std::size(m_dac); i++)
		m_dac_cb[i](m_dac[i] = 0);
	for (unsigned i = 0; i < std::size(m_lamps); i++)
		m_lamps_cb[i](m_lamps[i] = 0);
	for (unsigned i = 0; i < std::size(m_leds); i++)
		m_leds_cb[i](m_leds[i] = i ? 0xff : 0);
}

void midway_magicbus_device::nvram_default()
{
	midway_serial_io_device::nvram_default();

	// no resets yet
	m_eeprom[0x0c] = m_eeprom[0x0d] = 0;
}

TIMER_CALLBACK_MEMBER(midway_magicbus_device::watchdog_expired)
{
	const u16 resets = get_u16le(&m_eeprom[0x0c]) + 1;
	put_u16le(&m_eeprom[0x0c], resets);

	midway_serial_io_device::watchdog_expired(param);
}

void midway_magicbus_device::set_outputs(const u8 *data)
{
	const auto output =
			[] (auto &callback, u8 &last, u8 value)
			{
				if (value != last)
					callback(last = value);
			};

	for (unsigned i = 0; i < std::size(m_dac); i++)
		output(m_dac_cb[i], m_dac[i], data[2 + i]);
	for (unsigned i = 0; i < std::size(m_lamps); i++)
		output(m_lamps_cb[i], m_lamps[i], data[i ? (7 + i) : 4]);
	for (unsigned i = 0; i < std::size(m_leds); i++)
		output(m_leds_cb[i], m_leds[i], data[i ? (9 + i) : 5]);
}

void midway_magicbus_device::get_inputs(u8 *data)
{
	for (unsigned i = 0; i < std::size(m_adc_cb); i++)
		data[5 + i] = m_adc_cb[i]();
	for (unsigned i = 0; i < std::size(m_switches_cb); i++)
		data[i ? (8 + i) : 4] = m_switches_cb[i]();
}
