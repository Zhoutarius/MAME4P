// license:BSD-3-Clause
// copyright-holders:smf
/***************************************************************************

    idehd.h

    IDE hard disk

***************************************************************************/

#ifndef MAME_MACHINE_ATASTORAGE_H
#define MAME_MACHINE_ATASTORAGE_H

#pragma once

#include "atahle.h"

#include "imagedev/harddriv.h"

#include "harddisk.h"

#include <algorithm>


class ata_mass_storage_device_base : public ata_hle_device_base
{
public:
	uint16_t *identify_device_buffer() { return m_identify_buffer; }

	void set_master_password(const uint8_t *password)
	{
		m_master_password = password;
		m_master_password_enable = (password != nullptr);
	}

	void set_user_password(const uint8_t *password)
	{
		m_user_password = password;
		m_user_password_enable = (password != nullptr);
	}

	void set_dma_transfer_time(const attotime time) { m_dma_transfer_time = time; }

	// Without this, every sector is there at once, and a drive delivers hundreds of megabytes per second. With it, the drive
	// needs the time of a real one: the heads move, the sector has to come round, and then one sector after the other passes
	// them. It reads on after a command. What it has in its buffer can be fetched without waiting.
	struct mechanics
	{
		uint32_t sectors_per_second;    // read from the disk
		uint32_t buffer_sectors;        // size of the buffer
		uint32_t revolutions;           // per minute, 0 without moving parts
		attotime track_seek;            // to the next track
		attotime full_seek;             // over the whole disk
	};
	void set_mechanics(const mechanics &params) { m_mechanics = params; }

protected:
	ata_mass_storage_device_base(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	virtual void device_start() override ATTR_COLD;

	virtual int read_sector(uint32_t lba, void *buffer) = 0;
	virtual int write_sector(uint32_t lba, const void *buffer) = 0;
	virtual void prefetch(uint32_t lba, uint32_t count) { }
	virtual attotime seek_time();

	virtual void ide_build_identify_device();

	static const int IDE_DISK_SECTOR_SIZE = 512;
	virtual int sector_length() override { return IDE_DISK_SECTOR_SIZE; }
	virtual void process_buffer() override;
	virtual void fill_buffer() override;
	virtual bool is_ready() override { return true; }
	virtual void process_command() override;
	virtual void finished_command() override;
	virtual void perform_diagnostic() override;
	virtual void signature() override;

	int m_can_identify_device;
	uint16_t          m_num_cylinders;
	uint8_t           m_num_sectors;
	uint8_t           m_num_heads;

	virtual uint32_t lba_address();

private:
	void set_geometry(uint8_t sectors, uint8_t heads) { m_num_sectors = sectors; m_num_heads = heads; }
	void finished_read();
	void finished_write();
	void next_sector();
	void security_error();
	void read_first_sector();
	uint32_t next_block() const { return std::max<uint32_t>(std::min(m_block_count, m_sector_count), 1); }
	attotime time_until_read(uint32_t lba);
	void soft_reset() override;

	uint32_t          m_cur_lba;
	uint16_t          m_block_count;
	uint16_t          m_sectors_until_int;

	uint8_t           m_master_password_enable;
	uint8_t           m_user_password_enable;
	const uint8_t *   m_master_password;
	const uint8_t *   m_user_password;
	// DMA data transfer time for 1 sector
	attotime          m_dma_transfer_time;

	mechanics         m_mechanics;
	uint32_t          m_read_first;   // first sector read since the last movement of the heads
	uint32_t          m_read_lba;     // the sector which passes the heads
	attotime          m_read_time;    // at this time
	uint32_t          m_read_host;    // first sector the computer hasn't asked for yet
};

// ======================> ide_hdd_device_base

class ide_hdd_device_base : public ata_mass_storage_device_base
{
public:
	// Some images say they have more than 16 heads, which an ATA drive can't tell the host. They were made on a PC and
	// have the numbers that its BIOS calculated for the operating system. With this, such a drive reports 16 heads and
	// 63 sectors, as a real one of this size does, and the BIOS in the emulated machine does the calculation.
	void set_native_geometry(bool state) { m_native_geometry = state; }

protected:
	// construction/destruction
	ide_hdd_device_base(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	virtual int read_sector(uint32_t lba, void *buffer) override { return !m_image->exists() ? 0 : m_image->read(lba, buffer); }
	virtual int write_sector(uint32_t lba, const void *buffer) override { return !m_image->exists() ? 0 : m_image->write(lba, buffer); }
	virtual void prefetch(uint32_t lba, uint32_t count) override { if (m_image->exists()) m_image->prefetch(lba, count); }
	virtual uint8_t calculate_status() override;

	required_device<harddisk_image_device> m_image;

private:
	emu_timer *m_last_status_timer;
	bool m_native_geometry = false;
};


// ======================> cf_device_base

class cf_device_base : public ide_hdd_device_base
{
protected:
	// construction/destruction
	cf_device_base(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	virtual void ide_build_identify_device() override;
	virtual attotime seek_time() override;
	virtual uint8_t calculate_status() override { return ata_hle_device_base::calculate_status(); }
};

#endif // MAME_MACHINE_ATASTORAGE_H
