// license:BSD-3-Clause
// copyright-holders:Ryan Holtz
/*************************************************************

  Texas Instruments TSB12LV01A/TSB12LV01AI IEEE 1394-1995
  High-Speed Serial-Bus Link-Layer Controller

  Skeleton device

**************************************************************/

#include "emu.h"
#include "tsb12lv01a.h"

#include "emuopts.h"

#include "asio.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <map>
#include <random>
#include <thread>

#define LOG_READS       (1U << 1)
#define LOG_WRITES      (1U << 2)
#define LOG_UNKNOWNS    (1U << 3)
#define LOG_IRQS        (1U << 4)
#define LOG_ALL         (LOG_READS | LOG_WRITES | LOG_UNKNOWNS | LOG_IRQS)

#define VERBOSE         (LOG_ALL)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(TSB12LV01A, tsb12lv01a_device, "tsb12lv01a", "TSB12LV01A IEEE 1394 Link Controller")

tsb12lv01a_device::tsb12lv01a_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, TSB12LV01A, tag, owner, clock)
	, m_int_cb(*this)
	, m_phy_read_cb(*this, 0x00)
	, m_phy_write_cb(*this)
{
}

/*
    The cable to the other cabinets.  Copies of MAME send each other the packets by UDP.  Every copy
    needs the addresses of all others, separated by commas and with a port if it isn't
    -comm_remoteport.  Its own address may be in the list too.

      two computers:      mame thegrid -comm_remotehost <address of the other computer>
      on one computer:    mame thegrid -comm_localport 15120 -comm_remotehost localhost:15121,localhost:15122
                          mame thegrid -comm_localport 15121 -comm_remotehost localhost:15120,localhost:15122
                          mame thegrid -comm_localport 15122 -comm_remotehost localhost:15120,localhost:15121

    There is no cable with the default options.  The nodes are numbered by port, and by a random number
    if the ports are the same.  Whenever somebody comes or goes, there is a bus reset, like when a real
    cable is plugged in.

    The Grid starts anew if a packet is lost, or if the cabinets don't speak in turn.  So everybody
    confirms what has arrived, and the rest is sent again.  And each packet says what its sender had
    heard before: it waits until that has arrived here too.  On a real cable, everybody hears
    everything in the same order.

    The cabinets pass their turn around several times per picture.  A copy of MAME works through a
    picture at once and then waits for the next one, so every turn would take a picture's time.  So the
    copies tell each other how far they are, and nobody gets more than a moment ahead: about a
    millisecond, more if the network is slower than that.

      magic, port, random number, time in ticks, serial number of the next packet,
      number of others, for each other: port, random number, serial number expected next;
      number of packets, for each packet: serial number, words,
      number of others, for each other: port, random number, serial number expected next; data
*/
class tsb12lv01a_device::cable
{
public:
	using packet = std::vector<uint32_t>;

	cable(emu_options const &options) : m_socket(m_context)
	{
		std::string const hosts = options.comm_remotehost();
		std::string const localport = options.comm_localport();
		std::string const remoteport = options.comm_remoteport();
		if ((hosts.empty() || (hosts == "127.0.0.1")) && (localport == remoteport))
			return;

		std::error_code err;
		asio::ip::udp::resolver resolver(m_context);
		for (size_t start = 0; start <= hosts.length(); )
		{
			size_t const end = std::min(hosts.find(',', start), hosts.length());
			std::string const entry = hosts.substr(start, end - start);
			start = end + 1;
			size_t const colon = entry.find(':');
			std::string const port = (colon == std::string::npos) ? remoteport : entry.substr(colon + 1);
			auto const found = resolver.resolve(asio::ip::udp::v4(), entry.substr(0, colon), port, err);
			if (err || found.empty())
				osd_printf_error("Link: address %s not found\n", entry);
			else
				m_remotes.push_back(found.begin()->endpoint());
		}
		auto const local = asio::ip::make_address_v4(options.comm_localhost(), err);
		m_id[0] = atoi(localport.c_str());
		m_id[1] = std::random_device()();
		if (!err)
			m_socket.open(asio::ip::udp::v4(), err);
		if (!err)
			m_socket.bind(asio::ip::udp::endpoint(local, m_id[0]), err);
		if (!err)
			m_socket.non_blocking(true, err);
		if (err)
			osd_printf_error("Link: can't use port %s: %s\n", localport, err.message());
		m_ok = !err && !m_remotes.empty();
	}

	bool ok() const { return m_ok; }
	bool connected() const { return !m_peers.empty(); }
	unsigned nodes() const { return m_peers.size() + 1; }

	// the others with a lower number come first
	unsigned node() const { return std::distance(m_peers.begin(), m_peers.lower_bound(m_id)); }

	void send(packet &&data)
	{
		packet p{ uint32_t(data.size()), uint32_t(m_peers.size()) };
		for (auto const &[id, other] : m_peers)
			p.insert(p.end(), { id[0], id[1], other.delivered });
		p.insert(p.end(), data.begin(), data.end());
		m_sent.emplace_back(std::move(p));
		m_serial++;
		if (m_sent.size() > 1000)
			m_sent.pop_front();
		send(true);
	}

	// every 200 microseconds.  True if somebody came or went
	bool tick(std::deque<packet> &received)
	{
		m_ticks++;
		bool changed = poll();
		if (!(m_ticks % 100) || (!(m_ticks & 1) && !m_peers.empty()))
			send(false);
		if (!(m_ticks % 1000) && !m_peers.empty())
			measure();

		// wait for the others, but not for one that stands still, because it is paused for example
		auto const start = std::chrono::steady_clock::now();
		auto again = start + std::chrono::milliseconds(2);
		while (true)
		{
			peer *slow = nullptr;
			for (auto &[id, other] : m_peers)
				if (other.pacing && (int32_t(m_ticks - other.ticks - other.offset) > m_ahead))
					slow = &other;
			if (!slow)
				break;
			if (std::chrono::steady_clock::now() - start > std::chrono::milliseconds(250))
			{
				slow->pacing = false;
				break;
			}
			if (std::chrono::steady_clock::now() > again)
			{
				// our last message may be lost, then the others wait for us as well
				send(false);
				again = std::chrono::steady_clock::now() + std::chrono::milliseconds(2);
			}
			std::this_thread::yield();
			changed |= poll();
		}

		// three seconds without a sign of life
		for (auto it = m_peers.begin(); it != m_peers.end(); )
		{
			if (std::chrono::steady_clock::now() - it->second.heard > std::chrono::seconds(3))
			{
				it = m_peers.erase(it);
				changed = true;
			}
			else
				++it;
		}
		deliver(received);
		return changed;
	}

private:
	void send(bool fresh)
	{
		// forget what everybody has
		uint32_t const first = m_serial - m_sent.size();
		uint32_t have = m_serial;
		for (auto const &[id, other] : m_peers)
			if (other.known && (int32_t(other.has - have) < 0))
				have = other.has;
		if (int32_t(have - first) > 0)
			m_sent.erase(m_sent.begin(), m_sent.begin() + (have - first));

		// new packets go out at once, old ones again if there was time enough for an answer
		auto const time = std::chrono::steady_clock::now();
		bool const all = time - m_repeated > std::chrono::microseconds(1000 + m_ahead * 200);
		if (all)
			m_repeated = time;
		size_t next = all ? 0 : fresh ? (m_sent.size() - 1) : m_sent.size();
		do
		{
			packet out{ MAGIC, m_id[0], m_id[1], m_ticks, m_serial, uint32_t(m_peers.size()) };
			for (auto const &[id, other] : m_peers)
				out.insert(out.end(), { id[0], id[1], other.next });
			size_t const count = out.size();
			out.push_back(0);
			while ((next < m_sent.size()) && (!out[count] || (out.size() + m_sent[next].size() < 340)))
			{
				out[count]++;
				out.push_back(uint32_t(m_serial - m_sent.size() + next));
				out.insert(out.end(), m_sent[next].begin(), m_sent[next].end());
				next++;
			}
			send_words(std::move(out));
		} while (next < m_sent.size());
	}

	void send_words(packet &&out)
	{
		for (uint32_t &word : out)
			word = big_endianize_int32(word);
		for (auto const &remote : m_remotes)
		{
			std::error_code err;
			m_socket.send_to(asio::buffer(out), remote, 0, err);
			// it's normal that nobody listens there yet
			if (err && (err != asio::error::connection_refused) && (err != asio::error::would_block) && (err != m_error))
			{
				m_error = err;
				osd_printf_error("Link: can't send to %s: %s\n", remote.address().to_string(), err.message());
			}
		}
	}

	static uint32_t now()
	{
		return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	// the shortest way there and back in the last while says how far ahead anybody has to be let
	void measure()
	{
		if (m_round_trip != ~uint32_t(0))
			m_ahead = std::clamp<int>(m_round_trip * 3 / 2 / 200 + 2, 5, 60);
		m_round_trip = ~uint32_t(0);
		for (int i = 0; i < 4; i++)
			send_words({ PING, m_id[0], m_id[1], now() });
	}

	bool poll()
	{
		bool changed = false;
		uint32_t data[0x800];
		std::error_code err;
		asio::ip::udp::endpoint from;
		for (int errors = 0; errors < 16; )
		{
			size_t const words = m_socket.receive_from(asio::buffer(data), from, 0, err) / 4;
			if (err == asio::error::would_block || err == asio::error::try_again)
				break;
			if (err)
			{
				errors++; // nobody listens at one of the addresses yet
				continue;
			}
			for (size_t i = 0; i < words; i++)
				data[i] = big_endianize_int32(data[i]);
			if ((words == 4) && (data[0] == PING))
			{
				if ((data[1] != m_id[0]) || (data[2] != m_id[1]))
				{
					uint32_t const answer[2] = { big_endianize_int32(PONG), big_endianize_int32(data[3]) };
					m_socket.send_to(asio::buffer(answer), from, 0, err);
				}
				continue;
			}
			if ((words == 2) && (data[0] == PONG))
			{
				m_round_trip = std::min(m_round_trip, now() - data[1]);
				continue;
			}
			if ((words < 7) || (data[0] != MAGIC) || (data[5] > 64) || (7 + data[5] * 3 > words))
				continue;
			node_id const id{ data[1], data[2] };
			if (id == m_id)
				continue;
			auto const [it, fresh] = m_peers.try_emplace(id);
			changed |= fresh;
			peer &other = it->second;
			other.heard = std::chrono::steady_clock::now();
			if (!other.pacing || (int32_t(data[3] - other.ticks) > 0))
			{
				other.ticks = data[3];
				if (!other.pacing)
					other.offset = m_ticks - other.ticks;
				other.pacing = true;
			}
			if (fresh)
				other.next = other.delivered = data[4]; // what was sent before we met is of no interest
			for (unsigned i = 0; i < data[5]; i++)
				if ((data[6 + i * 3] == m_id[0]) && (data[7 + i * 3] == m_id[1]))
				{
					if (!other.known || (int32_t(data[8 + i * 3] - other.has) > 0))
						other.has = data[8 + i * 3];
					other.known = true;
				}
			size_t pos = 6 + data[5] * 3;
			for (uint32_t count = data[pos++]; count && (pos + 3 <= words); count--)
			{
				uint32_t const serial = data[pos];
				uint32_t const length = data[pos + 1] + 3 * data[pos + 2];
				if ((data[pos + 1] > words) || (data[pos + 2] > 64) || (pos + 3 + length > words))
					break;
				if (serial == other.next)
				{
					other.next++;
					other.waiting.emplace_back(serial, packet(&data[pos + 2], &data[pos + 3] + length));
				}
				pos += 3 + length;
			}
		}
		return changed;
	}

	using node_id = std::array<uint32_t, 2>;
	struct peer
	{
		uint32_t next = 0;          // serial number expected next
		uint32_t delivered = 0;     // the same for what the game got
		bool known = false;         // it has told what it has of ours
		uint32_t has = 0;           // our serial number it expects next
		bool pacing = false;        // we wait for this one
		uint32_t ticks = 0;         // how far it is
		uint32_t offset = 0;        // our time minus its time
		std::chrono::steady_clock::time_point heard;
		std::deque<std::pair<uint32_t, packet> > waiting;
	};

	void deliver(std::deque<packet> &received)
	{
		for (bool again = true; again; )
		{
			again = false;
			for (auto &[id, other] : m_peers)
			{
				while (!other.waiting.empty())
				{
					auto &[serial, p] = other.waiting.front();
					bool ready = true;
					for (unsigned i = 0; i < p[0]; i++)
					{
						auto const third = m_peers.find(node_id{ p[1 + i * 3], p[2 + i * 3] });
						if ((third != m_peers.end()) && (int32_t(third->second.delivered - p[3 + i * 3]) < 0))
							ready = false;
					}
					if (!ready)
						break;
					other.delivered = serial + 1;
					received.emplace_back(p.begin() + 1 + p[0] * 3, p.end());
					other.waiting.pop_front();
					again = true;
				}
			}
		}
	}

	static constexpr uint32_t MAGIC = 0x4d345043, PING = 0x4d345049, PONG = 0x4d34504f;

	asio::io_context m_context;
	asio::ip::udp::socket m_socket;
	std::vector<asio::ip::udp::endpoint> m_remotes;
	node_id m_id{ 0, 0 };
	std::map<node_id, peer> m_peers;
	std::deque<packet> m_sent;
	uint32_t m_serial = 0;
	std::error_code m_error;
	std::chrono::steady_clock::time_point m_repeated;
	uint32_t m_ticks = 0;
	int m_ahead = 5; // ticks
	uint32_t m_round_trip = ~uint32_t(0); // microseconds
	bool m_ok = false;
};

tsb12lv01a_device::~tsb12lv01a_device()
{
}

void tsb12lv01a_device::device_post_load()
{
	// the queues aren't saved, the other cabinets have gone on anyway
	m_atf.clear();
	m_grf.clear();
	m_grf_left.clear();
	m_grf_start = true;
	m_waiting.clear();
}

TIMER_CALLBACK_MEMBER(tsb12lv01a_device::cable_tick)
{
	if (m_cable->tick(m_waiting))
	{
		osd_printf_info("Link: %u cabinets, this is number %u\n", m_cable->nodes(), m_cable->node() + 1);
		m_waiting.clear();
		set_interrupt(INT_PHRST);
	}

	// packets wait while there is no room for them
	const uint32_t atf_size = (m_fifo_ctrl & FIFO_CTRL_ATF_SIZE_MASK) >> FIFO_CTRL_ATF_SIZE_SHIFT;
	const uint32_t itf_size = (m_fifo_ctrl & FIFO_CTRL_ITF_SIZE_MASK) >> FIFO_CTRL_ITF_SIZE_SHIFT;
	const uint32_t grf_size = 0x200 - (atf_size + itf_size);
	while (!m_waiting.empty() && (m_grf.empty() || (m_grf.size() + m_waiting.front().size() + 1 <= grf_size)))
	{
		receive(m_waiting.front().data(), m_waiting.front().size());
		m_waiting.pop_front();
	}
}

void tsb12lv01a_device::transmit()
{
	// speed, label, code | destination, address high | address low | length | data
	if ((m_atf.size() >= 4) && m_cable && m_cable->connected())
	{
		uint32_t const destination = m_atf[1] & 0xffff0000;
		m_atf[0] = destination | (m_atf[0] & 0xffff);
		m_atf[1] = ((0xffc0 | m_cable->node()) << 16) | (m_atf[1] & 0xffff);
		m_cable->send(std::move(m_atf));
	}
	m_atf.clear();
	set_interrupt(INT_TXRDY);
}

void tsb12lv01a_device::receive(const uint32_t *packet, unsigned words)
{
	unsigned const node = (packet[0] >> 16) & 0x3f;
	if ((words < 4) || !(m_ctrl & CTRL_RXAEN) || ((node != 0x3f) && (node != m_cable->node())))
		return;
	m_grf.push_back(0); // token
	m_grf.insert(m_grf.end(), packet, packet + words);
	m_grf_left.push_back(words + 1);
	set_interrupt(INT_RXDTA);
}

void tsb12lv01a_device::device_start()
{
	m_cable = std::make_unique<cable>(mconfig().options());
	if (m_cable->ok())
	{
		// timers are part of saved states, so there is none without a cable
		m_cable_timer = timer_alloc(FUNC(tsb12lv01a_device::cable_tick), this);
		m_cable_timer->adjust(attotime::from_usec(200), 0, attotime::from_usec(200));
	}
	else
		m_cable.reset();

	save_item(NAME(m_version));
	save_item(NAME(m_node_address));
	save_item(NAME(m_ctrl));
	save_item(NAME(m_int_status));
	save_item(NAME(m_int_mask));
	save_item(NAME(m_cycle_timer));
	save_item(NAME(m_isoch_port_num));
	save_item(NAME(m_fifo_ctrl));
	save_item(NAME(m_diag_ctrl));
	save_item(NAME(m_phy_access));
	save_item(NAME(m_atf_status));
	save_item(NAME(m_itf_status));
	save_item(NAME(m_grf_status));
}

void tsb12lv01a_device::device_reset()
{
	m_version = 0x30313042;
	m_node_address = 0xffff0000;
	m_ctrl = 0x00000000;
	m_int_status = 0x10000000;
	m_int_mask = 0x00000000;
	m_cycle_timer = 0x00000000;
	m_isoch_port_num = 0x00000000;
	m_fifo_ctrl = 0x00000000;
	m_diag_ctrl = 0x00000000;
	m_phy_access = 0x00000000;
	m_atf_status = 0x00000000;
	m_itf_status = 0x00000000;
	m_grf_status = 0x00000000;
}

void tsb12lv01a_device::phy_reset_w(int state)
{
	if (state)
	{
		set_interrupt(INT_PHRST);
	}
}

void tsb12lv01a_device::set_interrupt(uint32_t bit)
{
	m_int_status |= bit;
	LOGMASKED(LOG_IRQS, "Setting IRQ: %08x\n", bit);
	check_interrupts();
}

void tsb12lv01a_device::check_interrupts()
{
	const uint32_t active_bits = m_int_status & m_int_mask;
	if (active_bits & 0x7fffffff)
		m_int_status |= INT_INT;
	else
		m_int_status &= ~INT_INT;

	const int state = (m_int_status & m_int_mask & INT_INT) ? 1 : 0;
	LOGMASKED(LOG_IRQS, "Active IRQs: %08x, %sing IRQ\n", active_bits, state ? "rais" : "lower");
	m_int_cb(state);
}

void tsb12lv01a_device::reset_tx()
{
	// TODO
	set_interrupt(INT_TXRDY);
}

void tsb12lv01a_device::reset_rx()
{
}

void tsb12lv01a_device::clear_atf()
{
	m_atf.clear();
	const uint32_t atf_size = (m_fifo_ctrl & FIFO_CTRL_ATF_SIZE_MASK) >> FIFO_CTRL_ATF_SIZE_SHIFT;
	m_atf_status &= ~(ATF_STATUS_FULL | ATF_STATUS_CONERR | ATF_STATUS_ADRCOUNTER_MASK | ATF_STATUS_ATFSPACE_MASK);
	m_atf_status |= ATF_STATUS_EMPTY;
	m_atf_status |= (atf_size << ATF_STATUS_ATFSPACE_SHIFT);
}

void tsb12lv01a_device::clear_itf()
{
	const uint32_t itf_size = (m_fifo_ctrl & FIFO_CTRL_ITF_SIZE_MASK) >> FIFO_CTRL_ITF_SIZE_SHIFT;
	m_itf_status &= ~(ITF_STATUS_FULL | ITF_STATUS_ITFSPACE_MASK);
	m_itf_status |= ITF_STATUS_EMPTY;
	m_itf_status |= (itf_size << ITF_STATUS_ITFSPACE_SHIFT);
}

void tsb12lv01a_device::clear_grf()
{
	m_grf.clear();
	m_grf_start = true;
	m_grf_left.clear();
	const uint32_t atf_size = (m_fifo_ctrl & FIFO_CTRL_ATF_SIZE_MASK) >> FIFO_CTRL_ATF_SIZE_SHIFT;
	const uint32_t itf_size = (m_fifo_ctrl & FIFO_CTRL_ITF_SIZE_MASK) >> FIFO_CTRL_ITF_SIZE_SHIFT;
	const uint32_t grf_size = 0x200 - (atf_size + itf_size);
	m_grf_status &= ~(GRF_STATUS_CD | GRF_STATUS_PACCOM | GRF_STATUS_GRFTOTAL_MASK | GRF_STATUS_WRITECOUNT_MASK);
	m_grf_status |= GRF_STATUS_EMPTY;
	m_grf_status |= grf_size << GRF_STATUS_GRFSIZE_SHIFT;
}

uint32_t tsb12lv01a_device::read(offs_t offset)
{
	switch (offset)
	{
		case 0x00:
			LOGMASKED(LOG_READS, "%s: TSB12 Version register read: %08x\n", machine().describe_context(), m_version);
			return m_version;
		case 0x04:
			LOGMASKED(LOG_READS, "%s: TSB12 Node Address register read: %08x\n", machine().describe_context(), m_node_address);
			return m_node_address;
		case 0x08:
			LOGMASKED(LOG_READS, "%s: TSB12 Control register read: %08x\n", machine().describe_context(), m_ctrl);
			return m_ctrl;
		case 0x0c:
			LOGMASKED(LOG_READS, "%s: TSB12 Interrupt Status register read: %08x\n", machine().describe_context(), m_int_status);
			return m_int_status;
		case 0x10:
			LOGMASKED(LOG_READS, "%s: TSB12 Interrupt Mask register read: %08x\n", machine().describe_context(), m_int_mask);
			return m_int_mask;
		case 0x14:
			LOGMASKED(LOG_READS, "%s: TSB12 Cycle Timer register read: %08x\n", machine().describe_context(), m_cycle_timer);
			return m_cycle_timer;
		case 0x18:
			LOGMASKED(LOG_READS, "%s: TSB12 Isochronous Receive-Port Number register read: %08x\n", machine().describe_context(), m_isoch_port_num);
			return m_isoch_port_num;
		case 0x1c:
			LOGMASKED(LOG_READS, "%s: TSB12 FIFO Control register read: %08x\n", machine().describe_context(), m_fifo_ctrl);
			return m_fifo_ctrl;
		case 0x20:
			LOGMASKED(LOG_READS, "%s: TSB12 Diagnostic Control register read: %08x\n", machine().describe_context(), m_diag_ctrl);
			return m_diag_ctrl;
		case 0x24:
			LOGMASKED(LOG_READS, "%s: TSB12 Phy-Chip Access register read: %08x\n", machine().describe_context(), m_phy_access);
			return m_phy_access;
		case 0x30:
			LOGMASKED(LOG_READS, "%s: TSB12 Asynchronous Transmit-FIFO (ATF) register read: %08x\n", machine().describe_context(), m_atf_status);
			return m_atf_status;
		case 0x34:
			LOGMASKED(LOG_READS, "%s: TSB12 Isochronous Transmit-FIFO (ITF) register read: %08x\n", machine().describe_context(), m_itf_status);
			return m_itf_status;
		case 0x3c:
			LOGMASKED(LOG_READS, "%s: TSB12 General Receive-FIFO (GRF) register read: %08x\n", machine().describe_context(), m_grf_status);
			{
				uint32_t status = m_grf_status & ~(GRF_STATUS_EMPTY | GRF_STATUS_CD | GRF_STATUS_WRITECOUNT_MASK);
				if (m_grf.empty())
					return status | GRF_STATUS_EMPTY;
				// the number of words doesn't include the token.  CD: the next word is a token
				if (m_grf_start)
					status |= GRF_STATUS_CD;
				return status | ((m_grf_left.front() - 1) & GRF_STATUS_WRITECOUNT_MASK);
			}
		case 0xc0:
			{
				if (m_grf.empty())
					return 0;
				uint32_t const data = m_grf.front();
				if (!machine().side_effects_disabled())
				{
					m_grf.pop_front();
					m_grf_start = !--m_grf_left.front();
					if (m_grf_start)
						m_grf_left.pop_front();
				}
				return data;
			}
		default:
			LOGMASKED(LOG_READS | LOG_UNKNOWNS, "%s: TSB12 Unknown read: %08x\n", machine().describe_context(), offset << 2);
			return 0;
	}
}

void tsb12lv01a_device::write(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	switch (offset)
	{
		case 0x00:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Version register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x04:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Node Address register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x08:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Control register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			if (data & CTRL_RSTTX)
			{
				data &= ~CTRL_RSTTX;
				reset_tx();
			}
			if (data & CTRL_RSTRX)
			{
				data &= ~CTRL_RSTRX;
				reset_rx();
			}
			COMBINE_DATA(&m_ctrl);
			break;
		case 0x0c:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Interrupt Status register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			m_int_status &= ~data;
			check_interrupts();
			break;
		case 0x10:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Interrupt Mask register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			COMBINE_DATA(&m_int_mask);
			check_interrupts();
			break;
		case 0x14:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Cycle Timer register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x18:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Isochronous Receive-Port Number register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x1c:
			LOGMASKED(LOG_WRITES, "%s: TSB12 FIFO Control register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			m_fifo_ctrl &= ~FIFO_CTRL_RW_BITS;
			m_fifo_ctrl |= data & FIFO_CTRL_RW_BITS;
			if (data & FIFO_CTRL_CLRATF)
				clear_atf();
			if (data & FIFO_CTRL_CLRITF)
				clear_itf();
			if (data & FIFO_CTRL_CLRGRF)
				clear_grf();
			break;
		case 0x20:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Diagnostic Control register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x24:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Phy-Chip Access register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			if (data & PHY_WRPHY)
			{
				const uint8_t phy_addr = (data & PHY_PHYRGAD_MASK) >> PHY_PHYRGAD_SHIFT;
				const uint8_t phy_data = (data & PHY_PHYRGDATA_MASK) >> PHY_PHYRGDATA_SHIFT;
				m_phy_write_cb(phy_addr, phy_data);
			}
			if (data & PHY_RDPHY)
			{
				const uint8_t phy_addr = (data & PHY_PHYRGAD_MASK) >> PHY_PHYRGAD_SHIFT;
				m_phy_access &= ~PHY_PHYRXAD_MASK;
				m_phy_access |= phy_addr << PHY_PHYRXAD_SHIFT;
				m_phy_access &= ~PHY_PHYRXDATA_MASK;
				m_phy_access |= m_phy_read_cb(phy_addr);
				// number of the node, root, cable power
				if (phy_addr == 0 && m_cable && m_cable->connected())
					m_phy_access = (m_phy_access & ~0xff) | (m_cable->node() << 2) | ((m_cable->node() == m_cable->nodes() - 1) ? 2 : 0) | 1;

				if (phy_addr == 0)
				{
				}

				m_int_status |= INT_PHYRRX;
				check_interrupts();
			}

			m_phy_access &= ~(PHY_PHYRGAD_MASK | PHY_PHYRGDATA_MASK);
			m_phy_access |= data & (PHY_PHYRGAD_MASK | PHY_PHYRGDATA_MASK);
			break;
		case 0x30:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Asynchronous Transmit-FIFO (ATF) register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x34:
			LOGMASKED(LOG_WRITES, "%s: TSB12 Isochronous Transmit-FIFO (ITF) register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x3c:
			LOGMASKED(LOG_WRITES, "%s: TSB12 General Receive-FIFO (GRF) register write: %08x & %08x\n", machine().describe_context(), data, mem_mask);
			break;
		case 0x80: // first word of a packet
			m_atf.clear();
			m_atf.push_back(data);
			break;
		case 0x84:
			if (m_atf.size() < 0x200)
				m_atf.push_back(data);
			break;
		case 0x8c: // last word, send
			if (m_atf.size() < 0x200)
				m_atf.push_back(data);
			transmit();
			break;
		default:
			LOGMASKED(LOG_WRITES | LOG_UNKNOWNS, "%s: TSB12 Unknown write: %08x = %08x & %08x\n", machine().describe_context(), offset << 2, data, mem_mask);
			break;
	}
}
