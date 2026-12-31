// license:BSD-3-Clause
// copyright-holders: Angelo Salese

#ifndef MAME_MACHINE_W83877TF_H
#define MAME_MACHINE_W83877TF_H

#pragma once

#include "bus/isa/isa.h"
#include "imagedev/floppy.h"
#include "machine/ins8250.h"
#include "machine/pc_lpt.h"
#include "machine/upd765.h"

class w83877tf_device : public device_t,
						public device_isa16_card_interface,
						public device_memory_interface
{
public:
	w83877tf_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);
	virtual ~w83877tf_device();

	void remap(int space_id, offs_t start, offs_t end) override;

	void set_por_hefras(u8 value) { m_hefras = value; }
	void set_por_hefere(u8 value) { m_hefere = value; }
	void set_por_pnpcvs(u8 value) { m_pnpcvs = value; }

	// TODO: refactor, really akin to FDC37C669
	auto irq1() { return m_irq1_callback.bind(); }
	auto irq8() { return m_irq8_callback.bind(); }
	auto irq9() { return m_irq9_callback.bind(); }
	auto txd1() { return m_txd1_callback.bind(); }
	auto ndtr1() { return m_ndtr1_callback.bind(); }
	auto nrts1() { return m_nrts1_callback.bind(); }
	auto txd2() { return m_txd2_callback.bind(); }
	auto ndtr2() { return m_ndtr2_callback.bind(); }
	auto nrts2() { return m_nrts2_callback.bind(); }

	void rxd1_w(int state);
	void ndcd1_w(int state);
	void ndsr1_w(int state);
	void nri1_w(int state);
	void ncts1_w(int state);
	void rxd2_w(int state);
	void ndcd2_w(int state);
	void ndsr2_w(int state);
	void nri2_w(int state);
	void ncts2_w(int state);

	static void floppy_formats(format_registration &fr);
protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual space_config_vector memory_space_config() const override;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	virtual uint8_t dack_r(int line) override;
	virtual void dack_w(int line, uint8_t data) override;
	virtual void eop_w(int state) override;
	void update_dreq_mapping(int dreq, int logical);

private:
	const address_space_config m_space_config;

	required_device<n82077aa_device> m_fdc;
	required_device_array<ns16550_device, 2> m_com;
	required_device<pc_lpt_device> m_lpt;

	devcb_write_line m_irq1_callback;
	devcb_write_line m_irq8_callback;
	devcb_write_line m_irq9_callback;
	devcb_write_line m_txd1_callback;
	devcb_write_line m_ndtr1_callback;
	devcb_write_line m_nrts1_callback;
	devcb_write_line m_txd2_callback;
	devcb_write_line m_ndtr2_callback;
	devcb_write_line m_nrts2_callback;

	u8 m_index = 0;
	int m_dreq_mapping[4] = { -1, -1, -1, -1 };
	int m_last_dma_line = -1;

	u8 m_hefras = 0, m_hefere = 0;
	u8 m_lock_sequence = 0;
	u8 m_ipd = 0, m_pnpcvs = 1;
	u8 m_clkinsel = 0;

	u16 m_fdc_ad = 0;
	u8 m_fdc_iqs = 0;
	u8 m_fdc_dqs = 0;
	u8 m_fdctri = 0;
	u8 m_fdcpwd = 0;
	u8 m_fipurdwm = 0;
	u8 m_sel4fdd = 0;
	u8 m_fddmode = 0;
	u8 m_floppy_boot = 0;
	u8 m_floppy_mediaid = 0;
	u8 m_swwp = 0;
	u8 m_disfddwr = 0;
	u8 m_en3mode = 0;
	u8 m_invertz = 0;
	u8 m_fdd_mode = 0;
	u8 m_abchg = 0;

	u16 m_prt_ad = 0;
	u8 m_prt_iqs = 0, m_ecpirq = 0;
	u8 m_prt_dqs = 0;
	u8 m_prtmods = 0;
	u8 m_prtpwd = 0;
	u8 m_ecpfthr = 0;
	u8 m_eppver = 0;
	u8 m_prttri = 0;

	u16 m_uart_ad[2] = { };
	u8 m_uart_iqs[2] = { };
	u8 m_irqin_iqs = 0;
	u8 m_suamidi = 0;
	u8 m_submidi = 0;
	u8 m_uratri = 0;
	u8 m_urbtri = 0;
	u8 m_uart_pwd[2] = { };
	u8 m_rxw4c = 0;
	u8 m_txw4c = 0;
	u8 m_urirsel = 0;
	u8 m_tura = 0;
	u8 m_turb = 0;
	u8 m_tx2inv = 0;
	u8 m_rx2inv = 0;
	u8 m_ir_mode = 0;
	u8 m_hduplx = 0;
	u8 m_sirrx = 0;
	u8 m_sirtx = 0;
	u8 m_fasta = 0, m_fastb = 0;

	u16 m_pm1_ad = 0;

	u16 m_gpe_ad = 0;

	uint8_t read(offs_t offset);
	void write(offs_t offset, u8 data);

	void config_map(address_map &map) ATTR_COLD;

	void pnp_init();

	void irq_floppy_w(int state);
	void drq_floppy_w(int state);

	void irq_parallel_w(int state);

	void irq_serial1_w(int state);
	void txd_serial1_w(int state);
	void dtr_serial1_w(int state);
	void rts_serial1_w(int state);
	void irq_serial2_w(int state);
	void txd_serial2_w(int state);
	void dtr_serial2_w(int state);
	void rts_serial2_w(int state);

	void request_irq(int irq, int state);
	void request_dma(int dreq, int state);
};

DECLARE_DEVICE_TYPE(W83877TF, w83877tf_device);

#endif // MAME_MACHINE_W83877TF_H
