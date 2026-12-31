// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    Maxim MAX1617 temperature sensor with SMBus interface

    Measures its own temperature and that of a diode elsewhere, usually the
    one on the die of a Pentium II or III. The chips of other makers with
    the same registers (ADM1021, for example) have other IDs.

    The temperatures are constant here. Missing: the ALERT output and the
    time a conversion takes.

***************************************************************************/

#include "emu.h"
#include "max1617.h"

#define VERBOSE (0)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(MAX1617, max1617_device, "max1617", "Maxim MAX1617 temperature sensor")

max1617_device::max1617_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, MAX1617, tag, owner, clock)
	, device_smbus_target_interface(mconfig, *this)
	, m_local(30)
	, m_remote(45)
	, m_command(0)
	, m_config(0)
	, m_rate(0)
	, m_status(0)
{
}

void max1617_device::device_start()
{
	save_item(NAME(m_command));
	save_item(NAME(m_config));
	save_item(NAME(m_rate));
	save_item(NAME(m_limit));
	save_item(NAME(m_status));
}

void max1617_device::device_reset()
{
	m_command = 0x00;
	m_config = 0x00;
	m_rate = 0x02;
	m_limit[0] = m_limit[2] = 127;
	m_limit[1] = m_limit[3] = -55;
	m_status = 0x00;
}

// the bits stay until the register is read
void max1617_device::compare()
{
	if (m_local > m_limit[0])
		m_status |= 0x40;
	if (m_local <= m_limit[1])
		m_status |= 0x20;
	if (m_remote > m_limit[2])
		m_status |= 0x10;
	if (m_remote <= m_limit[3])
		m_status |= 0x08;
}

void max1617_device::smbus_send_byte(uint8_t data)
{
	LOG("command %02x\n", data);
	m_command = data;
}

uint8_t max1617_device::smbus_receive_byte()
{
	return smbus_read_byte(m_command);
}

void max1617_device::smbus_write_byte(uint8_t command, uint8_t data)
{
	LOG("write %02x = %02x\n", command, data);
	switch (command)
	{
	case 0x09:
		m_config = data & 0xc0;
		break;
	case 0x0a:
		m_rate = data & 0x07;
		break;
	case 0x0b:
	case 0x0c:
	case 0x0d:
	case 0x0e:
		m_limit[command - 0x0b] = int8_t(data);
		break;
	}
}

uint8_t max1617_device::smbus_read_byte(uint8_t command)
{
	uint8_t data = 0x00;

	m_command = command;
	switch (command)
	{
	case 0x00:
		data = m_local;
		break;
	case 0x01:
		data = m_remote;
		break;
	case 0x02:
		compare();
		data = m_status;
		m_status = 0;
		break;
	case 0x03:
		data = m_config;
		break;
	case 0x04:
		data = m_rate;
		break;
	case 0x05:
	case 0x06:
	case 0x07:
	case 0x08:
		data = m_limit[command - 0x05];
		break;
	case 0xfe: // manufacturer
		data = 0x4d;
		break;
	case 0xff: // device
		data = 0x01;
		break;
	}
	LOG("read %02x = %02x\n", command, data);
	return data;
}
