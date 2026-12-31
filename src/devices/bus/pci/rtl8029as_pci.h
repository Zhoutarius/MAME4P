// license:BSD-3-Clause
// copyright-holders:

#ifndef MAME_BUS_PCI_RTL8029AS_PCI_H
#define MAME_BUS_PCI_RTL8029AS_PCI_H

#pragma once

#include "pci_slot.h"

#include "machine/dp8390.h"

class rtl8029as_pci_device : public pci_card_device
{
public:
	rtl8029as_pci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	rtl8029as_pci_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

//  virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

	virtual void config_map(address_map &map) override ATTR_COLD;

private:
	required_device<dp8390d_device> m_nic;

	u8 m_prom[16];
	u8 m_ram[0x4000];

	void map(address_map &map) ATTR_COLD;

	u8 regs_r(offs_t offset);
	void regs_w(offs_t offset, u8 data);
	u32 data_r(offs_t offset, u32 mem_mask = ~0);
	void data_w(offs_t offset, u32 data, u32 mem_mask = ~0);
	u8 reset_r();
	void reset_w(u8 data);

	u8 nic_mem_r(offs_t offset);
	void nic_mem_w(offs_t offset, u8 data);
};

DECLARE_DEVICE_TYPE(RTL8029AS_PCI, rtl8029as_pci_device)

#endif // MAME_BUS_PCI_RTL8029AS_PCI_H
