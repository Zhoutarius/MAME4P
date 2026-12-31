// license:BSD-3-Clause
// copyright-holders:
/***************************************************************************************************

Realtek RTL8029AS based Network cards

List of OEM cards:
- D-Link SN-3200 (ibm5170:s3200pci)
- SMC EZ Card 10, SMC1208T (Midway Quicksilver II)
- ...

To software, this is an NE2000: a DP8390 with 16 KB of memory for the packets behind a data port.

TODO:
- Page 3 of the registers with the configuration (here the DP8390 has only pages 0 to 2);
- 93C46 EEPROM, the address is random;
- Optional ROMs for RTL8029AS extended modes;

***************************************************************************************************/

#include "emu.h"
#include "rtl8029as_pci.h"

#include "multibyte.h"

#define LOG_WARN      (1U << 1)

#define VERBOSE (LOG_GENERAL | LOG_WARN)
//#define LOG_OUTPUT_FUNC osd_printf_info
#include "logmacro.h"

#define LOGWARN(...)            LOGMASKED(LOG_WARN, __VA_ARGS__)


DEFINE_DEVICE_TYPE(RTL8029AS_PCI, rtl8029as_pci_device,   "rtl8029as_pci",   "Realtek RTL8029AS Full-Duplex Ethernet")



rtl8029as_pci_device::rtl8029as_pci_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: pci_card_device(mconfig, type, tag, owner, clock)
	, m_nic(*this, "nic")
{
	set_ids(0x10ec8029, 0x00, 0x020000, 0x10ec8029);
}

rtl8029as_pci_device::rtl8029as_pci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: rtl8029as_pci_device(mconfig, RTL8029AS_PCI, tag, owner, clock)
{
}

void rtl8029as_pci_device::device_add_mconfig(machine_config &config)
{
	DP8390D(config, m_nic);
	m_nic->irq_callback().set([this] (int state) { irq_pin_w(0, state); });
	m_nic->mem_read_callback().set(FUNC(rtl8029as_pci_device::nic_mem_r));
	m_nic->mem_write_callback().set(FUNC(rtl8029as_pci_device::nic_mem_w));
}

void rtl8029as_pci_device::device_start()
{
	pci_card_device::device_start();

	add_map(32, M_IO, FUNC(rtl8029as_pci_device::map));

	// INTA#
	intr_pin = 1;

	u8 mac[6];
	mac[0] = 0x00;
	mac[1] = 0xe0;
	mac[2] = 0x29;
	put_u24be(&mac[3], machine().rand());
	m_nic->set_mac(mac);

	std::fill(std::begin(m_ram), std::end(m_ram), 0);

	save_item(NAME(m_ram));
}

void rtl8029as_pci_device::device_reset()
{
	pci_card_device::device_reset();

	// Not indicated, assume zeroed
	command = 0x0000;
	// medium DEVSELB
	status = 0x0200;

	// the address of the card, and "W" in the last two bytes for a 16-bit card
	std::fill(std::begin(m_prom), std::end(m_prom), 0x57);
	std::copy_n(&m_nic->get_mac()[0], 6, std::begin(m_prom));

	remap_cb();
}

void rtl8029as_pci_device::config_map(address_map &map)
{
	pci_card_device::config_map(map);
}

void rtl8029as_pci_device::map(address_map &map)
{
	map(0x00, 0x0f).rw(FUNC(rtl8029as_pci_device::regs_r), FUNC(rtl8029as_pci_device::regs_w));
	map(0x10, 0x17).rw(FUNC(rtl8029as_pci_device::data_r), FUNC(rtl8029as_pci_device::data_w));
	map(0x18, 0x1f).rw(FUNC(rtl8029as_pci_device::reset_r), FUNC(rtl8029as_pci_device::reset_w));
}

u8 rtl8029as_pci_device::regs_r(offs_t offset)
{
	// "PC" on page 0 tells it from a DP8390
	if ((offset == 0x0a || offset == 0x0b) && !(m_nic->cs_read(0) & 0xc0))
		return (offset == 0x0a) ? 0x50 : 0x43;

	return m_nic->cs_read(offset);
}

void rtl8029as_pci_device::regs_w(offs_t offset, u8 data)
{
	m_nic->cs_write(offset, data);
}

// takes 8, 16 and 32 bits, the latter as two words
u32 rtl8029as_pci_device::data_r(offs_t offset, u32 mem_mask)
{
	u32 result = 0;
	if (!machine().side_effects_disabled())
	{
		if (ACCESSING_BITS_0_15)
			result |= m_nic->remote_read();
		if (ACCESSING_BITS_16_31)
			result |= u32(m_nic->remote_read()) << 16;
	}
	return result;
}

void rtl8029as_pci_device::data_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (ACCESSING_BITS_0_15)
		m_nic->remote_write(data & 0xffff);
	if (ACCESSING_BITS_16_31)
		m_nic->remote_write(data >> 16);
}

u8 rtl8029as_pci_device::reset_r()
{
	if (!machine().side_effects_disabled())
		m_nic->dp8390_reset(CLEAR_LINE);
	return 0;
}

void rtl8029as_pci_device::reset_w(u8 data)
{
	m_nic->dp8390_reset(ASSERT_LINE);
}

u8 rtl8029as_pci_device::nic_mem_r(offs_t offset)
{
	offset &= 0xffff;
	if (offset < 0x20)
		return m_prom[offset >> 1];
	if (offset >= 0x4000 && offset < 0x8000)
		return m_ram[offset - 0x4000];

	LOGWARN("%s: invalid packet memory read %04x\n", machine().describe_context(), offset);
	return 0xff;
}

void rtl8029as_pci_device::nic_mem_w(offs_t offset, u8 data)
{
	offset &= 0xffff;
	if (offset >= 0x4000 && offset < 0x8000)
		m_ram[offset - 0x4000] = data;
	else
		LOGWARN("%s: invalid packet memory write %04x = %02x\n", machine().describe_context(), offset, data);
}
