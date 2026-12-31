// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    I/O boards of the Midway Quicksilver II games

***************************************************************************/
#ifndef MAME_WILLIAMS_MIDQSLVR_IO_H
#define MAME_WILLIAMS_MIDQSLVR_IO_H

#pragma once

#include "diserial.h"


// what the boards have in common: the serial line with its framing, coins, EEPROM, DIP switches and watchdog

class midway_serial_io_device : public device_t, public device_serial_interface, public device_nvram_interface
{
public:
	auto txd_handler() { return m_txd_handler.bind(); }

	void rxd_w(int state) { device_serial_interface::rx_w(state); }

	// inputs
	template <unsigned N> auto dips() { return m_dips_cb[N].bind(); }

	// a coin passes on the rising edge
	template <unsigned N> void coin_w(int state) { coin_switch(N, state); }

	// outputs
	auto coin_meter() { return m_coin_meter_cb.bind(); } // number of the meter, 1 to 3
	auto watchdog() { return m_watchdog_cb.bind(); }     // the PC has to be reset

protected:
	// where the boards differ
	struct layout
	{
		u8 length;          // of a message without its check bytes
		u8 eeprom_request;  // position of the address in a message from the PC, the data comes after it
		u8 eeprom_answer;   // position of the data in a message to the PC
		u8 dip_banks;       // these are read as the first addresses of the EEPROM
		u8 watchdog_dip;    // state of DIP switch 8 that turns the watchdog on, 0 = on
	};

	midway_serial_io_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, layout const &board);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual void nvram_default() override;
	virtual bool nvram_read(util::read_stream &file) override;
	virtual bool nvram_write(util::write_stream &file) override;

	virtual void tra_callback() override;
	virtual void tra_complete() override;
	virtual void rcv_complete() override;

	// what only this board has in a message from the PC
	virtual void set_outputs(const u8 *data) = 0;
	// and in one to the PC
	virtual void get_inputs(u8 *data) = 0;

	virtual TIMER_CALLBACK_MEMBER(watchdog_expired);

	u8 m_eeprom[0x80];

private:
	static constexpr unsigned COIN_SLOTS = 5;
	static constexpr unsigned MAX_MESSAGE = 16;

	layout const m_layout;

	devcb_write_line m_txd_handler;
	devcb_read8::array<2> m_dips_cb;
	devcb_write8 m_coin_meter_cb;
	devcb_write_line m_watchdog_cb;

	emu_timer *m_watchdog_timer;

	u8 m_rx_buffer[MAX_MESSAGE + 2];
	u8 m_rx_count;
	bool m_rx_escape;
	bool m_rx_error;

	u8 m_tx_buffer[2 * (MAX_MESSAGE + 2) + 2];
	u8 m_tx_count;
	u8 m_tx_position;
	bool m_answer_due;

	u8 m_control;
	u8 m_eeprom_data;
	u8 m_coin_count[COIN_SLOTS];
	u8 m_coin_state;

	void coin_switch(unsigned slot, int state);
	void frame_received();
	void message_received(const u8 *data);
	void answer();
};


// Diego (Hydro Thunder)

class midway_diego_device : public midway_serial_io_device
{
public:
	midway_diego_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// inputs
	template <unsigned N> auto adc() { return m_adc_cb[N].bind(); }
	auto switches() { return m_switches_cb.bind(); }

	// outputs
	auto wheel() { return m_wheel_cb.bind(); }
	auto lamps() { return m_lamps_cb.bind(); }
	auto leds() { return m_leds_cb.bind(); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual void set_outputs(const u8 *data) override;
	virtual void get_inputs(u8 *data) override;

private:
	devcb_read8::array<2> m_adc_cb;
	devcb_read8 m_switches_cb;
	devcb_write8 m_wheel_cb;
	devcb_write8 m_lamps_cb;
	devcb_write8 m_leds_cb;

	u8 m_wheel;
	u8 m_lamps;
	u8 m_leds;
};


// Magicbus (Offroad Thunder)

class midway_magicbus_device : public midway_serial_io_device
{
public:
	midway_magicbus_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// inputs
	template <unsigned N> auto adc() { return m_adc_cb[N].bind(); }
	template <unsigned N> auto switches() { return m_switches_cb[N].bind(); }

	// outputs
	template <unsigned N> auto dac() { return m_dac_cb[N].bind(); }
	template <unsigned N> auto lamps() { return m_lamps_cb[N].bind(); }
	template <unsigned N> auto leds() { return m_leds_cb[N].bind(); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual void nvram_default() override;

	virtual void set_outputs(const u8 *data) override;
	virtual void get_inputs(u8 *data) override;

	virtual TIMER_CALLBACK_MEMBER(watchdog_expired) override;

private:
	devcb_read8::array<4> m_adc_cb;
	devcb_read8::array<7> m_switches_cb;
	devcb_write8::array<2> m_dac_cb;
	devcb_write8::array<3> m_lamps_cb;
	devcb_write8::array<7> m_leds_cb;

	u8 m_dac[2];
	u8 m_lamps[3];
	u8 m_leds[7];
};


DECLARE_DEVICE_TYPE(MIDWAY_DIEGO, midway_diego_device)
DECLARE_DEVICE_TYPE(MIDWAY_MAGICBUS, midway_magicbus_device)

#endif // MAME_WILLIAMS_MIDQSLVR_IO_H
