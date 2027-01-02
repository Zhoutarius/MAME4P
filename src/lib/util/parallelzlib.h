// license:BSD-3-Clause
// copyright-holders:MAME4P
/// \file
/// \brief zlib streams that several threads pack and unpack
///
/// The data is packed in pieces that don't refer to each other. Together,
/// they are one ordinary zlib stream that any reader can unpack.  An index
/// after the end of the stream, where other readers never get to, tells
/// where the pieces are, so that they can be unpacked at the same time, too.
#ifndef MAME_LIB_UTIL_PARALLELZLIB_H
#define MAME_LIB_UTIL_PARALLELZLIB_H

#pragma once

#include "ioprocs.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <future>
#include <memory>
#include <system_error>
#include <vector>


namespace util {

class parallel_zlib_writer
{
public:
	/// \param [in] file The file to write to.
	/// \param [in] offset Where the stream starts in the file.
	/// \param [in] level zlib's compression level.
	parallel_zlib_writer(random_write &file, std::uint64_t offset, int level);
	~parallel_zlib_writer();

	/// \brief Write data
	///
	/// Long data isn't copied, and has to stay as it is until finalize()
	/// has returned.
	std::error_condition write(void const *data, std::size_t length);

	/// \brief Write what is left, the end of the stream, and the index
	std::error_condition finalize();

private:
	struct piece
	{
		std::vector<std::uint8_t> packed;
		std::uint32_t length, adler;
	};

	struct entry
	{
		std::uint32_t packed, length, adler;
	};

	static piece pack(std::uint8_t const *data, std::uint32_t length, int level);
	static piece pack_data(std::uint8_t const *data, std::uint32_t length, int level);
	void make_room(std::size_t pieces);
	void flush_collected();
	std::error_condition put(void const *data, std::size_t length);

	random_write &m_file;
	std::uint64_t m_offset;
	int const m_level;
	std::size_t const m_window;
	std::deque<std::future<piece> > m_pending;
	std::vector<std::uint8_t> m_collected;
	std::vector<entry> m_index;
	std::error_condition m_error;
};


class parallel_zlib_reader
{
public:
	/// \brief Open a stream that parallel_zlib_writer has written
	///
	/// \param [in] file The file to read from.
	/// \param [in] offset Where the stream starts in the file.
	/// \param [in] length Length of the file.
	/// \return The reader, or nullptr if the file has no valid index.
	static std::unique_ptr<parallel_zlib_reader> open(random_read &file, std::uint64_t offset, std::uint64_t length);

	~parallel_zlib_reader();

	/// \brief Read data
	///
	/// \return True if all of it was read and is as it was written.
	bool read(void *data, std::size_t length);

private:
	struct entry
	{
		std::uint32_t packed, length, adler;
	};

	parallel_zlib_reader(random_read &file, std::uint64_t offset, std::vector<entry> &&index);

	static bool unpack(std::vector<std::uint8_t> const &packed, std::uint8_t *data, entry const &expected);
	bool get(std::vector<std::uint8_t> &packed);

	random_read &m_file;
	std::uint64_t m_offset;
	std::vector<entry> m_index;
	std::size_t m_next;
	std::vector<std::uint8_t> m_current;
	std::size_t m_position;
};

} // namespace util

#endif // MAME_LIB_UTIL_PARALLELZLIB_H
