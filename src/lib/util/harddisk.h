// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/***************************************************************************

    harddisk.h

    Generic MAME hard disk implementation, with differencing files

***************************************************************************/

#ifndef MAME_LIB_UTIL_HARDDISK_H
#define MAME_LIB_UTIL_HARDDISK_H

#pragma once

#include "utilfwd.h"

#include <cstdint>
#include <memory>
#include <system_error>
#include <vector>


class chd_file;

class hard_disk_file {
public:
	struct info
	{
		uint32_t          cylinders;
		uint32_t          heads;
		uint32_t          sectors;
		uint32_t          sectorbytes;
	};

	hard_disk_file(chd_file *chd);
	hard_disk_file(util::random_read_write &corefile, uint32_t skipoffs);

	~hard_disk_file();

	const info &get_info() const { return hdinfo; }

	bool set_block_size(uint32_t blocksize);

	bool read(uint32_t lbasector, void *buffer);
	bool write(uint32_t lbasector, const void *buffer);

	// These sectors will be read soon. From the first call on, another thread reads the image, see read_ahead.
	void prefetch(uint32_t lbasector, uint32_t count);

	std::error_condition get_inquiry_data(std::vector<uint8_t> &data) const;
	std::error_condition get_cis_data(std::vector<uint8_t> &data) const;
	std::error_condition get_disk_key_data(std::vector<uint8_t> &data) const;

private:
	class read_ahead;

	std::error_condition read_metadata(uint32_t tag, std::vector<uint8_t> &data) const;

	chd_file *                  chd;        // CHD file
	util::random_read_write *   fhandle;    // file if not a CHD
	info                        hdinfo;     // hard disk info
	uint32_t                    fileoffset; // offset in the file where the HDD image starts.  not valid for CHDs.
	std::unique_ptr<read_ahead> ahead;      // after the first prefetch
};

#endif // MAME_LIB_UTIL_HARDDISK_H
