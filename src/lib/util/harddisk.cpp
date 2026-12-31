// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/***************************************************************************

    hardisk.c

    Generic MAME hard disk implementation, with differencing files

***************************************************************************/

#include "harddisk.h"

#include "chd.h"
#include "ioprocs.h"

#include "osdcore.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <tuple>


/*-------------------------------------------------
    read_ahead - a second thread for the image

    Without it, the emulation stands still while
    the drive with the image moves its heads and
    while blocks are decompressed, which can take
    more than a tenth of a second when a game loads
    something. The thread reads what the computer
    has asked for and what follows it. While
    nothing is wanted, it reads the rest of the
    file once: after that, the operating system has
    it in memory.
-------------------------------------------------*/

class hard_disk_file::read_ahead
{
public:
	read_ahead(chd_file &file) :
		m_file(file),
		m_slots(std::max<uint32_t>(CACHE_BYTES / file.hunk_bytes(), 16)),
		m_ahead(std::max<uint32_t>(AHEAD_BYTES / file.hunk_bytes(), 1)),
		m_hunks(m_slots, NOTHING),
		m_data(size_t(m_slots) * file.hunk_bytes()),
		m_block(std::max(file.hunk_bytes(), PRELOAD_BYTES)),
		m_direct(file.hunk_bytes()),
		m_owner(std::this_thread::get_id()),
		m_queue(osd_work_queue_alloc(WORK_QUEUE_FLAG_IO))
	{
		m_preload = file.file_bytes() <= PRELOAD_LIMIT;
		osd_work_item_queue(m_queue, [] (void *param, int threadid) -> void * { reinterpret_cast<read_ahead *>(param)->run(); return nullptr; }, this, WORK_ITEM_FLAG_AUTO_RELEASE);
	}

	~read_ahead()
	{
		{
			std::lock_guard<std::mutex> const lock(m_mutex);
			m_stop = true;
		}
		m_changed.notify_all();
		osd_work_queue_free(m_queue);
	}

	void request(uint32_t unit, uint32_t count)
	{
		uint32_t const first = hunk_of(unit);
		uint32_t const end = uint32_t(std::min<uint64_t>(uint64_t(hunk_of(unit + std::max<uint32_t>(count, 1) - 1)) + 1 + m_ahead, m_file.hunk_count()));
		{
			std::lock_guard<std::mutex> const lock(m_mutex);
			if (first < m_first || first > m_next || (m_next - first) > m_slots)
				m_first = m_next = first; // it was reading something else, or this isn't in memory any more
			m_end = end;
			m_requested = osd_ticks();
		}
		m_changed.notify_all();
	}

	std::error_condition read(uint32_t unit, void *buffer)
	{
		uint32_t const hunk = hunk_of(unit);
		std::unique_lock<std::mutex> lock(m_mutex);
		uint8_t const *data = find(hunk);
		if (!data)
		{
			acquire(lock);
			data = find(hunk); // it may have been in the works
			if (!data)
			{
				lock.unlock();
				std::error_condition const err = m_file.read_hunk(hunk, &m_direct[0]);
				lock.lock();
				if (err)
				{
					release();
					return err;
				}
				data = store(hunk, &m_direct[0]);
			}
			release();
		}
		memcpy(buffer, data + offset_of(unit), m_file.unit_bytes());
		return std::error_condition();
	}

	std::error_condition write(uint32_t unit, void const *buffer)
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		acquire(lock);
		std::error_condition const err = m_file.write_units(unit, buffer);
		if (uint8_t *const data = find(hunk_of(unit)))
		{
			if (err)
				m_hunks[hunk_of(unit) % m_slots] = NOTHING;
			else
				memcpy(data + offset_of(unit), buffer, m_file.unit_bytes());
		}
		release();
		return err;
	}

	std::error_condition read_metadata(uint32_t tag, std::vector<uint8_t> &data)
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		acquire(lock);
		std::error_condition const err = m_file.read_metadata(tag, 0, data);
		release();
		return err;
	}

private:
	static constexpr uint32_t CACHE_BYTES = 8 * 1024 * 1024;
	static constexpr uint32_t AHEAD_BYTES = 1024 * 1024;
	static constexpr uint32_t PRELOAD_BYTES = 64 * 1024;    // at a time, the emulation may have to wait for it
	static constexpr uint64_t PRELOAD_LIMIT = uint64_t(2) << 30;
	static constexpr uint32_t NOTHING = ~uint32_t(0);

	uint32_t hunk_of(uint32_t unit) const { return uint32_t(uint64_t(unit) * m_file.unit_bytes() / m_file.hunk_bytes()); }
	uint32_t offset_of(uint32_t unit) const { return uint32_t(uint64_t(unit) * m_file.unit_bytes() % m_file.hunk_bytes()); }

	uint8_t *find(uint32_t hunk) { return (m_hunks[hunk % m_slots] == hunk) ? &m_data[size_t(hunk % m_slots) * m_file.hunk_bytes()] : nullptr; }

	uint8_t *store(uint32_t hunk, uint8_t const *data)
	{
		m_hunks[hunk % m_slots] = hunk;
		uint8_t *const result = find(hunk);
		memcpy(result, data, m_file.hunk_bytes());
		return result;
	}

	// The file can only do one thing at a time. The emulation takes precedence.
	void acquire(std::unique_lock<std::mutex> &lock)
	{
		m_waiting = true;
		m_changed.wait(lock, [this] { return !m_busy; });
		m_waiting = false;
		m_busy = true;
	}

	void release()
	{
		m_busy = false;
		m_changed.notify_all();
	}

	void run()
	{
		// there may be no threads at all
		if (std::this_thread::get_id() == m_owner)
			return;

		uint64_t position = 0;
		std::unique_lock<std::mutex> lock(m_mutex);
		while (!m_stop)
		{
			if (m_busy || m_waiting)
			{
				m_changed.wait(lock);
			}
			else if (m_next < m_end)
			{
				uint32_t const hunk = m_next++;
				if (find(hunk))
					continue;
				m_busy = true;
				lock.unlock();
				std::error_condition const err = m_file.read_hunk(hunk, &m_block[0]);
				lock.lock();
				if (err)
					m_next = m_end; // the emulation will find out by itself
				else
					store(hunk, &m_block[0]);
				release();
			}
			else if (m_preload)
			{
				// not in between: the heads of the drive would move to and fro
				if ((osd_ticks() - m_requested) < (osd_ticks_per_second() / 10))
				{
					m_changed.wait_for(lock, std::chrono::milliseconds(20));
					continue;
				}
				m_busy = true;
				lock.unlock();
				bool const more = m_file.preload(position, &m_block[0], PRELOAD_BYTES);
				lock.lock();
				m_preload = more;
				release();
			}
			else
			{
				m_changed.wait(lock);
			}
		}
	}

	chd_file &                  m_file;
	uint32_t const              m_slots;            // blocks in memory
	uint32_t const              m_ahead;            // blocks to read after what was asked for
	std::vector<uint32_t>       m_hunks;            // which one is where
	std::vector<uint8_t>        m_data;
	std::vector<uint8_t>        m_block;            // for the thread
	std::vector<uint8_t>        m_direct;           // for the emulation
	std::thread::id const       m_owner;

	std::mutex                  m_mutex;            // for everything below, and for the blocks in memory
	std::condition_variable     m_changed;
	bool                        m_stop = false;
	bool                        m_busy = false;     // one of the two uses the file
	bool                        m_waiting = false;  // the emulation wants to use it
	bool                        m_preload = false;  // the rest of the file isn't read yet
	uint32_t                    m_first = 0;        // the thread has read from here
	uint32_t                    m_next = 0;         // to here
	uint32_t                    m_end = 0;          // and wants to get here
	osd_ticks_t                 m_requested = 0;    // last request

	osd_work_queue *            m_queue;
};


/*-------------------------------------------------
    constructor - open a hard disk handle,
    given a chd_file
-------------------------------------------------*/

hard_disk_file::hard_disk_file(chd_file *_chd)
{
	chd = _chd;
	fhandle = nullptr;
	fileoffset = 0;

	std::string metadata;
	std::error_condition err;

	/* punt if no CHD */
	if (chd == nullptr)
		throw nullptr;

	/* read the hard disk metadata */
	err = _chd->read_metadata(HARD_DISK_METADATA_TAG, 0, metadata);
	if (err)
		throw nullptr;

	/* parse the metadata */
	if (sscanf(metadata.c_str(), HARD_DISK_METADATA_FORMAT, &hdinfo.cylinders, &hdinfo.heads, &hdinfo.sectors, &hdinfo.sectorbytes) != 4)
		throw nullptr;
}

hard_disk_file::hard_disk_file(util::random_read_write &corefile, uint32_t skipoffs)
{
	// bail if getting the file length fails
	std::uint64_t length;
	if (corefile.length(length))
		throw nullptr;

	chd = nullptr;
	fhandle = &corefile;
	hdinfo.sectorbytes = 512;
	hdinfo.cylinders = 0;
	hdinfo.heads = 0;
	hdinfo.sectors = 0;
	fileoffset = skipoffs;

	// attempt to guess geometry in case this is an ATA situation
	for (uint32_t totalsectors = (length - skipoffs) / hdinfo.sectorbytes; ; totalsectors++)
		for (uint32_t cursectors = 63; cursectors > 1; cursectors--)
			if (totalsectors % cursectors == 0)
			{
				uint32_t totalheads = totalsectors / cursectors;
				for (uint32_t curheads = 16; curheads > 1; curheads--)
					if (totalheads % curheads == 0)
					{
						hdinfo.cylinders = totalheads / curheads;
						hdinfo.heads = curheads;
						hdinfo.sectors = cursectors;
						osd_printf_verbose("Guessed CHS of %d/%d/%d\n", hdinfo.cylinders, hdinfo.heads, hdinfo.sectors);
						return;
					}
			}
}


/*-------------------------------------------------
    destructor - close a hard disk handle
-------------------------------------------------*/

hard_disk_file::~hard_disk_file()
{
	if (fhandle)
		fhandle->flush();
}


/*-------------------------------------------------
    read - read sectors from a hard disk
-------------------------------------------------*/

/**
 * @fn  bool read(uint32_t lbasector, void *buffer)
 *
 * @brief   Hard disk read.
 *
 * @param   lbasector       The sector number (Linear Block Address) to read.
 * @param   buffer          The buffer where the hard disk data will be placed.
 *
 * @return  True if the operation succeeded
 */

bool hard_disk_file::read(uint32_t lbasector, void *buffer)
{
	if (chd)
	{
		std::error_condition err = ahead ? ahead->read(lbasector, buffer) : chd->read_units(lbasector, buffer);
		return !err;
	}
	else
	{
		size_t actual = 0;
		std::error_condition err = fhandle->seek(fileoffset + (lbasector * hdinfo.sectorbytes), SEEK_SET);
		if (!err)
			std::tie(err, actual) = util::read(*fhandle, buffer, hdinfo.sectorbytes);
		return !err && (actual == hdinfo.sectorbytes);
	}
}


/*-------------------------------------------------
    write - write  sectors to a hard disk
-------------------------------------------------*/

/**
 * @fn  bool write(uint32_t lbasector, const void *buffer)
 *
 * @brief   Hard disk write.
 *
 * @param   lbasector       The sector number (Linear Block Address) to write.
 * @param   buffer          The buffer containing the data to write.
 *
 * @return  True if the operation succeeded
 */

bool hard_disk_file::write(uint32_t lbasector, const void *buffer)
{
	if (chd)
	{
		std::error_condition err = ahead ? ahead->write(lbasector, buffer) : chd->write_units(lbasector, buffer);
		return !err;
	}
	else
	{
		size_t actual = 0;
		std::error_condition err = fhandle->seek(fileoffset + (lbasector * hdinfo.sectorbytes), SEEK_SET);
		if (!err)
			std::tie(err, actual) = util::write(*fhandle, buffer, hdinfo.sectorbytes);
		return !err;
	}
}


/*-------------------------------------------------
    prefetch - announce that sectors will be read
-------------------------------------------------*/

void hard_disk_file::prefetch(uint32_t lbasector, uint32_t count)
{
	if (chd)
	{
		if (!ahead)
			ahead = std::make_unique<read_ahead>(*chd);
		ahead->request(lbasector, count);
	}
}


/*-------------------------------------------------
    set_block_size - sets the block size
    for a non-CHD-backed hard disk (a bare file).
-------------------------------------------------*/

/**
 * @fn  bool set_block_size(uint32_t blocksize)
 *
 * @brief   Hard disk set block size (works only for non-CHD-files)
 *
 * @param   blocksize       The block size of this hard disk, in bytes.
 *
 * @return  true on success, false on failure.  Failure means a CHD is in use and the CHD
 *          block size does not match the passed in size.  If a CHD is in use and the block
 *          sizes match, success is returned).
 */

bool hard_disk_file::set_block_size(uint32_t blocksize)
{
	if (chd)
	{
		// if the CHD block size matches our block size, we're OK.
		if (chd->unit_bytes() == blocksize)
		{
			return true;
		}

		// indicate failure, since we can't change the block size of a CHD.
		return false;
	}
	else
	{
		hdinfo.sectorbytes = blocksize;
		return true;
	}
}


std::error_condition hard_disk_file::read_metadata(uint32_t tag, std::vector<uint8_t> &data) const
{
	if (!chd)
		return std::error_condition(chd_file::error::METADATA_NOT_FOUND);
	return ahead ? ahead->read_metadata(tag, data) : chd->read_metadata(tag, 0, data);
}

std::error_condition hard_disk_file::get_inquiry_data(std::vector<uint8_t> &data) const
{
	return read_metadata(HARD_DISK_IDENT_METADATA_TAG, data);
}

std::error_condition hard_disk_file::get_cis_data(std::vector<uint8_t> &data) const
{
	return read_metadata(PCMCIA_CIS_METADATA_TAG, data);
}

std::error_condition hard_disk_file::get_disk_key_data(std::vector<uint8_t> &data) const
{
	return read_metadata(HARD_DISK_KEY_METADATA_TAG, data);
}
