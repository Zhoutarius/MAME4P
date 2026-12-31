// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/**************************************************************************************************

Konami IC 056230 (LANC)

Device Notes:
-The custom IC itself
-64k shared ram
-LS161 4-bit binary counter
-PAL(056787) for racinfrc's sub board and plygonet.cpp
-PAL(056787A) for zr107.cpp, gticlub.cpp and thunderh's I/O board
-HYC2485S RS485 transceiver

TODO:
- nearly everything, currently a wrapper to make games happy and don't fail POSTs
- LANC part name for konami/viper.cpp

**************************************************************************************************/

#include "emu.h"
#include "k056230.h"

#include "endianness.h"

#define LOG_REG_READS   (1U << 1)
#define LOG_REG_WRITES  (1U << 2)
#define LOG_RAM_READS   (1U << 3)
#define LOG_RAM_WRITES  (1U << 4)
#define LOG_UNKNOWNS    (1U << 5)
#define LOG_ALL (LOG_REG_READS | LOG_REG_WRITES | LOG_RAM_READS | LOG_RAM_WRITES | LOG_UNKNOWNS)

#define VERBOSE (0)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(K056230, k056230_device, "k056230", "Konami 056230 LANC")
DEFINE_DEVICE_TYPE(K056230_VIPER, k056230_viper_device, "k056230_viper", "Konami Viper LANC")
DEFINE_DEVICE_TYPE(K056230_LINKED, k056230_linked_device, "k056230_linked", "Konami 056230 LANC (linked)")

k056230_device::k056230_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, type, tag, owner, clock)
	, m_ram(*this, "lanc_ram", 0x800U * 4, ENDIANNESS_BIG)
	, m_irq_cb(*this)
{
}

k056230_device::k056230_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: k056230_device(mconfig, K056230, tag, owner, clock)
{
}

void k056230_device::device_start()
{
	save_item(NAME(m_irq_state));
	save_item(NAME(m_status));
}

void k056230_device::device_reset()
{
	m_irq_state = CLEAR_LINE;
	m_status = 0x08;
}

void k056230_device::regs_map(address_map &map)
{
	map(0x00, 0x00).lrw8(
		NAME([this] (offs_t offset) {
			LOGMASKED(LOG_REG_READS, "%s: Status Register read %02x\n", machine().describe_context(), m_status);
			return m_status;
		}),
		NAME([this] (offs_t offset, u8 data) {
			LOGMASKED(LOG_REG_WRITES, "%s: Mode Register read %02x\n", machine().describe_context(), data);
		})
	),
	map(0x01, 0x01).lrw8(
		NAME([this] (offs_t offset) {
			const u8 res = 0x00;
			LOGMASKED(LOG_REG_READS, "%s: CRC Error Register read %02x\n", machine().describe_context(), res);
			return res;
		}),
		NAME([this] (offs_t offset, u8 data) {
			LOGMASKED(LOG_REG_WRITES, "%s: Control Register write %02x\n", machine().describe_context(), data);
			// TODO: This is a literal translation of the previous device behaviour, and is incorrect.
			// Namely it can't possibly ping irq state on the fly, needs some transaction from the receiver.
			const int old_state = m_irq_state;
			if (BIT(data, 5))
			{
				LOGMASKED(LOG_REG_WRITES, "%s: regs_w: Asserting IRQ\n", machine().describe_context());
				m_irq_state = ASSERT_LINE;
			}
			if (!BIT(data, 0))
			{
				LOGMASKED(LOG_REG_WRITES, "%s: regs_w: Clearing IRQ\n", machine().describe_context());
				m_irq_state = CLEAR_LINE;
			}
			if (old_state != m_irq_state)
			{
				m_irq_cb(m_irq_state);
			}
		})
	);
	map(0x02, 0x02).lw8(
		NAME([this] (offs_t offset, u8 data) {
			LOGMASKED(LOG_REG_WRITES, "%s: regs_w: Sub ID Register = %02x\n", machine().describe_context(), data);
		})
	);
}

u32 k056230_device::ram_r(offs_t offset, u32 mem_mask)
{
	const auto lanc_ram = util::big_endian_cast<const u32>(m_ram.target());
	u32 data = lanc_ram[offset & 0x7ff];
	LOGMASKED(LOG_RAM_READS, "%s: Network RAM read [%04x (%03x)]: %08x & %08x\n", machine().describe_context(), offset << 2, (offset & 0x7ff) << 2, data, mem_mask);
	return data;
}

void k056230_device::ram_w(offs_t offset, u32 data, u32 mem_mask)
{
	const auto lanc_ram = util::big_endian_cast<u32>(m_ram.target());
	LOGMASKED(LOG_RAM_WRITES, "%s: Network RAM write [%04x (%03x)] = %08x & %08x\n", machine().describe_context(), offset << 2, (offset & 0x7ff) << 2, data, mem_mask);
	COMBINE_DATA(&lanc_ram[offset & 0x7ff]);
}

/****************************************
 *
 * konami/viper.cpp superset overrides
 *
 ***************************************/

k056230_viper_device::k056230_viper_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: k056230_device(mconfig, K056230_VIPER, tag, owner, clock)
{
}

void k056230_viper_device::device_reset()
{
	k056230_device::device_reset();
	m_control = 0;
	m_irq_enable = false;
	m_unk[0] = m_unk[1] = 0;
}

void k056230_viper_device::regs_map(address_map &map)
{
	map(0x00, 0x00).lw8(
		NAME([this] (offs_t offset, u8 data) {
			LOGMASKED(LOG_REG_WRITES, "%s: network_id_w = %02x\n", machine().describe_context(), data);
		})
	);
	map(0x01, 0x01).lw8(
		NAME([this] (offs_t offset, u8 data) {
			// HACK: more irq bad juju
			if (!BIT(data, 0))
			{
				m_status = 0;
				m_irq_state = CLEAR_LINE;
			}
			else
			{
				if(m_irq_enable)
					m_irq_state = ASSERT_LINE;
			}

			if (BIT(data, 3))
				m_status = 0x10;

			m_irq_cb(m_irq_state);

			// TODO: is this readback-able?
			m_control = data;
			LOGMASKED(LOG_REG_WRITES, "%s: control_w: %02x\n", machine().describe_context(), m_control);
		})
	);
	map(0x02, 0x02).lr8(
		NAME([this] (offs_t offset) {
			LOGMASKED(LOG_REG_READS, "%s: status_r: %02x\n", machine().describe_context(), m_status);
			return m_status;
		})
	);
	// TODO: unknown regs
	map(0x03, 0x04).lrw8(
		NAME([this] (offs_t offset) {
			LOGMASKED(LOG_REG_READS, "%s: unk%d_r\n", machine().describe_context(), offset + 3, m_unk[offset]);
			return m_unk[offset];
		}),
		NAME([this] (offs_t offset, u8 data) {
			LOGMASKED(LOG_REG_WRITES, "%s: unk%d_w %02x\n", machine().describe_context(), offset + 3, m_unk[offset], data);
			m_unk[offset] = data;
		})
	);
	map(0x05, 0x05).lw8(
		NAME([this] (offs_t offset, u8 data) {
			// TODO: should sync if an irq is already there
			m_irq_enable = bool(BIT(data, 0));
			LOGMASKED(LOG_REG_WRITES, "%s: irq enable: %02x\n", machine().describe_context(), data);
		})
	);
}

/****************************************
 *
 * two linked chips (Operation Thunder Hurricane)
 *
 * The RAM has a slot of 0x100 bytes for each node. In a cycle, every node sends its own slot to the
 * same place in the RAM of the others.
 *
 * Control register, as far as Operation Thunder Hurricane shows it: bit 5 = take part, bit 0 = start a
 * cycle (only node 0 does). When a cycle is over, both get an interrupt. They write 0x04, then 0x00
 * while they use the RAM, and 0x26 when they are ready for the next cycle.
 *
 ***************************************/

k056230_linked_device::k056230_linked_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: k056230_device(mconfig, K056230_LINKED, tag, owner, clock)
	, m_peer(*this, finder_base::DUMMY_TAG)
{
}

void k056230_linked_device::device_start()
{
	k056230_device::device_start();

	m_cycle_timer = timer_alloc(FUNC(k056230_linked_device::cycle_done), this);

	save_item(NAME(m_ctrl_reg));
	save_item(NAME(m_node_id));
}

void k056230_linked_device::device_reset()
{
	k056230_device::device_reset();

	m_ctrl_reg = 0;
	m_node_id = 0;
	m_cycle_timer->adjust(attotime::never);
	m_irq_cb(CLEAR_LINE);
}

void k056230_linked_device::regs_map(address_map &map)
{
	map(0x00, 0x00).lrw8(
		NAME([this] (offs_t offset) { return m_status; }),
		NAME([this] (offs_t offset, u8 data) { m_node_id = data & 0x07; })
	);
	map(0x01, 0x01).lrw8(
		NAME([] (offs_t offset) { return 0x00; }), // CRC errors, a bit for each node
		NAME([this] (offs_t offset, u8 data) { control_w(data); })
	);
	map(0x02, 0x02).lw8(NAME([] (offs_t offset, u8 data) { })); // sub ID
}

u8 k056230_linked_device::ram8_r(offs_t offset)
{
	return util::big_endian_cast<const u8>(m_ram.target())[offset & 0x1fff];
}

void k056230_linked_device::ram8_w(offs_t offset, u8 data)
{
	util::big_endian_cast<u8>(m_ram.target())[offset & 0x1fff] = data;
}

void k056230_linked_device::set_irq(int state)
{
	if (m_irq_state != state)
	{
		m_irq_state = state;
		m_irq_cb(state);
	}
}

void k056230_linked_device::control_w(u8 data)
{
	m_ctrl_reg = data;

	if (!BIT(data, 5))
		set_irq(CLEAR_LINE);
	else if (BIT(data, 0) && m_cycle_timer->expire().is_never())
		m_cycle_timer->adjust(attotime::from_usec(500)); // guess: 64 bytes at 1 Mbit/s
}

void k056230_linked_device::send_slot()
{
	offs_t const base = m_node_id * SLOT_SIZE;
	for (offs_t i = 0; i < SLOT_SIZE; i++)
		m_peer->ram8_w(base + i, ram8_r(base + i));
}

TIMER_CALLBACK_MEMBER(k056230_linked_device::cycle_done)
{
	if (!BIT(m_ctrl_reg, 5))
		return;

	if (BIT(m_peer->m_ctrl_reg, 5) && (m_peer->m_node_id != m_node_id))
	{
		send_slot();
		m_peer->send_slot();
		m_peer->set_irq(ASSERT_LINE);
	}
	set_irq(ASSERT_LINE);
}
