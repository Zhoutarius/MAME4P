// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    Interface of a device on the SMBus, as seen by the host controller
    (pci-smbus.h): the byte and byte data protocols

***************************************************************************/
#ifndef MAME_MACHINE_SMBUSTGT_H
#define MAME_MACHINE_SMBUSTGT_H

#pragma once

class device_smbus_target_interface : public device_interface
{
public:
	virtual void smbus_send_byte(uint8_t data) = 0;
	virtual uint8_t smbus_receive_byte() = 0;
	virtual void smbus_write_byte(uint8_t command, uint8_t data) = 0;
	virtual uint8_t smbus_read_byte(uint8_t command) = 0;

protected:
	device_smbus_target_interface(const machine_config &mconfig, device_t &device) : device_interface(device, "smbus") { }
};

#endif // MAME_MACHINE_SMBUSTGT_H
