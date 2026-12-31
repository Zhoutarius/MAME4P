// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    Maxim MAX1617 temperature sensor

***************************************************************************/
#ifndef MAME_MACHINE_MAX1617_H
#define MAME_MACHINE_MAX1617_H

#pragma once

#include "machine/smbustgt.h"

class max1617_device : public device_t, public device_smbus_target_interface
{
public:
	max1617_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// measured temperatures in degrees Celsius
	void set_local_temperature(int8_t value) { m_local = value; }
	void set_remote_temperature(int8_t value) { m_remote = value; }

	virtual void smbus_send_byte(uint8_t data) override;
	virtual uint8_t smbus_receive_byte() override;
	virtual void smbus_write_byte(uint8_t command, uint8_t data) override;
	virtual uint8_t smbus_read_byte(uint8_t command) override;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	int8_t m_local, m_remote;

	uint8_t m_command;
	uint8_t m_config;
	uint8_t m_rate;
	int8_t m_limit[4]; // local high, local low, remote high, remote low
	uint8_t m_status;

	void compare();
};

DECLARE_DEVICE_TYPE(MAX1617, max1617_device)

#endif // MAME_MACHINE_MAX1617_H
