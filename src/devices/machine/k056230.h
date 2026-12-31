// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

    Konami 056230 LAN controller skeleton device

***************************************************************************/

#ifndef MAME_MACHINE_K056230_H
#define MAME_MACHINE_K056230_H

#pragma once

class k056230_device : public device_t
{
public:
	// construction/destruction
	k056230_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto irq_cb() { return m_irq_cb.bind(); }

	u32 ram_r(offs_t offset, u32 mem_mask = ~0);
	void ram_w(offs_t offset, u32 data, u32 mem_mask = ~0);

	virtual void regs_map(address_map &map) ATTR_COLD;

protected:
	k056230_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device-level overrides
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	memory_share_creator<u32> m_ram;

	devcb_write_line m_irq_cb;
	int m_irq_state = 0;
	u8 m_ctrl_reg = 0;
	u8 m_status = 0;
};

class k056230_viper_device : public k056230_device
{
public:
	// construction/destruction
	k056230_viper_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	virtual void regs_map(address_map &map) override ATTR_COLD;

protected:
	virtual void device_reset() override ATTR_COLD;

private:
	u8 m_control = 0;
	bool m_irq_enable = false;
	u8 m_unk[2]{};
};

// two chips on the same network, for boards that talk to each other in one cabinet
class k056230_linked_device : public k056230_device
{
public:
	// construction/destruction
	k056230_linked_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	template <typename T> void set_peer(T &&tag) { m_peer.set_tag(std::forward<T>(tag)); }

	// for an 8-bit data bus
	u8 ram8_r(offs_t offset);
	void ram8_w(offs_t offset, u8 data);

	virtual void regs_map(address_map &map) override ATTR_COLD;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	static constexpr unsigned SLOT_SIZE = 0x100;

	TIMER_CALLBACK_MEMBER(cycle_done);
	void control_w(u8 data);
	void set_irq(int state);
	void send_slot();

	required_device<k056230_linked_device> m_peer;
	emu_timer *m_cycle_timer = nullptr;
	u8 m_node_id = 0;
};

// device type definition
DECLARE_DEVICE_TYPE(K056230, k056230_device)
DECLARE_DEVICE_TYPE(K056230_VIPER, k056230_viper_device)
DECLARE_DEVICE_TYPE(K056230_LINKED, k056230_linked_device)

#endif // MAME_MACHINE_K056230_H
