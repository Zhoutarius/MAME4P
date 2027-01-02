// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    parallelzlib.cpp

    zlib streams that several threads pack and unpack.

    After the end of the stream follows the index, all in little-endian
    order:

        12 bytes for each piece: packed length, length, Adler-32
         8 bytes: "ZPIECES1"
         4 bytes: number of pieces
         4 bytes: Adler-32 of the index without this footer

***************************************************************************/

#include "parallelzlib.h"

#include "multibyte.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <thread>


namespace util {

namespace {

constexpr std::uint32_t PIECE = 1U << 20;
constexpr char MAGIC[] = { 'Z', 'P', 'I', 'E', 'C', 'E', 'S', '1' };
constexpr std::size_t ENTRY_SIZE = 12, FOOTER_SIZE = 16;
constexpr std::uint8_t STREAM_HEADER[] = { 0x78, 0x01 }; // deflate, window of 32K, fastest level
constexpr std::uint8_t LAST_BLOCK[] = { 0x03, 0x00 }; // an empty block that is the last one
constexpr std::size_t STREAM_END = sizeof(LAST_BLOCK) + 4; // and the Adler-32 of everything

// two more than there are processors, so that none of them has to wait for the one that writes
std::size_t window()
{
	return std::clamp(std::thread::hardware_concurrency(), 1U, 32U) + 2;
}

} // anonymous namespace


//**************************************************************************
//  WRITING
//**************************************************************************

parallel_zlib_writer::parallel_zlib_writer(random_write &file, std::uint64_t offset, int level) :
	m_file(file),
	m_offset(offset),
	m_level(level),
	m_window(window())
{
	put(STREAM_HEADER, sizeof(STREAM_HEADER));
}


parallel_zlib_writer::~parallel_zlib_writer()
{
	// the threads may still be reading the caller's data
	for (auto &pending : m_pending)
		pending.wait();
}


std::error_condition parallel_zlib_writer::write(void const *data, std::size_t length)
{
	std::uint8_t const *bytes = reinterpret_cast<std::uint8_t const *>(data);
	if (length < PIECE)
	{
		m_collected.insert(m_collected.end(), bytes, bytes + length);
		if (m_collected.size() >= PIECE)
			flush_collected();
		return m_error;
	}

	flush_collected();
	while (length && !m_error)
	{
		std::uint32_t const part = std::min<std::size_t>(length, PIECE);
		make_room(m_window - 1);
		m_pending.emplace_back(std::async(std::launch::async, &pack, bytes, part, m_level));
		bytes += part;
		length -= part;
	}
	return m_error;
}


std::error_condition parallel_zlib_writer::finalize()
{
	flush_collected();
	make_room(0);
	if (m_error)
		return m_error;

	std::vector<std::uint8_t> end(std::begin(LAST_BLOCK), std::end(LAST_BLOCK));
	std::uint32_t adler = adler32(0, nullptr, 0);
	for (entry const &e : m_index)
		adler = adler32_combine(adler, e.adler, e.length);
	end.resize(STREAM_END + m_index.size() * ENTRY_SIZE + FOOTER_SIZE);
	put_u32be(&end[sizeof(LAST_BLOCK)], adler);

	std::uint8_t *const index = &end[STREAM_END];
	std::uint8_t *to = index;
	for (entry const &e : m_index)
	{
		put_u32le(to, e.packed);
		put_u32le(to + 4, e.length);
		put_u32le(to + 8, e.adler);
		to += ENTRY_SIZE;
	}
	std::memcpy(to, MAGIC, sizeof(MAGIC));
	put_u32le(to + 8, m_index.size());
	put_u32le(to + 12, adler32(adler32(0, nullptr, 0), index, to - index));
	return put(end.data(), end.size());
}


parallel_zlib_writer::piece parallel_zlib_writer::pack(std::uint8_t const *data, std::uint32_t length, int level)
{
	// memory that was never used is common, and always gives the same
	static piece const s_empty = pack_data(std::vector<std::uint8_t>(PIECE, 0).data(), PIECE, level);
	if (length == PIECE && !data[0] && !std::memcmp(data, data + 1, length - 1))
		return s_empty;
	return pack_data(data, length, level);
}


// an empty result means that it didn't work
parallel_zlib_writer::piece parallel_zlib_writer::pack_data(std::uint8_t const *data, std::uint32_t length, int level)
{
	piece result;
	result.length = length;
	result.adler = adler32(adler32(0, nullptr, 0), data, length);

	z_stream stream;
	std::memset(&stream, 0, sizeof(stream));
	if (deflateInit2(&stream, level, Z_DEFLATED, -MAX_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY) != Z_OK)
		return result;
	result.packed.resize(deflateBound(&stream, length) + 16); // and the end of the last block
	stream.next_in = const_cast<Bytef *>(data);
	stream.avail_in = length;
	stream.next_out = result.packed.data();
	stream.avail_out = result.packed.size();
	bool const good = (deflate(&stream, Z_SYNC_FLUSH) == Z_OK) && !stream.avail_in && stream.avail_out;
	result.packed.resize(good ? result.packed.size() - stream.avail_out : 0);
	result.packed.shrink_to_fit();
	deflateEnd(&stream);
	return result;
}


void parallel_zlib_writer::flush_collected()
{
	if (m_collected.empty())
		return;
	make_room(m_window - 1);
	m_pending.emplace_back(std::async(
			std::launch::async,
			[data = std::move(m_collected), level = m_level] { return pack(data.data(), data.size(), level); }));
	m_collected.clear();
}


// writes finished pieces until no more than the given number are left
void parallel_zlib_writer::make_room(std::size_t pieces)
{
	while (m_pending.size() > pieces)
	{
		piece const done = m_pending.front().get();
		m_pending.pop_front();
		if (done.packed.empty())
			m_error = std::errc::not_enough_memory;
		put(done.packed.data(), done.packed.size());
		m_index.emplace_back(entry{ std::uint32_t(done.packed.size()), done.length, done.adler });
	}
}


std::error_condition parallel_zlib_writer::put(void const *data, std::size_t length)
{
	if (!m_error)
	{
		auto const [err, written] = write_at(m_file, m_offset, data, length);
		m_offset += written;
		m_error = err;
	}
	return m_error;
}


//**************************************************************************
//  READING
//**************************************************************************

std::unique_ptr<parallel_zlib_reader> parallel_zlib_reader::open(random_read &file, std::uint64_t offset, std::uint64_t length)
{
	// the footer
	std::uint64_t const least = offset + sizeof(STREAM_HEADER) + STREAM_END + FOOTER_SIZE;
	std::uint8_t footer[FOOTER_SIZE];
	if (length < least)
		return nullptr;
	if (auto const [err, actual] = read_at(file, length - FOOTER_SIZE, footer, FOOTER_SIZE); err || (actual != FOOTER_SIZE))
		return nullptr;
	if (std::memcmp(footer, MAGIC, sizeof(MAGIC)))
		return nullptr;

	// the index
	std::uint64_t const count = get_u32le(&footer[8]);
	if ((length - least) / ENTRY_SIZE < count)
		return nullptr;
	std::uint64_t const index_offset = length - FOOTER_SIZE - (count * ENTRY_SIZE);
	std::vector<std::uint8_t> raw(count * ENTRY_SIZE);
	if (auto const [err, actual] = read_at(file, index_offset, raw.data(), raw.size()); err || (actual != raw.size()))
		return nullptr;
	if (get_u32le(&footer[12]) != adler32(adler32(0, nullptr, 0), raw.data(), raw.size()))
		return nullptr;

	std::vector<entry> index(count);
	std::uint64_t total = offset + sizeof(STREAM_HEADER) + STREAM_END;
	for (std::size_t i = 0; i < count; ++i)
	{
		std::uint8_t const *const from = &raw[i * ENTRY_SIZE];
		index[i] = entry{ get_u32le(from), get_u32le(from + 4), get_u32le(from + 8) };
		if (!index[i].packed || !index[i].length || (index[i].length >= 2 * PIECE))
			return nullptr;
		total += index[i].packed;
	}
	if (total != index_offset)
		return nullptr;
	return std::unique_ptr<parallel_zlib_reader>(new parallel_zlib_reader(file, offset + sizeof(STREAM_HEADER), std::move(index)));
}


parallel_zlib_reader::parallel_zlib_reader(random_read &file, std::uint64_t offset, std::vector<entry> &&index) :
	m_file(file),
	m_offset(offset),
	m_index(std::move(index)),
	m_next(0),
	m_position(0)
{
}


parallel_zlib_reader::~parallel_zlib_reader()
{
}


bool parallel_zlib_reader::read(void *data, std::size_t length)
{
	std::uint8_t *to = reinterpret_cast<std::uint8_t *>(data);
	std::deque<std::future<bool> > pending;
	std::size_t const limit = window();
	bool good = true;
	auto const wait = [&pending, &good] (std::size_t pieces)
	{
		while (pending.size() > pieces)
		{
			good = pending.front().get() && good;
			pending.pop_front();
		}
	};

	while (length && good)
	{
		// what is left of the last piece
		if (std::size_t const part = std::min(length, m_current.size() - m_position))
		{
			std::memcpy(to, &m_current[m_position], part);
			m_position += part;
			to += part;
			length -= part;
			continue;
		}

		std::vector<std::uint8_t> packed;
		if (m_next >= m_index.size())
			good = false;
		else if (entry const &next = m_index[m_next]; next.length <= length)
		{
			// a whole piece goes right to its place
			wait(limit - 1);
			good = good && get(packed);
			if (good)
				pending.emplace_back(std::async(
						std::launch::async,
						[packed = std::move(packed), to, next] { return unpack(packed, to, next); }));
			to += next.length;
			length -= next.length;
		}
		else
		{
			m_current.resize(next.length);
			m_position = 0;
			good = get(packed) && unpack(packed, m_current.data(), next);
		}
	}
	wait(0);
	return good;
}


// reads the next piece as it is in the file
bool parallel_zlib_reader::get(std::vector<std::uint8_t> &packed)
{
	packed.resize(m_index[m_next++].packed);
	auto const [err, actual] = read_at(m_file, m_offset, packed.data(), packed.size());
	m_offset += packed.size();
	return !err && (actual == packed.size());
}


bool parallel_zlib_reader::unpack(std::vector<std::uint8_t> const &packed, std::uint8_t *data, entry const &expected)
{
	z_stream stream;
	std::memset(&stream, 0, sizeof(stream));
	if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
		return false;
	stream.next_in = const_cast<Bytef *>(packed.data());
	stream.avail_in = packed.size();
	stream.next_out = data;
	stream.avail_out = expected.length;
	int const result = inflate(&stream, Z_SYNC_FLUSH);
	bool const complete = ((result == Z_OK) || (result == Z_BUF_ERROR)) && !stream.avail_out;
	inflateEnd(&stream);
	return complete && (adler32(adler32(0, nullptr, 0), data, expected.length) == expected.adler);
}

} // namespace util
