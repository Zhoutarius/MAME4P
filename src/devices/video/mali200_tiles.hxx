// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen, MAME4P
// Mali-200 tile renderer for several host threads.
//
// The pixel processor draws one tile of 16x16 pixels after the other, each with its own list of primitives. Once the
// lists are read, no tile depends on another, so host threads can draw them in any order.
//
// Fragment shaders are translated once per job and render state into operations on arrays, with one element for each
// pixel of the tile that a primitive covers. The compiler makes vector code of them.
//
// The results are those of the functional model in mali200_pp.hxx, mali200_texture.hxx and mali200_render.hxx: the
// expressions are the same, down to the order of evaluation. What isn't known here (shaders with loops, for instance),
// or causes an MMU fault, makes render() return false, and the functional model draws the job instead.

class mali200_device::tile_renderer
{
public:
	tile_renderer(mali200_device &device);
	~tile_renderer();

	void start(); // takes over a job; the threads read its lists and draw it
	void prepare_only(); // for comparisons: reads the lists
	bool finish(); // waits for the threads; false if the functional model has to draw the job
	u64 fragments() const; // how many the last job had
	void forget() { finish(); m_failed = false; } // for loaded states, whose jobs are complete
	void mappings_changed() { ++m_new_mapping; }
	char const *unknown() const { return m_unknown; } // what made the last job one for the functional model

	std::vector<u8> read_target(); // for comparisons: the pixels of the job's surfaces
	void write_target(std::vector<u8> const &data);

private:
	static constexpr int PIXELS = 256;
	static constexpr int LANES = 64;
	using lane = float[PIXELS];

	// The GPU's view of memory for one thread, without side effects. Translations are kept until the software tells the
	// MMU that they have changed.
	class memory
	{
	public:
		memory(mali200_device &device, u32 const (&mmu)[2]) : m_device(device), m_mmu(mmu) { m_read_tag.fill(~0U); m_write_tag.fill(~0U); }

		void begin(u32 mapping)
		{
			if (m_mapping != mapping)
			{
				m_read_tag.fill(~0U);
				m_write_tag.fill(~0U);
				m_mapping = mapping;
			}
		}

		u8 const *read_ptr(u32 address) { return lookup(address, false, m_read_tag, m_read_page); }
		u8 *write_ptr(u32 address) { return lookup(address, true, m_write_tag, m_write_page); }

		template <typename T> bool read(u32 address, T &data)
		{
			if ((address & 4095) + sizeof(T) <= 4096)
			{
				u8 const *const host = read_ptr(address);
				if (!host)
					return false;
				std::memcpy(&data, host, sizeof(T));
				return true;
			}
			u8 bytes[sizeof(T)];
			for (u32 i = 0; i < sizeof(T); ++i)
			{
				u8 const *const host = read_ptr(address + i);
				if (!host)
					return false;
				bytes[i] = *host;
			}
			std::memcpy(&data, bytes, sizeof(T));
			return true;
		}

		bool write(u32 address, u32 size, u64 data)
		{
			for (u32 i = 0; i < size; ++i)
			{
				u8 *const host = write_ptr(address + i);
				if (!host)
					return false;
				*host = u8(data >> (8 * i));
			}
			return true;
		}

		u8 *walk(u32 address, bool write) const
		{
			u32 physical = address & ~4095U;
			if (m_mmu[1] & 6)
				return nullptr;
			if (m_mmu[1] & 1)
			{
				u32 dte, pte;
				if (!table(m_mmu[0] + (address >> 22) * 4, dte) || !(dte & 1))
					return nullptr;
				if (!table((dte & ~4095U) + ((address >> 12) & 1023) * 4, pte) || !(pte & 1) || !(pte & (write ? 4 : 2)))
					return nullptr;
				physical = pte & ~4095U;
			}
			if (!(m_device.m_dma_page_permissions(physical) & (write ? 2 : 1)))
				return nullptr;
			return reinterpret_cast<u8 *>(write ? m_device.m_dma->get_write_ptr(physical) : m_device.m_dma->get_read_ptr(physical));
		}

	private:
		static constexpr u32 ENTRIES = 256;

		bool table(u32 address, u32 &entry) const
		{
			if (!(m_device.m_dma_page_permissions(address & ~4095U) & 1))
				return false;
			void const *const host = m_device.m_dma->get_read_ptr(address);
			if (!host)
				return false;
			entry = *reinterpret_cast<u32 const *>(host);
			return true;
		}

		u8 *lookup(u32 address, bool write, std::array<u32, ENTRIES> &tags, std::array<u8 *, ENTRIES> &pages)
		{
			u32 const page = address >> 12, slot = page & (ENTRIES - 1);
			if (tags[slot] != page)
			{
				u8 *const host = walk(address, write);
				if (!host)
					return nullptr;
				tags[slot] = page;
				pages[slot] = host;
			}
			return pages[slot] + (address & 4095);
		}

		mali200_device &m_device;
		u32 const (&m_mmu)[2];
		u32 m_mapping = ~0U;
		std::array<u32, ENTRIES> m_read_tag, m_write_tag;
		std::array<u8 *, ENTRIES> m_read_page, m_write_page;
	};

	// one level of a texture; the host addresses of its pages are looked up when they are first needed
	struct texture_level
	{
		u32 base = 0, width = 0, height = 0, stride = 0, tiles = 0, first_page = 0;
		std::vector<std::atomic<u8 const *> > pages;
	};

	// where a component lies in a texel; no bits: a constant
	struct component
	{
		u32 shift = 0, mask = 0;
		float divisor = 1, constant = 0;
	};

	struct palette;

	struct texture
	{
		u32 descriptor[16];
		u32 mapping = ~0U;
		pp_texture_state state;
		std::array<std::unique_ptr<texture_level>, 11> levels;
		component components[4];
		bool plain = false; // texels of integer components, no border: sample_plain()
		bool bytes = false; // plain, with four components of eight bits: sample_bytes()
		palette *colors = nullptr; // the one made of this texture for the job with this number
		u32 colors_job = 0;
	};

	// The colors that the 256 values of another texture select in this one. The first thread that needs them looks them up.
	struct palette
	{
		std::atomic<u32> ready; // 0: no, 1: somebody is at it, 2: yes
		float coordinate;
		alignas(64) float color[256][4];
	};

	struct operand
	{
		float constant = 0;
		int value = -1; // -1: the constant
	};

	enum class opcode : u8
	{
		// one result from up to three operands
		MUL, NOT, AND, OR, XOR, NE, GT, GE, EQ, MIN, MAX, MOV, ADD, FRACT, FLOOR, CEIL, SELECT, DIV, NEG, ABS, CLAMP, POSITIVE, TRUNC,
		RCP, SQRT, RSQRT, EXP2, LOG2, SIN, COS,
		// inputs of the fragment
		VARYING, POSITION, FRONT, TILE_COLOR, DEPTH,
		// four results
		TEXTURE
	};

	struct operation
	{
		opcode code;
		int dest[4] = { -1, -1, -1, -1 };
		operand source[3];
		u32 index = 0;
		float scale = 1;
		texture *sampler = nullptr;
		texture *numbers = nullptr; // a texture with the positions in the sampler's: sample_palette()
		palette *colors = nullptr;
	};

	struct program
	{
		std::vector<operation> operations;
		operand color[4], depth;
		bool discard = false, needs_w = false, needs_depth = false;
		u64 varyings = 0; // components that are read
	};

	struct draw_state
	{
		u32 state[16];
		program shader;
		u32 components = 0;
		u8 type[64];
		u16 offset[64];
	};

	struct primitive
	{
		u32 state, vertices, index[3], scissor;
		bool rectangle;
	};

	struct tile_list
	{
		u32 x, y, first, count;
	};

	struct worker
	{
		worker(tile_renderer &renderer) : owner(renderer), mem(renderer.m_device, renderer.m_mmu) { }

		tile_renderer &owner;
		memory mem;
		u64 fragments = 0;
		u32 x = 0, y = 0;
		alignas(64) lane color[4];
		alignas(64) lane depth;
		alignas(64) u8 stencil[PIXELS];
		alignas(64) u8 dirty[PIXELS];

		// the fragments of the primitive being drawn
		alignas(64) lane weight[3];
		alignas(64) lane inverse_w, fragment_depth;
		alignas(64) u8 pixel[PIXELS];
		alignas(64) u8 pass[PIXELS];
		float vertex[3][4], varying[3][64];
		bool front = false;
		alignas(64) lane source[4], target[4], source_factor[4], target_factor[4], result;
		alignas(64) lane lanes[LANES + 5]; // the last ones are for sample_palette()
	};

	// Reads texels. Successive ones are often in the same block of a tiled texture.
	template <typename T> class reader
	{
	public:
		reader(worker &w, texture const &tex, texture_level &level) : m_memory(w.mem), m_pages(level.pages.data()), m_base(level.base),
				m_tiles(level.tiles), m_stride(level.stride), m_first_page(level.first_page), m_tiled(tex.state.layout == 3) { }

		bool tiled() const { return m_tiled; }

		// a block of 16x16 texels in their order, if it is in one page
		T const *block(u32 x, u32 y)
		{
			u32 const number = (y >> 4) * m_tiles + (x >> 4);
			if (number != m_last)
			{
				u32 const address = m_base + number * 256 * u32(sizeof(T));
				m_last = number;
				m_block = (address & 4095) + 256 * u32(sizeof(T)) <= 4096 ? reinterpret_cast<T const *>(look_up(address)) : nullptr;
			}
			return m_block;
		}

		// any texel; nullptr for a fault
		T const *single(u32 x, u32 y);

	private:
		u8 const *look_up(u32 address)
		{
			std::atomic<u8 const *> &page = m_pages[(address >> 12) - m_first_page];
			u8 const *host = page.load(std::memory_order_relaxed);
			if (UNEXPECTED(!host))
			{
				host = m_memory.walk(address, false);
				if (!host)
					return nullptr;
				page.store(host, std::memory_order_relaxed);
			}
			return host + (address & 4095);
		}

		memory &m_memory;
		std::atomic<u8 const *> *const m_pages;
		u32 const m_base, m_tiles, m_stride, m_first_page;
		bool const m_tiled;
		u32 m_last = ~0U;
		T const *m_block = nullptr;
	};

	static constexpr int rounded(int count) { return (count + 7) & ~7; }

	bool unknown(char const *reason) { if (!m_unknown) m_unknown = reason; return false; }
	bool read_lists();
	bool translate_state(u32 address, draw_state &draw);
	bool translate_shader(draw_state &draw);
	texture *find_texture(u32 pointer, bool all_levels);
	bool prepare_level(texture &tex, u32 number);
	void optimize(program &shader, int values, bool &fits);
	palette *find_palette(texture &tex, float coordinate);
	static float evaluate(opcode code, float a, float b, float c, float scale);

	void thread_main(u32 number);
	void copy_registers();
	void prepare();
	bool prepare_job();
	void draw_tiles(worker &w);
	bool draw(worker &w, primitive const &prim);
	void execute(worker &w, program const &shader, int count);
	bool sample(worker &w, operation const &op, int count);
	bool sample_plain(worker &w, operation const &op, texture_level &level, bool nearest, int count);
	bool sample_bytes(worker &w, operation const &op, texture_level &level, lane const &u, lane const &v, int count);
	void sample_palette(worker &w, operation const &op, int count);
	static bool scale_position(worker &w, operand const (&source)[3], texture const &tex, texture_level const &level, lane &u, lane &v, int count);
	static void wrap(int *position, u32 size, u32 mode, int count);
	static void convert(float *to, u32 const *texels, texture const &tex, component const &c, int n);
	template <typename T> static bool fetch(worker &w, texture const &tex, texture_level &level, int const *x, int const *y, u32 *texels, int count);
	static bool fetch_nearest(worker &w, texture const &tex, texture_level &level, lane const &u, lane const &v, u32 *texels, int count);
	template <typename T> static bool fetch_four(worker &w, texture const &tex, texture_level &level, int const (&x)[2][PIXELS], int const (&y)[2][PIXELS], u32 (&texels)[4][PIXELS], int count);
	static void describe_components(texture &tex);
	bool texel(worker &w, texture const &tex, texture_level &level, int sx, int sy, float *result);
	bool write_back(worker &w);

	mali200_device &m_device;
	std::vector<std::unique_ptr<worker> > m_workers; // the first is for the emulation's thread, when it has to wait
	std::vector<std::thread> m_threads;
	std::mutex m_mutex;
	std::condition_variable m_wake, m_prepared, m_done;
	u32 m_job; // these three are protected by the mutex
	u32 m_busy;
	bool m_quit;
	u32 m_mmu[2];
	memory m_memory;
	u32 m_mapping;
	u32 m_pp[0x400 / 4];
	std::vector<tile_list> m_tiles;
	std::vector<primitive> m_primitives;
	std::vector<std::array<u32, 4> > m_scissors;
	std::vector<std::unique_ptr<draw_state> > m_states;
	size_t m_state_count;
	std::unordered_map<u32, u32> m_state_numbers;
	std::unordered_map<u32, std::unique_ptr<texture> > m_textures;
	std::vector<std::unique_ptr<palette> > m_palettes;
	size_t m_palette_count;
	u32 m_number; // of the job
	std::atomic<u32> m_next_tile;
	std::atomic<bool> m_failed;
	char const *m_unknown;
	bool m_running;
	u32 m_new_mapping; // for the next job
	std::atomic<bool> m_claimed; // somebody reads the lists
	bool m_ready; // they are complete; protected by the mutex
};


mali200_device::tile_renderer::tile_renderer(mali200_device &device)
	: m_device(device)
	, m_job(0)
	, m_busy(0)
	, m_quit(false)
	, m_mmu{ 0, 0 }
	, m_memory(device, m_mmu)
	, m_mapping(0)
	, m_state_count(0)
	, m_palette_count(0)
	, m_number(0)
	, m_next_tile(0)
	, m_failed(false)
	, m_unknown(nullptr)
	, m_running(false)
	, m_new_mapping(0)
	, m_claimed(true)
	, m_ready(true)
{
	// One thread for each core: MAME's work queues stop at four.
	u32 const threads = std::clamp(std::thread::hardware_concurrency(), 1U, 16U);
	for (u32 i = 0; i < threads; ++i)
		m_workers.emplace_back(std::make_unique<worker>(*this));
#if defined(__APPLE__)
	// The emulation waits for these threads. With the usual lower class, macOS lets other programs go first.
	qos_class_t const qos = qos_class_self();
	for (u32 i = 1; i < threads; ++i)
		m_threads.emplace_back([this, i, qos] { pthread_set_qos_class_self_np(qos, 0); thread_main(i); });
#else
	for (u32 i = 1; i < threads; ++i)
		m_threads.emplace_back([this, i] { thread_main(i); });
#endif
}

mali200_device::tile_renderer::~tile_renderer()
{
	finish();
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_quit = true;
	}
	m_wake.notify_all();
	for (std::thread &thread : m_threads)
		thread.join();
}


//-------------------------------------------------
//  the lists of a job
//-------------------------------------------------

bool mali200_device::tile_renderer::read_lists()
{
	m_tiles.clear();
	m_primitives.clear();
	m_scissors.clear();
	m_state_count = 0;
	m_state_numbers.clear();
	m_palette_count = 0;
	++m_number;
	m_scissors.push_back({ 0, 32767, 0, 32767 });

	u32 address = m_pp[0], state_base = m_pp[1], vertex_base = m_pp[2];
	std::array<std::pair<u32, u32>, 256> states; // recent ones and their numbers
	states.fill({ ~0U, 0 });
	u32 page = ~0U; // the last one that was read
	u8 const *host = nullptr;
	std::vector<u32> stack;
	for (u32 commands = 0; commands < 16U * 1'048'576; ++commands)
	{
		u32 word[2];
		if (address & 7)
		{
			if (!m_memory.read(address, word[0]) || !m_memory.read(address + 4, word[1]))
				return unknown("fault in a list");
		}
		else
		{
			if ((address >> 12) != page)
			{
				page = address >> 12;
				host = m_memory.read_ptr(address & ~4095U);
				if (!host)
					return unknown("fault in a list");
			}
			std::memcpy(word, host + (address & 4095), sizeof(word));
		}
		u32 const lo = word[0], hi = word[1];
		address += 8;
		if ((hi & 0xfc000000) == 0xb8000000)
		{
			m_tiles.push_back({ hi & 255, (hi >> 8) & 255, u32(m_primitives.size()), 0 });
		}
		else if (hi == 0xbc000000)
		{
			return true;
		}
		else if ((hi & 0xfc000000) == 0xb0000000)
		{
			if (!lo)
			{
				if (stack.empty())
					return true;
				address = stack.back();
				stack.pop_back();
			}
			else
			{
				if (stack.size() >= 32)
					return unknown("lists nested too deeply");
				if (lo & 2)
					stack.push_back(address);
				address = (lo & 0x1ffffffc) << 3;
			}
		}
		else if ((hi & 0xc0000000) == 0x80000000 && (hi & 0x3c000000) == 0)
		{
			state_base = lo << 3;
			vertex_base = (hi & 0x03ffffff) << 6;
		}
		else if ((hi & 0xf0000000) == 0x70000000)
		{
			std::array<u32, 4> const scissor{ (lo >> 30) | ((hi & 0x1fff) << 2), (hi >> 13) & 0x7fff, lo & 0x7fff, (lo >> 15) & 0x7fff };
			if (scissor != m_scissors.back())
				m_scissors.push_back(scissor);
		}
		else if ((hi & 0xf8000000) == 0 || (hi & 0xf8000000) == 0x20000000)
		{
			if (m_tiles.empty())
				return unknown("primitive outside a tile");
			u64 const packet = u64(hi) << 32 | lo;
			u32 const state = state_base + ((hi >> 19) & 255) * 64;
			auto &[last_state, last_number] = states[(state >> 6) % states.size()];
			if (state != last_state)
			{
				auto const entry = m_state_numbers.try_emplace(state, u32(m_state_count));
				if (entry.second)
				{
					if (m_state_count == m_states.size())
						m_states.emplace_back(std::make_unique<draw_state>());
					if (!translate_state(state, *m_states[m_state_count]))
						return false;
					++m_state_count;
				}
				last_state = state;
				last_number = entry.first->second;
			}
			m_primitives.push_back({ last_number, vertex_base,
					{ u32(packet & 0x1ffff), u32((packet >> 17) & 0x1ffff), u32((packet >> 34) & 0x1ffff) },
					u32(m_scissors.size() - 1), bool(BIT(hi, 29)) });
			++m_tiles.back().count;
		}
		else
		{
			return unknown("packet");
		}
	}
	return unknown("length of a list");
}

bool mali200_device::tile_renderer::translate_state(u32 address, draw_state &draw)
{
	if (!m_memory.read(address, draw.state))
		return unknown("fault in a render state");
	u32 const *const state = draw.state;
	u32 const stride = (state[13] & 31) * 8;
	u32 offset = 0;
	draw.components = 0;
	for (u32 slot = 0; slot < 12 && offset < stride; ++slot)
	{
		u32 const type = slot < 10 ? (state[10] >> (slot * 3)) & 7
				: slot == 10 ? ((state[10] >> 30) | ((state[15] & 1) << 2))
				: ((state[15] >> 1) & 7);
		u32 const components = type == 1 || type == 3 || type == 4 || type == 5 ? 2 : 4;
		u32 const size = type < 2 ? 4 : type < 6 ? 2 : 1;
		for (u32 c = 0; c < components; ++c)
		{
			draw.type[draw.components] = type;
			draw.offset[draw.components++] = offset + c * size;
		}
		offset += components * size;
	}
	return translate_shader(draw);
}


//-------------------------------------------------
//  textures
//-------------------------------------------------

mali200_device::tile_renderer::texture *mali200_device::tile_renderer::find_texture(u32 pointer, bool all_levels)
{
	u32 address, descriptor[16];
	if (!m_memory.read(pointer, address) || !m_memory.read(address & ~63U, descriptor))
		return unknown("fault in a texture descriptor"), nullptr;

	// descriptors of a job may share an address with those of an earlier one
	std::unique_ptr<texture> &entry = m_textures[address & ~63U];
	bool const same = entry && !std::memcmp(entry->descriptor, descriptor, sizeof(descriptor));
	if (!same)
	{
		entry = std::make_unique<texture>();
		std::copy(std::begin(descriptor), std::end(descriptor), std::begin(entry->descriptor));
		pp_decode_texture(descriptor, entry->state);
		describe_components(*entry);
	}
	texture &tex = *entry;
	if (tex.mapping != m_mapping)
	{
		for (auto &level : tex.levels)
			level.reset();
		tex.mapping = m_mapping;
	}
	for (u32 level = 0; level <= (all_levels ? tex.state.max_level : 0); ++level)
		if (!prepare_level(tex, level))
			return nullptr;
	return &tex;
}

void mali200_device::tile_renderer::describe_components(texture &tex)
{
	pp_texture_state const &state = tex.state;
	component (&c)[4] = tex.components;
	auto const field = [] (u32 shift, u32 bits)
	{
		component result;
		result.shift = shift;
		result.mask = (1U << bits) - 1;
		result.divisor = result.mask;
		return result;
	};
	component one;
	one.constant = 1;
	c[0] = c[1] = c[2] = component();
	c[3] = one;
	tex.plain = state.layout == 3 || !(state.explicit_stride && (state.stride & (state.size - 1)));
	switch (state.format)
	{
	case 0x09: c[0] = c[1] = c[2] = field(0, 8); break;
	case 0x0a: c[3] = field(0, 8); break;
	case 0x0b: c[0] = c[1] = c[2] = c[3] = field(0, 8); break;
	case 0x0e: c[0] = field(0, 5); c[1] = field(5, 6); c[2] = field(11, 5); break;
	case 0x0f: c[0] = field(1, 5); c[1] = field(6, 5); c[2] = field(11, 5); c[3] = field(0, 1); break;
	case 0x10: c[0] = field(4, 4); c[1] = field(8, 4); c[2] = field(12, 4); c[3] = field(0, 4); break;
	case 0x11: c[0] = c[1] = c[2] = field(0, 8); c[3] = field(8, 8); break;
	case 0x16: c[3] = field(24, 8); [[fallthrough]];
	case 0x17: c[0] = field(0, 8); c[1] = field(8, 8); c[2] = field(16, 8); break;
	default: tex.plain = false; break;
	}
	if (state.reverse)
	{
		std::swap(c[0], c[3]);
		std::swap(c[1], c[2]);
	}
	if (state.swap_rb)
		std::swap(c[0], c[2]);
	for (u32 const mode : { state.wrap_s, state.wrap_t })
		if (mode != 0 && mode != 1 && mode != 4)
			tex.plain = false;
	tex.bytes = tex.plain && state.size == 4 && state.range != 3;
	for (component const &part : c)
		tex.bytes &= part.mask == 255;
}

// the colors of a palette at a height of the texture; all draws of a job share them
mali200_device::tile_renderer::palette *mali200_device::tile_renderer::find_palette(texture &tex, float coordinate)
{
	if (tex.colors_job != m_number || f2u(tex.colors->coordinate) != f2u(coordinate))
	{
		tex.colors_job = m_number;
		if (m_palette_count == m_palettes.size())
			m_palettes.emplace_back(std::make_unique<palette>());
		tex.colors = m_palettes[m_palette_count++].get();
		tex.colors->ready = 0;
		tex.colors->coordinate = coordinate;
	}
	return tex.colors;
}

bool mali200_device::tile_renderer::prepare_level(texture &tex, u32 number)
{
	if (tex.levels[number])
		return true;
	pp_texture_state const &state = tex.state;
	u32 const width = std::max(1U, state.width >> number), height = std::max(1U, state.height >> number);
	if (width > 4096 || height > 4096 || (state.layout != 0 && state.layout != 3))
		return unknown("texture size or layout");
	// formats and ranges that the functional model knows
	switch (state.format)
	{
	case 0x09: case 0x0a: case 0x0b: case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16:
	case 0x17: case 0x20: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x2c: case 0x2f:
		break;
	default:
		return unknown("texture format");
	}
	if (state.range != 0 && state.range != 3)
		return unknown("texture range");

	auto level = std::make_unique<texture_level>();
	level->base = state.base[number];
	level->width = width;
	level->height = height;
	level->stride = state.explicit_stride ? state.stride : (state.compressed ? (width + 3) / 4 : width) * state.size;
	level->tiles = (width + 15) >> 4;
	u64 const row = std::max<u64>(level->stride, u64(state.compressed ? (width + 3) / 4 : width) * state.size);
	u64 const bytes = state.layout == 0 ? u64(level->stride) * (state.compressed ? (height + 3) / 4 : height) + row
			: u64(level->tiles) * ((height + 15) >> 4) * (state.compressed ? 16 : 256) * state.size;
	level->first_page = level->base >> 12;
	level->pages = std::vector<std::atomic<u8 const *> >(((level->base & 4095) + bytes + 4095) / 4096 + 1);
	tex.levels[number] = std::move(level);
	return true;
}


//-------------------------------------------------
//  fragment shaders
//-------------------------------------------------

float mali200_device::tile_renderer::evaluate(opcode code, float a, float b, float c, float scale)
{
	switch (code)
	{
	case opcode::MUL:      return a * b * scale;
	case opcode::NOT:      return !a;
	case opcode::AND:      return bool(a) && bool(b);
	case opcode::OR:       return bool(a) || bool(b);
	case opcode::XOR:      return bool(a) != bool(b);
	case opcode::NE:       return a != b;
	case opcode::GT:       return a > b;
	case opcode::GE:       return a >= b;
	case opcode::EQ:       return a == b;
	case opcode::MIN:      return std::min(a, b);
	case opcode::MAX:      return std::max(a, b);
	case opcode::MOV:      return a;
	case opcode::ADD:      return a + b;
	case opcode::FRACT:    return a - std::floor(a);
	case opcode::FLOOR:    return std::floor(a);
	case opcode::CEIL:     return std::ceil(a);
	case opcode::SELECT:   return c != 0 ? a : b;
	case opcode::DIV:      return a / b;
	case opcode::NEG:      return -a;
	case opcode::ABS:      return std::fabs(a);
	case opcode::CLAMP:    return mali_clamp(a);
	case opcode::POSITIVE: return std::max(0.0f, a);
	case opcode::TRUNC:    return std::trunc(a);
	case opcode::RCP:      return 1.0f / a;
	case opcode::SQRT:     return std::sqrt(a);
	case opcode::RSQRT:    return 1.0f / std::sqrt(a);
	case opcode::EXP2:     return std::exp2(a);
	case opcode::LOG2:     return std::log2(a);
	case opcode::SIN:      return std::sin(a * float(2 * std::numbers::pi));
	case opcode::COS:      return std::cos(a * float(2 * std::numbers::pi));
	default:               return 0;
	}
}

// Follows the instructions as pp_shader() does, with constants or the numbers of operations' results in the registers.
bool mali200_device::tile_renderer::translate_shader(draw_state &draw)
{
	u32 const *const state = draw.state;
	program &shader = draw.shader;
	shader.operations.clear();
	shader.discard = false;
	int values = 0;
	operand registers[16][4];
	std::unordered_map<u32, operand> temporary;

	auto const constant = [] (float value) { operand result; result.constant = value; return result; };
	auto const emit = [&shader, &values, &constant] (opcode code, operand a, operand b = operand(), operand c = operand(), float scale = 1)
	{
		if (a.value < 0 && b.value < 0 && c.value < 0)
			return constant(evaluate(code, a.constant, b.constant, c.constant, scale));
		operation op;
		op.code = code;
		op.source[0] = a;
		op.source[1] = b;
		op.source[2] = c;
		op.scale = scale;
		op.dest[0] = values++;
		shader.operations.push_back(op);
		operand result;
		result.value = op.dest[0];
		return result;
	};
	auto const input = [&shader, &values] (opcode code, u32 index)
	{
		for (operation const &op : shader.operations)
			if (op.code == code && op.index == index)
			{
				operand result;
				result.value = op.dest[0];
				return result;
			}
		operation op;
		op.code = code;
		op.index = index;
		op.dest[0] = values++;
		shader.operations.push_back(op);
		operand result;
		result.value = op.dest[0];
		return result;
	};
	auto const modifier = [&emit] (operand value, u32 bits)
	{
		if (bits & 1)
			value = emit(opcode::ABS, value);
		return (bits & 2) ? emit(opcode::NEG, value) : value;
	};
	auto const outmod = [&emit] (operand value, u32 bits)
	{
		return bits == 1 ? emit(opcode::CLAMP, value) : bits == 2 ? emit(opcode::POSITIVE, value) : bits == 3 ? emit(opcode::TRUNC, value) : value;
	};
	auto const alu = [&emit] (bool multiply, u32 op, operand a, operand b, operand &value)
	{
		static constexpr opcode MULTIPLY[] = { opcode::NOT, opcode::AND, opcode::OR, opcode::XOR, opcode::NE, opcode::GT, opcode::GE, opcode::EQ, opcode::MIN, opcode::MAX };
		static constexpr opcode ACCUMULATE[] = { opcode::NE, opcode::GT, opcode::GE, opcode::EQ, opcode::FLOOR, opcode::CEIL, opcode::MIN, opcode::MAX };
		if (op == 31)
			value = a;
		else if (multiply && op < 8)
			value = emit(opcode::MUL, a, b, operand(), std::ldexp(1.0f, (op & 4) ? int(op) - 8 : int(op)));
		else if (multiply && op < 18)
			value = emit(MULTIPLY[op - 8], a, b);
		else if (!multiply && op == 0)
			value = emit(opcode::ADD, a, b);
		else if (!multiply && op == 4)
			value = emit(opcode::FRACT, a);
		else if (!multiply && op >= 8 && op < 16)
			value = emit(ACCUMULATE[op - 8], a, b);
		else
			return false;
		return true;
	};

	u32 address = state[9] & ~31U;
	for (u32 instructions = 0; instructions < 512; ++instructions)
	{
		pp_instruction instruction;
		if (!pp_decode(address, instruction, [this] (u32 where, u32 &data) { return m_memory.read(where, data); }))
			return unknown("instruction");
		u32 const fields = instruction.fields;
		auto const f = [&instruction] (u32 field, u32 start, u32 size) -> u32
		{
			u64 value = instruction.field[field] >> start;
			if (start + size > 64)
				value |= u64(instruction.upper[field]) << (64 - start);
			return u32(value) & util::make_bitmask<u32>(size);
		};
		auto const scalar = [&registers] (u32 reg) { return registers[(reg >> 2) & 15][reg & 3]; };
		// an index may be taken from a register whose value is known
		bool known = true;
		auto const indexed = [&scalar, &known] (u32 reg) -> s64
		{
			operand const value = scalar(reg);
			known &= value.value < 0;
			return mali_to_integer(value.constant);
		};

		for (u32 slot = 0; slot < 2; ++slot)
			if (BIT(fields, 10 + slot))
				for (u32 c = 0; c < 4; ++c)
					registers[12 + slot][c] = constant(instruction.constant[slot][c]);

		operand coordinate[4];
		if (BIT(fields, 0))
		{
			u32 const source = f(0, 0, 4), dest = f(0, 24, 4), mask = f(0, 28, 4);
			if ((source & 12) == 0 || source == 8)
			{
				u32 const alignment = f(0, 5, 2), stride = alignment == 3 ? 4 : alignment + 1;
				s64 index = f(0, 18, 6);
				if (u32 const reg = (f(0, 10, 4) << 2) | f(0, 16, 2); reg != 63)
					index += indexed(reg);
				index *= stride;
				for (u32 c = 0; c < stride; ++c)
					if (index + c >= 0 && index + c < draw.components)
						coordinate[c] = input(opcode::VARYING, index + c);
			}
			else if ((source & 12) == 4 || source == 9 || source == 10)
			{
				u32 const reg = f(0, 10, 4), swizzle = f(0, 16, 8);
				for (u32 c = 0; c < 4; ++c)
					coordinate[c] = modifier(registers[reg][(swizzle >> (2 * c)) & 3], f(0, 15, 1) | (f(0, 14, 1) << 1));
				if (source == 10)
				{
					operand const x = emit(opcode::MUL, coordinate[0], coordinate[0]), y = emit(opcode::MUL, coordinate[1], coordinate[1]);
					operand const z = emit(opcode::MUL, coordinate[2], coordinate[2]);
					operand const length = emit(opcode::SQRT, emit(opcode::ADD, emit(opcode::ADD, x, y), z));
					for (u32 c = 0; c < 3; ++c)
						coordinate[c] = emit(opcode::DIV, coordinate[c], length);
				}
			}
			else if (source == 11)
			{
				for (u32 c = 0; c < 4; ++c)
					coordinate[c] = input(opcode::POSITION, c);
			}
			else if (source == 13)
				coordinate[0] = input(opcode::FRONT, 0);
			else
				return unknown("input of a fragment");
			if (source < 8 && (source & 3) >= 2)
			{
				operand const divisor = coordinate[source & 3];
				for (u32 c = 0; c < 4; ++c)
					coordinate[c] = emit(opcode::DIV, coordinate[c], divisor);
			}
			if (dest != 15)
				for (u32 c = 0; c < 4; ++c)
					if (BIT(mask, c))
						registers[dest][c] = coordinate[c];
		}
		if (BIT(fields, 1))
		{
			s64 sampler = f(1, 30, 12);
			if (f(1, 29, 1))
				sampler += indexed(f(1, 6, 6));
			if (sampler < 0 || sampler >= 16 || f(1, 24, 5))
				return unknown("sampler, or a cube texture");
			operand const lod = f(1, 18, 1) ? scalar(f(1, 0, 6)) : operand();
			operation op;
			op.code = opcode::TEXTURE;
			op.sampler = find_texture((state[12] & ~15U) + sampler * 4, lod.value >= 0 || lod.constant != 0);
			if (!op.sampler)
				return false;
			op.source[0] = coordinate[0];
			op.source[1] = coordinate[1];
			op.source[2] = lod;
			for (u32 c = 0; c < 4; ++c)
			{
				op.dest[c] = values++;
				registers[14][c].value = op.dest[c];
			}
			shader.operations.push_back(op);
		}
		if (BIT(fields, 2))
		{
			u32 const components = 1U << std::min(f(2, 10, 2), 2U);
			s64 index = s16(f(2, 25, 16));
			if (f(2, 24, 1))
				index += indexed(f(2, 18, 6));
			index *= components;
			for (u32 c = 0; c < components; ++c)
			{
				if (index < 0)
					return unknown("uniform index");
				if (f(2, 0, 2) == 3)
				{
					if (index + c >= 1024)
						return unknown("temporary index");
					auto const found = temporary.find(index + c);
					registers[15][c] = found != temporary.end() ? found->second : operand();
				}
				else
				{
					u32 base;
					u16 half;
					u32 const number = index + c;
					if (!m_memory.read((state[11] & ~15U) + (number / 128) * 4, base) || !m_memory.read((base & ~3U) + (number % 128) * 2, half))
						return unknown("fault in a uniform");
					registers[15][c] = constant(mali_half(half));
				}
			}
		}

		operand vector_product[4], scalar_product;
		for (u32 stage = 0; stage < 2; ++stage)
		{
			u32 const vec = 3 + stage * 2, scl = vec + 1;
			operand vector_value[4], scalar_value;
			if (BIT(fields, vec))
			{
				u32 const op = f(vec, 38, 5);
				bool const dot = stage && (op == 16 || op == 17);
				operand a[4], b[4];
				for (u32 c = 0; c < 4; ++c)
				{
					a[c] = (stage && f(vec, 43, 1)) ? vector_product[(f(vec, 4, 8) >> (2 * c)) & 3] : registers[f(vec, 0, 4)][(f(vec, 4, 8) >> (2 * c)) & 3];
					a[c] = modifier(a[c], f(vec, 12, 2));
					b[c] = modifier(registers[f(vec, 14, 4)][(f(vec, 18, 8) >> (2 * c)) & 3], f(vec, 26, 2));
				}
				operand sum;
				if (dot)
				{
					sum = emit(opcode::ADD, emit(opcode::ADD, a[0], a[1]), a[2]);
					if (op == 17)
						sum = emit(opcode::ADD, sum, a[3]);
				}
				for (u32 c = 0; c < 4; ++c)
				{
					if (dot)
						vector_value[c] = sum;
					else if (stage && op == 23)
						vector_value[c] = emit(opcode::SELECT, a[c], b[c], scalar_product);
					else if (!alu(!stage, op, a[c], b[c], vector_value[c]))
						return unknown("vector operation");
					vector_value[c] = outmod(vector_value[c], f(vec, 36, 2));
				}
			}
			if (BIT(fields, scl))
			{
				operand const a = modifier((stage && f(scl, 30, 1)) ? scalar_product : scalar(f(scl, 0, 6)), f(scl, 6, 2));
				operand const b = modifier(scalar(f(scl, 8, 6)), f(scl, 14, 2));
				u32 const op = f(scl, 25, 5);
				if (stage && op == 23)
					scalar_value = emit(opcode::SELECT, a, b, scalar_product);
				else if (!alu(!stage, op, a, b, scalar_value))
					return unknown("scalar operation");
				scalar_value = outmod(scalar_value, f(scl, 23, 2));
			}
			if (BIT(fields, vec))
				for (u32 c = 0; c < 4; ++c)
					if (BIT(f(vec, 32, 4), c))
						registers[f(vec, 28, 4)][c] = vector_value[c];
			if (BIT(fields, scl) && f(scl, 22, 1))
				registers[f(scl, 16, 6) / 4][f(scl, 16, 6) % 4] = scalar_value;
			if (!stage)
			{
				std::copy(std::begin(vector_value), std::end(vector_value), vector_product);
				scalar_product = scalar_value;
			}
		}
		if (BIT(fields, 7))
		{
			u32 const mode = f(7, 0, 2);
			operand const a = modifier(scalar(f(7, 16, 6)), f(7, 14, 2));
			if (mode == 3)
			{
				operand result[4];
				for (u32 c = 0; c < 4; ++c)
					result[c] = emit(opcode::MUL, a, registers[f(7, 10, 4)][(f(7, 2, 8) >> (c * 2)) & 3]);
				for (u32 c = 0; c < 4; ++c)
					if (BIT(f(7, 22, 4), c))
						registers[f(7, 26, 4)][c] = result[c];
			}
			else if (mode == 0 && f(7, 2, 4) < 8)
			{
				static constexpr opcode FUNCTIONS[] = { opcode::RCP, opcode::MOV, opcode::SQRT, opcode::RSQRT, opcode::EXP2, opcode::LOG2, opcode::SIN, opcode::COS };
				u32 const dest = f(7, 24, 6);
				registers[dest / 4][dest % 4] = outmod(emit(FUNCTIONS[f(7, 2, 4)], a), f(7, 22, 2));
			}
			else
				return unknown("combiner function");
		}
		if (BIT(fields, 8))
		{
			if (f(8, 2, 2) == 3)
			{
				u32 const dest = f(8, 6, 4);
				if (f(8, 0, 1))
				{
					for (u32 c = 0; c < 4; ++c)
						registers[dest][c] = input(opcode::TILE_COLOR, c);
				}
				else
					registers[dest][0] = input(opcode::DEPTH, 0);
			}
			else
			{
				u32 const components = 1U << std::min(2U, f(8, 10, 2)), reg = f(8, 4, 6);
				s64 index = s16(f(8, 25, 16));
				if (f(8, 24, 1))
					index += indexed(f(8, 18, 6));
				index *= components;
				if (index < 0 || index + components > 1024)
					return unknown("temporary index");
				for (u32 c = 0; c < components; ++c)
					temporary[index + c] = scalar((reg & ~(components - 1)) + c);
			}
		}
		if (!known)
			return unknown("index that depends on the fragment");
		u32 next_address = address + 4 * instruction.count;
		if (BIT(fields, 9))
		{
			if (f(9, 0, 32) == 0x007f0003)
			{
				shader.operations.clear();
				shader.discard = true;
				return true;
			}
			operand const a = scalar(f(9, 10, 6)), b = scalar(f(9, 4, 6));
			u32 const condition = f(9, 16, 3);
			if (condition != 7 && condition != 0 && (a.value >= 0 || b.value >= 0))
				return unknown("branch that depends on the fragment");
			if (condition == 7 || (BIT(condition, 0) && a.constant > b.constant) || (BIT(condition, 1) && a.constant == b.constant) || (BIT(condition, 2) && a.constant < b.constant))
				next_address = address + util::sext(f(9, 41, 27), 27) * 4;
		}
		if (BIT(instruction.control, 5))
		{
			u32 const color = (state[8] >> 16) & 15;
			for (u32 c = 0; c < 4; ++c)
				shader.color[c] = registers[color][c];
			shader.depth = scalar((state[3] >> 6) & 15);
			if (!BIT(state[3], 11))
				shader.depth = operand();
			bool fits = true;
			optimize(shader, values, fits);
			return fits;
		}
		address = next_address;
	}
	return unknown("length of a shader");
}

// Removes what nothing needs, and gives each value an array that is free by then. A texture that only holds positions in
// another one becomes one operation with it.
void mali200_device::tile_renderer::optimize(program &shader, int values, bool &fits)
{
	std::vector<u8> needed(values, 0);
	auto const need = [&needed] (operand const &value)
	{
		if (value.value >= 0)
			needed[value.value] = 1;
	};
	for (operand const &value : shader.color)
		need(value);
	need(shader.depth);
	std::vector<operation const *> origin(values, nullptr);
	for (operation const &op : shader.operations)
		for (int const dest : op.dest)
			if (dest >= 0)
				origin[dest] = &op;
	auto const nearest = [] (operation const &op)
	{
		return op.code == opcode::TEXTURE && op.sampler->plain && op.sampler->state.nearest_mag && op.source[2].value < 0 && op.source[2].constant == 0;
	};
	std::vector<operation> kept;
	for (auto op = shader.operations.rbegin(); op != shader.operations.rend(); ++op)
	{
		bool any = false;
		for (int &dest : op->dest)
		{
			if (dest >= 0 && !needed[dest])
				dest = -1;
			any |= dest >= 0;
		}
		if (any)
		{
			if (nearest(*op) && op->source[0].value >= 0 && op->source[1].value < 0)
			{
				operation const &numbers = *origin[op->source[0].value];
				if (nearest(numbers) && numbers.sampler->state.size == 1 && numbers.sampler->state.range != 3)
				{
					u32 c = 0;
					while (numbers.dest[c] != op->source[0].value)
						++c;
					if (numbers.sampler->components[c].mask == 255)
					{
						op->numbers = numbers.sampler;
						op->colors = find_palette(*op->sampler, op->source[1].constant);
						std::copy(std::begin(numbers.source), std::end(numbers.source), std::begin(op->source));
					}
				}
			}
			for (operand const &value : op->source)
				need(value);
			kept.push_back(*op);
		}
	}
	std::reverse(kept.begin(), kept.end());
	shader.operations = std::move(kept);

	shader.needs_w = shader.needs_depth = false;
	shader.varyings = 0;
	std::vector<int> last(values, -1);
	for (int i = 0; i < int(shader.operations.size()); ++i)
	{
		operation const &op = shader.operations[i];
		for (operand const &value : op.source)
			if (value.value >= 0)
				last[value.value] = i;
		if (op.code == opcode::VARYING)
			shader.varyings |= u64(1) << op.index;
		shader.needs_w |= op.code == opcode::VARYING || (op.code == opcode::POSITION && op.index == 3);
		shader.needs_depth |= op.code == opcode::DEPTH || (op.code == opcode::POSITION && op.index == 2);
	}
	int const end = int(shader.operations.size());
	for (operand const &value : shader.color)
		if (value.value >= 0)
			last[value.value] = end;
	if (shader.depth.value >= 0)
		last[shader.depth.value] = end;

	std::vector<int> where(values, -1), available;
	for (int i = LANES - 1; i >= 0; --i)
		available.push_back(i);
	for (int i = 0; i < end; ++i)
	{
		operation &op = shader.operations[i];
		int const old[3] = { op.source[0].value, op.source[1].value, op.source[2].value };
		for (operand &value : op.source)
			if (value.value >= 0)
				value.value = where[value.value];
		for (int &dest : op.dest)
		{
			if (dest < 0)
				continue;
			if (available.empty())
			{
				fits = false;
				return;
			}
			where[dest] = available.back();
			available.pop_back();
			dest = where[dest];
		}
		for (int s = 0; s < 3; ++s)
			if (old[s] >= 0 && last[old[s]] == i && (s < 1 || old[s] != old[0]) && (s < 2 || old[s] != old[1]))
				available.push_back(where[old[s]]);
	}
	for (operand &value : shader.color)
		if (value.value >= 0)
			value.value = where[value.value];
	if (shader.depth.value >= 0)
		shader.depth.value = where[shader.depth.value];
}


//-------------------------------------------------
//  running a shader
//-------------------------------------------------

void mali200_device::tile_renderer::execute(worker &w, program const &shader, int count)
{
	int const n = rounded(count);
	for (operation const &op : shader.operations)
	{
		float *__restrict const d = op.dest[0] >= 0 ? w.lanes[op.dest[0]] : nullptr;
		operand const &a = op.source[0], &b = op.source[1], &c = op.source[2];
		auto const unary = [&w, n, d, &a] (auto function)
		{
			float const *__restrict const x = w.lanes[a.value];
			for (int i = 0; i < n; ++i)
				d[i] = function(x[i]);
		};
		auto const binary = [&w, n, d, &a, &b] (auto function)
		{
			if (a.value >= 0 && b.value >= 0)
			{
				float const *const x = w.lanes[a.value], *const y = w.lanes[b.value];
				for (int i = 0; i < n; ++i)
					d[i] = function(x[i], y[i]);
			}
			else if (a.value >= 0)
			{
				float const *const x = w.lanes[a.value];
				float const y = b.constant;
				for (int i = 0; i < n; ++i)
					d[i] = function(x[i], y);
			}
			else
			{
				float const x = a.constant;
				float const *const y = w.lanes[b.value];
				for (int i = 0; i < n; ++i)
					d[i] = function(x, y[i]);
			}
		};
		switch (op.code)
		{
		case opcode::MUL:
			if (op.scale == 1)
				binary([] (float x, float y) { return x * y; });
			else
				binary([scale = op.scale] (float x, float y) { return x * y * scale; });
			break;
		case opcode::NOT: unary([] (float x) { return x == 0 ? 1.0f : 0.0f; }); break;
		case opcode::AND: binary([] (float x, float y) { return ((x != 0) & (y != 0)) ? 1.0f : 0.0f; }); break;
		case opcode::OR:  binary([] (float x, float y) { return ((x != 0) | (y != 0)) ? 1.0f : 0.0f; }); break;
		case opcode::XOR: binary([] (float x, float y) { return (x != 0) != (y != 0) ? 1.0f : 0.0f; }); break;
		case opcode::NE:  binary([] (float x, float y) { return x != y ? 1.0f : 0.0f; }); break;
		case opcode::GT:  binary([] (float x, float y) { return x > y ? 1.0f : 0.0f; }); break;
		case opcode::GE:  binary([] (float x, float y) { return x >= y ? 1.0f : 0.0f; }); break;
		case opcode::EQ:  binary([] (float x, float y) { return x == y ? 1.0f : 0.0f; }); break;
		case opcode::MIN: binary([] (float x, float y) { return y < x ? y : x; }); break;
		case opcode::MAX: binary([] (float x, float y) { return x < y ? y : x; }); break;
		case opcode::ADD: binary([] (float x, float y) { return x + y; }); break;
		case opcode::DIV: binary([] (float x, float y) { return x / y; }); break;
		case opcode::MOV: unary([] (float x) { return x; }); break;
		case opcode::NEG: unary([] (float x) { return -x; }); break;
		case opcode::ABS: unary([] (float x) { return std::fabs(x); }); break;
		case opcode::FRACT: unary([] (float x) { return x - std::floor(x); }); break;
		case opcode::FLOOR: unary([] (float x) { return std::floor(x); }); break;
		case opcode::CEIL:  unary([] (float x) { return std::ceil(x); }); break;
		case opcode::TRUNC: unary([] (float x) { return std::trunc(x); }); break;
		case opcode::CLAMP: unary([] (float x) { x = x > 0 ? x : 0.0f; return x < 1 ? x : 1.0f; }); break;
		case opcode::POSITIVE: unary([] (float x) { return 0.0f < x ? x : 0.0f; }); break;
		case opcode::RCP:   unary([] (float x) { return 1.0f / x; }); break;
		case opcode::SQRT:  unary([] (float x) { return std::sqrt(x); }); break;
		case opcode::RSQRT: unary([] (float x) { return 1.0f / std::sqrt(x); }); break;
		case opcode::EXP2:
		case opcode::LOG2:
		case opcode::SIN:
		case opcode::COS:
			for (int i = 0; i < count; ++i)
				d[i] = evaluate(op.code, w.lanes[a.value][i], 0, 0, 1);
			break;
		case opcode::SELECT:
			for (int i = 0; i < n; ++i)
			{
				float const x = a.value >= 0 ? w.lanes[a.value][i] : a.constant, y = b.value >= 0 ? w.lanes[b.value][i] : b.constant;
				float const z = c.value >= 0 ? w.lanes[c.value][i] : c.constant;
				d[i] = z != 0 ? x : y;
			}
			break;
		case opcode::VARYING:
		{
			float const v0 = w.varying[0][op.index], v1 = w.varying[1][op.index], v2 = w.varying[2][op.index];
			float const w0 = w.vertex[0][3], w1 = w.vertex[1][3], w2 = w.vertex[2][3];
			float const *__restrict const weight0 = w.weight[0], *__restrict const weight1 = w.weight[1], *__restrict const weight2 = w.weight[2];
			float const *__restrict const inverse_w = w.inverse_w;
			for (int i = 0; i < n; ++i)
			{
				float const value = (weight0[i] * v0 * w0 + weight1[i] * v1 * w1 + weight2[i] * v2 * w2) / inverse_w[i];
				d[i] = inverse_w[i] != 0 ? value : 0.0f;
			}
			break;
		}
		case opcode::POSITION:
			if (op.index == 0)
			{
				float const sample_x = s16(m_pp[0x40 / 4]) * 0.5f;
				for (int i = 0; i < n; ++i)
					d[i] = (w.x * 16 + (w.pixel[i] & 15)) + sample_x;
			}
			else if (op.index == 1)
			{
				float const top = s16(m_pp[17]) * 0.5f;
				bool const flip = BIT(m_pp[3], 5);
				for (int i = 0; i < n; ++i)
					d[i] = flip ? top - (w.y * 16 + (w.pixel[i] >> 4)) : (w.y * 16 + (w.pixel[i] >> 4)) + 0.5f;
			}
			else
				std::copy_n((op.index == 2) ? w.fragment_depth : w.inverse_w, n, d);
			break;
		case opcode::FRONT:
			std::fill_n(d, n, w.front ? 1.0f : -1.0f);
			break;
		case opcode::TILE_COLOR:
			for (int i = 0; i < count; ++i)
				d[i] = w.color[op.index][w.pixel[i]];
			break;
		case opcode::DEPTH:
			std::copy_n(w.fragment_depth, n, d);
			break;
		case opcode::TEXTURE:
			if (op.numbers)
				sample_palette(w, op, count);
			else if (!sample(w, op, count))
				m_failed.store(true, std::memory_order_relaxed);
			break;
		}
	}
}

namespace
{
// value / (2^n - 1) for whole values up to 2^n - 1. On ARM, a fused multiply-add gives the same result to the last bit
// (tried for all values of 1, 4, 5, 6 and 8 bits) in much less time.
struct mali_fraction
{
#if defined(__aarch64__)
	explicit mali_fraction(u32 mask) : scale(1.0f / float(mask + 1)), rest(1.0f / float(mask)) { }
	float operator()(u32 value) const { float const x = float(int(value)) * scale; return __builtin_fmaf(x, rest, x); }
	float const scale, rest;
#else
	explicit mali_fraction(u32 mask) : divisor(float(mask)) { }
	float operator()(u32 value) const { return float(int(value)) / divisor; }
	float const divisor;
#endif
};

struct mali_byte_table
{
	float value[256];
	mali_byte_table() { for (u32 i = 0; i < 256; ++i) value[i] = i / 255.0f; }
};
mali_byte_table const s_mali_bytes;

#if defined(__aarch64__)
// the colors of four fragments into an array for each component
inline void store_colors(float *const (&out)[4], int i, float32x4_t c0, float32x4_t c1, float32x4_t c2, float32x4_t c3)
{
	float64x2_t const even0 = vreinterpretq_f64_f32(vtrn1q_f32(c0, c1)), odd0 = vreinterpretq_f64_f32(vtrn2q_f32(c0, c1));
	float64x2_t const even1 = vreinterpretq_f64_f32(vtrn1q_f32(c2, c3)), odd1 = vreinterpretq_f64_f32(vtrn2q_f32(c2, c3));
	vst1q_f32(out[0] + i, vreinterpretq_f32_f64(vtrn1q_f64(even0, even1)));
	vst1q_f32(out[1] + i, vreinterpretq_f32_f64(vtrn1q_f64(odd0, odd1)));
	vst1q_f32(out[2] + i, vreinterpretq_f32_f64(vtrn2q_f64(even0, even1)));
	vst1q_f32(out[3] + i, vreinterpretq_f32_f64(vtrn2q_f64(odd0, odd1)));
}
#endif

inline u32 mali_wrap(int position, u32 size, u32 mode, bool &border)
{
	if (u32(position) < size)
		return u32(position);
	if (mode == 4)
	{
		int const period = int(size) * 2;
		int const wrapped = (position % period + period) % period;
		return wrapped < int(size) ? wrapped : period - 1 - wrapped;
	}
	if (mode >= 5)
	{
		position = position < 0 ? -position - 1 : position;
		mode -= 4;
	}
	if (mode == 0)
		return (position % int(size) + size) % size;
	if (mode >= 2 && (position < 0 || position >= int(size)))
		border = true;
	return std::clamp(position, 0, int(size) - 1);
}

// the order of the texels in a tile of 16x16
struct mali_order_table
{
	u8 value[16][16];
	mali_order_table() { for (u32 y = 0; y < 16; ++y) for (u32 x = 0; x < 16; ++x) value[y][x] = mali_uorder(x, y, 4); }
};
mali_order_table const s_mali_order;
}

inline bool mali200_device::tile_renderer::texel(worker &w, texture const &tex, texture_level &level, int sx, int sy, float *result)
{
	pp_texture_state const &state = tex.state;
	bool border = false;
	u32 const x = mali_wrap(sx, level.width, state.wrap_s, border), y = mali_wrap(sy, level.height, state.wrap_t, border);
	if (border)
	{
		std::copy_n(state.border, 4, result);
		return true;
	}
	u32 address;
	if (state.layout == 0)
		address = level.base + (state.compressed ? y >> 2 : y) * level.stride + (state.compressed ? x >> 2 : x) * state.size;
	else
	{
		u32 const index = state.compressed ? mali_uorder((x >> 2) & 3, (y >> 2) & 3, 2) : s_mali_order.value[y & 15][x & 15];
		address = level.base + (((y >> 4) * level.tiles + (x >> 4)) * (state.compressed ? 16 : 256) + index) * state.size;
	}

	u32 data = 0, upper = 0;
	u32 const page = (address >> 12) - level.first_page;
	u8 const *host = level.pages[page].load(std::memory_order_relaxed);
	if (!host)
	{
		host = w.mem.walk(address, false);
		if (!host)
			return false;
		level.pages[page].store(host, std::memory_order_relaxed);
	}
	if ((address & 4095) + state.size <= 4096)
	{
		host += address & 4095;
		switch (state.size)
		{
		case 1: data = *host; break;
		case 2: { u16 half; std::memcpy(&half, host, 2); data = half; break; }
		case 3: data = host[0] | (host[1] << 8) | (host[2] << 16); break;
		case 4: std::memcpy(&data, host, 4); break;
		case 6: { u16 half; std::memcpy(&data, host, 4); std::memcpy(&half, host + 4, 2); upper = half; break; }
		default: std::memcpy(&data, host, 4); std::memcpy(&upper, host + 4, 4); break;
		}
	}
	else
	{
		u64 value = 0;
		for (u32 i = 0; i < state.size; ++i)
		{
			u8 byte;
			if (!w.mem.read(address + i, byte))
				return false;
			value |= u64(byte) << (8 * i);
		}
		data = u32(value);
		upper = u32(value >> 32);
	}

	float const *const bytes = s_mali_bytes.value;
	float r = 0, g = 0, b = 0, a = 1;
	switch (state.format)
	{
	case 0x09: r = g = b = bytes[data]; break;
	case 0x0a: a = bytes[data]; break;
	case 0x0b: r = g = b = a = bytes[data]; break;
	case 0x0e: r = (data & 31) / 31.0f; g = ((data >> 5) & 63) / 63.0f; b = ((data >> 11) & 31) / 31.0f; break;
	case 0x0f: r = ((data >> 1) & 31) / 31.0f; g = ((data >> 6) & 31) / 31.0f; b = ((data >> 11) & 31) / 31.0f; a = data & 1; break;
	case 0x10: r = ((data >> 4) & 15) / 15.0f; g = ((data >> 8) & 15) / 15.0f; b = ((data >> 12) & 15) / 15.0f; a = (data & 15) / 15.0f; break;
	case 0x11: r = g = b = bytes[data & 255]; a = bytes[data >> 8]; break;
	case 0x12: r = g = b = data / 65535.0f; break;
	case 0x13: a = data / 65535.0f; break;
	case 0x14: r = g = b = a = data / 65535.0f; break;
	case 0x16: a = bytes[data >> 24]; [[fallthrough]];
	case 0x15:
	case 0x17: r = bytes[data & 255]; g = bytes[(data >> 8) & 255]; b = bytes[(data >> 16) & 255]; break;
	case 0x20:
	{
		float color[4];
		mali_etc1(data, upper, x & 3, y & 3, color);
		r = color[0]; g = color[1]; b = color[2]; a = color[3];
		break;
	}
	case 0x22: r = g = b = mali_half(data); break;
	case 0x23: a = mali_half(data); break;
	case 0x24: r = g = b = a = mali_half(data); break;
	case 0x25: r = g = b = mali_half(data); a = mali_half(data >> 16); break;
	case 0x26: a = mali_half(upper >> 16); [[fallthrough]];
	case 0x2f: r = mali_half(data); g = mali_half(data >> 16); b = mali_half(upper); break;
	case 0x2c: r = g = b = (data >> 8) / 16'777'215.0f; break;
	}
	if (state.reverse)
	{
		std::swap(r, a);
		std::swap(g, b);
	}
	if (state.swap_rb)
		std::swap(r, b);
	if (state.range == 3)
	{
		r = 1 - r;
		g = 1 - g;
		b = 1 - b;
		a = 1 - a;
	}
	result[0] = r;
	result[1] = g;
	result[2] = b;
	result[3] = a;
	return true;
}

template <typename T>
T const *mali200_device::tile_renderer::reader<T>::single(u32 x, u32 y)
{
	u32 const texel = m_tiled ? (((y >> 4) * m_tiles + (x >> 4)) * 256 + s_mali_order.value[y & 15][x & 15]) * u32(sizeof(T))
			: y * m_stride + x * u32(sizeof(T));
	return reinterpret_cast<T const *>(look_up(m_base + texel));
}

// Reads whole texels from in-range positions.
template <typename T>
bool mali200_device::tile_renderer::fetch(worker &w, texture const &tex, texture_level &level, int const *x, int const *y, u32 *texels, int count)
{
	reader<T> read(w, tex, level);
	for (int i = 0; i < count; ++i)
	{
		u32 const px = x[i], py = y[i];
		T const *host = read.tiled() ? read.block(px, py) : nullptr;
		if (EXPECTED(host))
			host += s_mali_order.value[py & 15][px & 15];
		else if (!(host = read.single(px, py)))
			return false;
		texels[i] = *host;
	}
	return true;
}

// The four texels around each position. Most of the time, they lie in the same block of a tiled texture.
template <typename T>
bool mali200_device::tile_renderer::fetch_four(worker &w, texture const &tex, texture_level &level, int const (&x)[2][PIXELS], int const (&y)[2][PIXELS], u32 (&texels)[4][PIXELS], int count)
{
	reader<T> read(w, tex, level);
	for (int i = 0; i < count; ++i)
	{
		u32 const x0 = x[0][i], x1 = x[1][i], y0 = y[0][i], y1 = y[1][i];
		if (read.tiled() && ((x0 ^ x1) | (y0 ^ y1)) < 16)
			if (T const *const block = read.block(x0, y0))
			{
				u8 const (&upper)[16] = s_mali_order.value[y0 & 15], (&lower)[16] = s_mali_order.value[y1 & 15];
				texels[0][i] = block[upper[x0 & 15]];
				texels[1][i] = block[upper[x1 & 15]];
				texels[2][i] = block[lower[x0 & 15]];
				texels[3][i] = block[lower[x1 & 15]];
				continue;
			}
		for (u32 k = 0; k < 4; ++k)
		{
			T const *const host = read.single(BIT(k, 0) ? x1 : x0, BIT(k, 1) ? y1 : y0);
			if (!host)
				return false;
			texels[k][i] = *host;
		}
	}
	return true;
}

// Positions in texels. False if one is not finite or very large, which needs more care.
bool mali200_device::tile_renderer::scale_position(worker &w, operand const (&source)[3], texture const &tex, texture_level const &level, lane &u, lane &v, int count)
{
	int const n = rounded(count);
	for (u32 axis = 0; axis < 2; ++axis)
	{
		operand const &value = source[axis];
		float *__restrict const to = axis ? v : u;
		float const scale = tex.state.unnormalized ? 1.0f : float(axis ? level.height : level.width);
		if (value.value >= 0)
		{
			float const *__restrict const from = w.lanes[value.value];
			for (int i = 0; i < n; ++i)
				to[i] = from[i] * scale;
		}
		else
			std::fill_n(to, n, value.constant * scale);
		u32 wild = 0;
		for (int i = 0; i < count; ++i)
			wild |= !(std::fabs(to[i]) < 1'073'741'824.0f);
		if (wild)
			return false;
	}
	return true;
}

inline void mali200_device::tile_renderer::wrap(int *__restrict position, u32 size, u32 mode, int count)
{
	if (mode == 1)
	{
		int const last = int(size) - 1, n = rounded(count);
		for (int i = 0; i < n; ++i)
		{
			int const p = position[i] < 0 ? 0 : position[i];
			position[i] = p > last ? last : p;
		}
	}
	else
	{
		bool border = false;
		for (int i = 0; i < count; ++i)
			position[i] = mali_wrap(position[i], size, mode, border);
	}
}

// one component of texels
inline void mali200_device::tile_renderer::convert(float *__restrict to, u32 const *__restrict texels, texture const &tex, component const &c, int n)
{
	if (c.mask)
	{
		u32 const shift = c.shift, mask = c.mask;
		mali_fraction const fraction(mask);
		for (int i = 0; i < n; ++i)
			to[i] = fraction((texels[i] >> shift) & mask);
	}
	else
		std::fill_n(to, n, c.constant);
	if (tex.state.range == 3)
		for (int i = 0; i < n; ++i)
			to[i] = 1 - to[i];
}

bool mali200_device::tile_renderer::fetch_nearest(worker &w, texture const &tex, texture_level &level, lane const &u, lane const &v, u32 *texels, int count)
{
	int const n = rounded(count);
	alignas(64) int x[PIXELS], y[PIXELS];
	for (int i = 0; i < n; ++i)
		x[i] = int(std::floor(u[i]));
	for (int i = 0; i < n; ++i)
		y[i] = int(std::floor(v[i]));
	wrap(x, level.width, tex.state.wrap_s, count);
	wrap(y, level.height, tex.state.wrap_t, count);
	return tex.state.size == 1 ? fetch<u8>(w, tex, level, x, y, texels, count)
			: tex.state.size == 2 ? fetch<u16>(w, tex, level, x, y, texels, count)
			: fetch<u32>(w, tex, level, x, y, texels, count);
}

// The common textures, one step after the other for all fragments: positions, texels, components.
bool mali200_device::tile_renderer::sample_plain(worker &w, operation const &op, texture_level &level, bool nearest, int count)
{
	texture const &tex = *op.sampler;
	pp_texture_state const &state = tex.state;
	int const n = rounded(count);
	alignas(64) lane u, v;
	if (!scale_position(w, op.source, tex, level, u, v, count))
		return false;

	if (nearest)
	{
		alignas(64) u32 texels[PIXELS];
		if (!fetch_nearest(w, tex, level, u, v, texels, count))
			m_failed.store(true, std::memory_order_relaxed);
		else
			for (u32 c = 0; c < 4; ++c)
				if (op.dest[c] >= 0)
					convert(w.lanes[op.dest[c]], texels, tex, tex.components[c], n);
		return true;
	}

	bool const single = level.width == 1 && level.height == 1;
	if (tex.bytes && !single && sample_bytes(w, op, level, u, v, count))
		return true;

	alignas(64) int x[2][PIXELS], y[2][PIXELS];
	alignas(64) u32 texels[4][PIXELS];
	alignas(64) lane fx, fy;
	for (u32 axis = 0; axis < 2; ++axis)
	{
		float const *__restrict const from = axis ? v : u;
		int *__restrict const low = axis ? y[0] : x[0], *__restrict const high = axis ? y[1] : x[1];
		float *__restrict const fraction = axis ? fy : fx;
		for (int i = 0; i < n; ++i)
		{
			float const position = from[i] - 0.5f;
			int const whole = int(std::floor(position));
			low[i] = whole;
			high[i] = whole + 1;
			fraction[i] = position - whole;
		}
	}

	if (single)
	{
		// the same texel four times
		static constexpr int ZERO[1] = { 0 };
		if (!(state.size == 1 ? fetch<u8>(w, tex, level, ZERO, ZERO, texels[0], 1)
				: state.size == 2 ? fetch<u16>(w, tex, level, ZERO, ZERO, texels[0], 1)
				: fetch<u32>(w, tex, level, ZERO, ZERO, texels[0], 1)))
		{
			m_failed.store(true, std::memory_order_relaxed);
			return true;
		}
		std::fill_n(&texels[0][1], 7, 0);
		for (u32 c = 0; c < 4; ++c)
		{
			if (op.dest[c] < 0)
				continue;
			float *__restrict const to = w.lanes[op.dest[c]];
			float value[8];
			convert(value, texels[0], tex, tex.components[c], 8);
			float const s = value[0];
			for (int i = 0; i < n; ++i)
			{
				float const row = s * (1 - fx[i]) + s * fx[i];
				to[i] = row * (1 - fy[i]) + row * fy[i];
			}
		}
		return true;
	}

	for (u32 i = 0; i < 2; ++i)
	{
		wrap(x[i], level.width, state.wrap_s, count);
		wrap(y[i], level.height, state.wrap_t, count);
	}
	if (!(state.size == 1 ? fetch_four<u8>(w, tex, level, x, y, texels, count)
			: state.size == 2 ? fetch_four<u16>(w, tex, level, x, y, texels, count)
			: fetch_four<u32>(w, tex, level, x, y, texels, count)))
	{
		m_failed.store(true, std::memory_order_relaxed);
		return true;
	}
	alignas(64) lane samples[4];
	for (u32 c = 0; c < 4; ++c)
	{
		if (op.dest[c] < 0)
			continue;
		for (u32 i = 0; i < 4; ++i)
			convert(samples[i], texels[i], tex, tex.components[c], n);
		float *__restrict const to = w.lanes[op.dest[c]];
		float const *__restrict const s0 = samples[0], *__restrict const s1 = samples[1], *__restrict const s2 = samples[2], *__restrict const s3 = samples[3];
		for (int i = 0; i < n; ++i)
			to[i] = (s0[i] * (1 - fx[i]) + s1[i] * fx[i]) * (1 - fy[i]) + (s2[i] * (1 - fx[i]) + s3[i] * fx[i]) * fy[i];
	}
	return true;
}

// Filtered textures with four bytes per texel: most of what 2D games draw. The part of the texture that the fragments
// need is read and converted once, and each fragment mixes four neighbours of it. False if that would be more work than
// the usual way.
bool mali200_device::tile_renderer::sample_bytes(worker &w, operation const &op, texture_level &level, lane const &u, lane const &v, int count)
{
#if defined(__aarch64__)
	static constexpr int REGION = 1024;
	texture const &tex = *op.sampler;
	int const n = rounded(count);
	alignas(64) lane fx, fy;
	alignas(64) int x[PIXELS], y[PIXELS];
	int low[2], high[2];
	for (u32 axis = 0; axis < 2; ++axis)
	{
		float const *__restrict const from = axis ? v : u;
		float *__restrict const fraction = axis ? fy : fx;
		int *__restrict const whole = axis ? y : x;
		for (int i = 0; i < n; ++i)
		{
			float const position = from[i] - 0.5f, floor = std::floor(position);
			whole[i] = int(floor);
			fraction[i] = position - floor;
		}
		std::fill(whole + count, whole + n, whole[count - 1]); // what is beyond the fragments could be anywhere
		int first = whole[0], last = whole[0];
		for (int i = 0; i < n; ++i)
		{
			first = std::min(first, whole[i]);
			last = std::max(last, whole[i]);
		}
		low[axis] = first;
		high[axis] = last;
	}
	s64 const size = (s64(high[0]) - low[0] + 2) * (s64(high[1]) - low[1] + 2);
	if (size > std::min(REGION, count * 2 + 64))
		return false;
	int const columns = high[0] - low[0] + 2, rows = high[1] - low[1] + 2;

	// the texels
	alignas(64) u32 texels[REGION + 4];
	alignas(64) int across[REGION / 2 + 8];
	for (int c = 0; c < columns; ++c)
		across[c] = low[0] + c;
	wrap(across, level.width, tex.state.wrap_s, columns);
	reader<u32> read(w, tex, level);
	u32 *to = texels;
	for (int r = 0; r < rows; ++r)
	{
		bool border = false;
		u32 const py = mali_wrap(low[1] + r, level.height, tex.state.wrap_t, border);
		u8 const (&order)[16] = s_mali_order.value[py & 15];
		for (int c = 0; c < columns; ++c)
		{
			u32 const px = across[c];
			u32 const *host = read.tiled() ? read.block(px, py) : nullptr;
			if (EXPECTED(host))
				host += order[px & 15];
			else if (!(host = read.single(px, py)))
			{
				m_failed.store(true, std::memory_order_relaxed);
				return true;
			}
			*to++ = *host;
		}
	}

	// their components, in the order red, green, blue, alpha; see mali_fraction
	alignas(64) float color[REGION + 4][4];
	uint8x16_t select[4];
	for (u32 k = 0; k < 4; ++k)
	{
		u32 bytes[4];
		for (u32 c = 0; c < 4; ++c)
			bytes[c] = 0xffffff00 | (k * 4 + (tex.components[c].shift >> 3));
		select[k] = vreinterpretq_u8_u32(vld1q_u32(bytes));
	}
	float32x4_t const rest = vdupq_n_f32(1.0f / 255), one = vdupq_n_f32(1);
	for (int i = 0; i < int(size); i += 4)
	{
		uint8x16_t const four = vreinterpretq_u8_u32(vld1q_u32(&texels[i]));
		for (u32 k = 0; k < 4; ++k)
		{
			float32x4_t const value = vcvtq_n_f32_u32(vreinterpretq_u32_u8(vqtbl1q_u8(four, select[k])), 8);
			vst1q_f32(color[i + k], vfmaq_f32(value, value, rest));
		}
	}

	// where the first of each fragment's four is
	alignas(64) u32 first[PIXELS];
	for (int i = 0; i < n; ++i)
		first[i] = u32(y[i] - low[1]) * columns + u32(x[i] - low[0]);

	float *out[4];
	for (u32 c = 0; c < 4; ++c)
		out[c] = w.lanes[op.dest[c] >= 0 ? op.dest[c] : LANES];
	for (int i = 0; i < n; i += 4)
	{
		float32x4_t const right = vld1q_f32(&fx[i]), lower = vld1q_f32(&fy[i]);
		float32x4_t const left = vsubq_f32(one, right), upper = vsubq_f32(one, lower);
		auto const filter = [&] <int K> (std::integral_constant<int, K>)
		{
			float const *const row0 = color[first[i + K]], *const row1 = row0 + columns * 4;
			float32x4_t const mix0 = vaddq_f32(vmulq_laneq_f32(vld1q_f32(row0), left, K), vmulq_laneq_f32(vld1q_f32(row0 + 4), right, K));
			float32x4_t const mix1 = vaddq_f32(vmulq_laneq_f32(vld1q_f32(row1), left, K), vmulq_laneq_f32(vld1q_f32(row1 + 4), right, K));
			return vaddq_f32(vmulq_laneq_f32(mix0, upper, K), vmulq_laneq_f32(mix1, lower, K));
		};
		store_colors(out, i, filter(std::integral_constant<int, 0>()), filter(std::integral_constant<int, 1>()),
				filter(std::integral_constant<int, 2>()), filter(std::integral_constant<int, 3>()));
	}
	return true;
#else
	return false;
#endif
}

// A texture of numbers and one of colors, both unfiltered: looks up the colors of all 256 numbers once for the job.
void mali200_device::tile_renderer::sample_palette(worker &w, operation const &op, int count)
{
	palette &colors = *op.colors;
	// the second step alone, with the numbers as values from 0 to 1 in a spare array
	operation color = op;
	color.numbers = nullptr;
	color.source[0] = color.source[1] = color.source[2] = operand();
	color.source[0].value = LANES;
	color.source[1].constant = colors.coordinate;
	u32 ready = colors.ready.load(std::memory_order_acquire);
	if (!ready && colors.ready.compare_exchange_strong(ready, 1))
	{
		operation all = color;
		for (u32 c = 0; c < 4; ++c)
			all.dest[c] = LANES + 1 + c;
		std::copy_n(s_mali_bytes.value, 256, w.lanes[LANES]);
		if (!sample(w, all, 256))
			m_failed.store(true, std::memory_order_relaxed);
		for (u32 i = 0; i < 256; ++i)
			for (u32 c = 0; c < 4; ++c)
				colors.color[i][c] = w.lanes[LANES + 1 + c][i];
#if MALI_COMPARE
		std::this_thread::sleep_for(std::chrono::microseconds(20)); // others get to do it in two steps
#endif
		colors.ready.store(2, std::memory_order_release);
		ready = 2;
	}

	alignas(64) lane u, v;
	texture_level &level = *op.numbers->levels[0];
	if (ready == 2 && scale_position(w, op.source, *op.numbers, level, u, v, count))
	{
		int const n = rounded(count);
		alignas(64) u32 numbers[PIXELS];
		if (!fetch_nearest(w, *op.numbers, level, u, v, numbers, count))
		{
			m_failed.store(true, std::memory_order_relaxed);
			return;
		}
		std::fill(numbers + count, numbers + n, 0);
#if defined(__aarch64__)
		float *out[4];
		for (u32 c = 0; c < 4; ++c)
			out[c] = w.lanes[op.dest[c] >= 0 ? op.dest[c] : LANES];
		for (int i = 0; i < n; i += 4)
			store_colors(out, i, vld1q_f32(colors.color[numbers[i]]), vld1q_f32(colors.color[numbers[i + 1]]),
					vld1q_f32(colors.color[numbers[i + 2]]), vld1q_f32(colors.color[numbers[i + 3]]));
#else
		for (u32 c = 0; c < 4; ++c)
			if (op.dest[c] >= 0)
				for (int i = 0; i < n; ++i)
					w.lanes[op.dest[c]][i] = colors.color[numbers[i]][c];
#endif
		return;
	}

	// another thread is looking them up, or the positions need more care: two steps
	operation number = op;
	number.numbers = nullptr;
	number.sampler = op.numbers;
	u32 channel = 0;
	while (op.numbers->components[channel].mask != 255)
		++channel;
	for (u32 c = 0; c < 4; ++c)
		number.dest[c] = c == channel ? LANES : -1;
	if (!sample(w, number, count) || !sample(w, color, count))
		m_failed.store(true, std::memory_order_relaxed);
}

bool mali200_device::tile_renderer::sample(worker &w, operation const &op, int count)
{
	texture const &tex = *op.sampler;
	pp_texture_state const &state = tex.state;
	if (tex.plain && op.source[2].value < 0)
	{
		float const lod = op.source[2].constant;
		texture_level &level = *tex.levels[lod == 0 ? 0 : mali_to_integer(std::floor(lod + 0.5f), 0, state.max_level)];
		if (sample_plain(w, op, level, lod > 0 ? state.nearest_min : state.nearest_mag, count))
			return true;
	}
	float *out[4];
	for (u32 c = 0; c < 4; ++c)
		out[c] = op.dest[c] >= 0 ? w.lanes[op.dest[c]] : nullptr;
	auto const source = [&w, &op] (u32 number, int i)
	{
		operand const &value = op.source[number];
		return value.value >= 0 ? w.lanes[value.value][i] : value.constant;
	};
	auto const store = [&out] (int i, float const *color)
	{
		for (u32 c = 0; c < 4; ++c)
			if (out[c])
				out[c][i] = color[c];
	};
	for (int i = 0; i < count; ++i)
	{
		float u = source(0, i), v = source(1, i);
		float color[4] = { 0, 0, 0, 0 };
		if (!std::isfinite(u) || !std::isfinite(v))
		{
			store(i, color);
			continue;
		}
		float const lod = source(2, i);
		texture_level &level = *tex.levels[lod == 0 ? 0 : mali_to_integer(std::floor(lod + 0.5f), 0, state.max_level)];
		if (!state.unnormalized)
		{
			u *= level.width;
			v *= level.height;
		}
		u = std::clamp(u, -1'073'741'824.0f, 1'073'741'824.0f);
		v = std::clamp(v, -1'073'741'824.0f, 1'073'741'824.0f);
		if (lod > 0 ? state.nearest_min : state.nearest_mag)
		{
			if (!texel(w, tex, level, int(std::floor(u)), int(std::floor(v)), color))
				return false;
		}
		else
		{
			float const x = u - 0.5f, y = v - 0.5f;
			int const ix = int(std::floor(x)), iy = int(std::floor(y));
			float const fx = x - ix, fy = y - iy;
			float samples[4][4];
			if (!texel(w, tex, level, ix, iy, samples[0]) || !texel(w, tex, level, ix + 1, iy, samples[1]) ||
					!texel(w, tex, level, ix, iy + 1, samples[2]) || !texel(w, tex, level, ix + 1, iy + 1, samples[3]))
				return false;
			for (u32 c = 0; c < 4; ++c)
				color[c] = (samples[0][c] * (1 - fx) + samples[1][c] * fx) * (1 - fy) + (samples[2][c] * (1 - fx) + samples[3][c] * fx) * fy;
		}
		store(i, color);
	}
	return true;
}


//-------------------------------------------------
//  drawing
//-------------------------------------------------

bool mali200_device::tile_renderer::draw(worker &w, primitive const &prim)
{
	draw_state const &draw = *m_states[prim.state];
	program const &shader = draw.shader;
	u32 const *const state = draw.state;
	for (u32 v = 0; v < 3; ++v)
		if (!w.mem.read(prim.vertices + prim.index[v] * 16, w.vertex[v]))
			return false;
	float const (&vertex)[3][4] = w.vertex;
	for (auto const &v : vertex)
		for (float const component : v)
			if (!std::isfinite(component))
				return true;
	auto const edge = [] (float const *a, float const *b, float x, float y)
	{
		double const dx = double(b[0]) - a[0], dy = double(b[1]) - a[1];
		return float(dx * (double(y) - a[1]) - dy * (double(x) - a[0]));
	};
	float const area = edge(vertex[0], vertex[1], vertex[2][0], vertex[2][1]);
	if (!std::isfinite(area) || area == 0)
		return true;
	float const xmin = std::min({ vertex[0][0], vertex[1][0], vertex[2][0] });
	float const xmax = std::max({ vertex[0][0], vertex[1][0], vertex[2][0] });
	float const ymin = std::min({ vertex[0][1], vertex[1][1], vertex[2][1] });
	float const ymax = std::max({ vertex[0][1], vertex[1][1], vertex[2][1] });

	// the samples of the tile within the bounds and the scissor
	u32 x_first = 16, x_last = 0, y_first = 16, y_last = 0;
	float const sample_x = s16(m_pp[0x40 / 4]) * 0.5f;
	std::array<u32, 4> const &scissor = m_scissors[prim.scissor];
	float column[16];
	for (u32 i = 0; i < 16; ++i)
	{
		u32 const px = w.x * 16 + i, py = w.y * 16 + i;
		float const sx = px + sample_x, sy = py + 0.5f;
		column[i] = sx;
		if (px >= scissor[0] && px <= scissor[1] && sx >= xmin && sx < xmax)
		{
			x_first = std::min(x_first, i);
			x_last = i + 1;
		}
		if (py >= scissor[2] && py <= scissor[3] && sy >= ymin && sy < ymax)
		{
			y_first = std::min(y_first, i);
			y_last = i + 1;
		}
	}
	if (x_first == 16 || y_first == 16)
		return true;

	// the pixels covered, and their weights
	bool top_left[3];
	for (u32 i = 0; i < 3; ++i)
	{
		float const *const a = vertex[(i + 1) % 3], *const b = vertex[(i + 2) % 3];
		float const dx = b[0] - a[0], dy = b[1] - a[1];
		top_left[i] = area > 0 ? (dy < 0 || (dy == 0 && dx > 0)) : (dy > 0 || (dy == 0 && dx < 0));
	}
	struct
	{
		double y, dx, across[32]; // 16 more, as the rows below start at the first column
	} edges[3];
	for (u32 i = 0; i < 3; ++i)
	{
		float const *const a = vertex[(i + 1) % 3], *const b = vertex[(i + 2) % 3];
		double const ax = a[0], dy = double(b[1]) - a[1];
		edges[i].y = a[1];
		edges[i].dx = double(b[0]) - a[0];
		for (u32 x = 0; x < 16; ++x)
			edges[i].across[x] = dy * (double(column[x]) - ax);
		std::fill_n(&edges[i].across[16], 16, 0);
	}
	u32 const width = x_last - x_first;
	bool every = prim.rectangle;
	if (!every)
	{
		// Each weight only grows or only shrinks from one sample to the next, in both directions: the corners tell if
		// a side of the triangle has all of the samples on one side.
		u32 inside = 0;
		for (u32 i = 0; i < 3; ++i)
		{
			u32 positive = 0, negative = 0;
			for (u32 const y : { y_first, y_last - 1 })
				for (u32 const x : { x_first, x_last - 1 })
				{
					float const weight = float(edges[i].dx * (double(float(w.y * 16 + y + 0.5f)) - edges[i].y) - edges[i].across[x]) / area;
					positive += weight > 0;
					negative += weight < 0;
				}
			if (negative == 4)
				return true;
			inside += positive == 4;
		}
		every = inside == 3;
	}
	bool const weights = !every || shader.varyings || shader.needs_w || shader.needs_depth || ((state[3] >> 1) & 7) != 7 || BIT(state[3], 0);
	int count = 0;
	for (u32 y = y_first; y < y_last; ++y)
	{
		// whole rows of 16, of which the next row overwrites what isn't needed
		float const sy = w.y * 16 + y + 0.5f;
		alignas(64) float e[3][16];
		if (weights)
			for (u32 i = 0; i < 3; ++i)
			{
				double const along = edges[i].dx * (double(sy) - edges[i].y);
				double const *__restrict const across = &edges[i].across[x_first];
				float *__restrict const weight = &w.weight[i][count];
				for (u32 x = 0; x < 16; ++x)
					e[i][x] = float(along - across[x]);
				for (u32 x = 0; x < 16; ++x)
					weight[x] = e[i][x] / area;
			}
		u8 *__restrict const pixel = &w.pixel[count];
		u32 all = 1;
		alignas(64) u32 inside[16];
		if (!every)
		{
			float const *__restrict const weight0 = &w.weight[0][count], *__restrict const weight1 = &w.weight[1][count], *__restrict const weight2 = &w.weight[2][count];
			u32 const side0 = !top_left[0], side1 = !top_left[1], side2 = !top_left[2];
			for (u32 x = 0; x < 16; ++x)
				inside[x] = !(u32(weight0[x] < 0) | (u32(e[0][x] == 0) & side0) | u32(weight1[x] < 0) | (u32(e[1][x] == 0) & side1) |
						u32(weight2[x] < 0) | (u32(e[2][x] == 0) & side2));
			for (u32 x = 0; x < 16; ++x)
				all &= inside[x] | u32(x >= width);
		}
		if (all)
		{
			u8 const start = y * 16 + x_first;
			for (u32 x = 0; x < 16; ++x)
				pixel[x] = start + x;
			count += width;
			continue;
		}
		for (u32 x = 0, from = count; x < width; ++x, ++from)
		{
			if (!inside[x])
				continue;
			w.pixel[count] = y * 16 + x_first + x;
			w.weight[0][count] = w.weight[0][from];
			w.weight[1][count] = w.weight[1][from];
			w.weight[2][count] = w.weight[2][from];
			++count;
		}
	}
	if (!count)
		return true;
	w.fragments += count;
	if (shader.discard)
		return true;
	int const n = rounded(count);
#if MALI_COMPARE
	// arrays and elements that nothing has set must not matter
	static constexpr float GARBAGE[] = { NAN, INFINITY, -1e30f, 3e9f, -0.0f };
	for (u32 i = 0; i < std::size(w.lanes); ++i)
		std::fill_n(w.lanes[i], PIXELS, GARBAGE[(i + w.fragments) % std::size(GARBAGE)]);
	for (lane *const array : { &w.weight[0], &w.weight[1], &w.weight[2] })
		std::fill(&(*array)[0] + count, &(*array)[0] + PIXELS, GARBAGE[w.fragments % std::size(GARBAGE)]);
	for (lane *const array : { &w.inverse_w, &w.fragment_depth, &w.result, &w.source[0], &w.source[1], &w.source[2], &w.source[3] })
		std::fill_n(&(*array)[0], PIXELS, GARBAGE[w.fragments % std::size(GARBAGE)]);
#endif

	// what the shader and the tests need to know about the fragments
	u32 const depth_function = (state[3] >> 1) & 7;
	bool const shader_depth = BIT(state[3], 11), write_depth = BIT(state[3], 0);
	if (shader.varyings)
	{
		u32 const stride = (state[13] & 31) * 8;
		for (u32 v = 0; v < 3; ++v)
		{
			u32 const base = (state[15] & ~15U) + prim.index[v] * stride;
			for (u64 left = shader.varyings; left; left &= left - 1)
			{
				u32 const c = std::countr_zero(left), type = draw.type[c];
				u32 value = 0;
				if (type < 2)
				{
					if (!w.mem.read(base + draw.offset[c], value))
						return false;
				}
				else if (type < 6)
				{
					u16 half;
					if (!w.mem.read(base + draw.offset[c], half))
						return false;
					value = half;
				}
				else
				{
					u8 byte;
					if (!w.mem.read(base + draw.offset[c], byte))
						return false;
					value = byte;
				}
				w.varying[v][c] = type < 2 ? u2f(value)
						: type < 4 ? mali_half(value)
						: type == 4 ? std::max(-1.0f, s16(value) / 32767.0f)
						: type == 5 ? value / 65535.0f
						: value / 255.0f;
			}
		}
	}
	auto const interpolate = [&w, n, &vertex] (lane &result, u32 component)
	{
		float const a = vertex[0][component], b = vertex[1][component], c = vertex[2][component];
		float const *__restrict const weight0 = w.weight[0], *__restrict const weight1 = w.weight[1], *__restrict const weight2 = w.weight[2];
		float *__restrict const d = result;
		for (int i = 0; i < n; ++i)
			d[i] = weight0[i] * a + weight1[i] * b + weight2[i] * c;
	};
	if (shader.needs_w)
		interpolate(w.inverse_w, 3);
	if (shader.needs_depth || ((write_depth || depth_function != 7) && !shader_depth))
		interpolate(w.fragment_depth, 2);
	bool const front = w.front = (area > 0) == BIT(state[14], 12);

	execute(w, shader, count);
	if (shader_depth)
	{
		if (shader.depth.value >= 0)
			std::copy_n(w.lanes[shader.depth.value], n, w.fragment_depth);
		else
			std::fill_n(w.fragment_depth, n, shader.depth.constant);
	}

	// the color, clamped as the normalized tile buffer does
	bool const normalized = !BIT(m_pp[3], 0);
	float const *color[4];
	float color_constant[4];
	for (u32 c = 0; c < 4; ++c)
	{
		operand const &value = shader.color[c];
		color[c] = nullptr;
		color_constant[c] = normalized ? mali_clamp(value.constant) : value.constant;
		if (value.value >= 0)
		{
			color[c] = w.lanes[value.value];
			if (normalized)
			{
				float const *__restrict const from = w.lanes[value.value];
				float *__restrict const to = w.source[c];
				for (int i = 0; i < n; ++i)
				{
					float const x = from[i] > 0 ? from[i] : 0.0f;
					to[i] = x < 1 ? x : 1.0f;
				}
				color[c] = w.source[c];
			}
		}
	}

	// tests
	bool all = true;
	u32 const alpha_function = state[8] & 7;
	u32 const stencil = state[front ? 5 : 6];
	u8 const stencil_write_mask = state[7] >> (front ? 0 : 8);
	bool const stencil_idle = (stencil & 7) == 7 && (!stencil_write_mask || (!((stencil >> 9) & 7) && (depth_function == 7 || !((stencil >> 6) & 7))));
	if (alpha_function != 7 || depth_function != 7 || !stencil_idle)
	{
		float const alpha_reference = ((state[7] >> 16) & 255) / 255.0f;
		u8 const stencil_reference = stencil >> 16, stencil_mask = stencil >> 24;
		all = true;
		for (int i = 0; i < count; ++i)
		{
			u32 const pixel = w.pixel[i];
			w.pass[i] = 0;
			if (alpha_function != 7 && !mali_compare(alpha_function, color[3] ? color[3][i] : color_constant[3], alpha_reference))
			{
				all = false;
				continue;
			}
			bool const stencil_pass = mali_compare(stencil & 7, stencil_reference & stencil_mask, w.stencil[pixel] & stencil_mask);
			bool const depth_pass = depth_function == 7 || mali_compare(depth_function, w.fragment_depth[i], w.depth[pixel]);
			u32 const operation = (stencil >> (!stencil_pass ? 3 : !depth_pass ? 6 : 9)) & 7;
			u8 const old = w.stencil[pixel];
			w.stencil[pixel] = (old & ~stencil_write_mask) | (mali_stencil(operation, old, stencil_reference) & stencil_write_mask);
			if (w.stencil[pixel] != old)
				w.dirty[pixel] = 1;
			w.pass[i] = stencil_pass && depth_pass;
			all &= bool(w.pass[i]);
		}
	}
	else
		std::fill_n(w.pass, n, 1);
	if (write_depth)
		for (int i = 0; i < count; ++i)
			if (w.pass[i])
				w.depth[w.pixel[i]] = w.fragment_depth[i];

	// blending
	u32 const color_mask = state[2] >> 28;
	u32 const factors[2][2] = { { (state[2] >> 6) & 31, (state[2] >> 11) & 31 }, { (state[2] >> 16) & 15, (state[2] >> 20) & 15 } };
	u32 const operations[2] = { state[2] & 7, (state[2] >> 3) & 7 };
	float const blend_constant[4] = { float(state[1] & 255) / 255, float((state[0] >> 16) & 255) / 255, float(state[0] & 255) / 255,
		float((state[1] >> 16) & 255) / 255 };
	bool const contiguous = w.pixel[count - 1] - w.pixel[0] == count - 1;
	if (contiguous && all && normalized && color_mask == 15 && operations[0] == 2 && operations[1] == 2)
	{
		// by the alpha of the source, or a copy; the other factors are below
		bool const by_alpha = factors[0][0] == 0x10 && factors[0][1] == 0x18 && factors[1][0] == 0 && factors[1][1] == 8;
		bool const copy = factors[0][0] == 0x0b && factors[0][1] == 3 && factors[1][0] == 0xb && factors[1][1] == 3;
		if (by_alpha || copy)
		{
			float const *__restrict source_color[4];
			for (u32 c = 0; c < 4; ++c)
			{
				if (!color[c])
					std::fill_n(w.source[c], n, color_constant[c]);
				source_color[c] = color[c] ? color[c] : w.source[c];
			}
			float const *__restrict const alpha = source_color[3];
			for (u32 c = 0; c < 4; ++c)
			{
				float const *__restrict const from = source_color[c];
				float *__restrict const to = &w.color[c][w.pixel[0]];
				if (copy)
				{
					std::copy_n(from, count, to);
					continue;
				}
				for (int i = 0; i < count; ++i)
				{
					float const first = from[i] * alpha[i];
					float const second = to[i] * (1 - alpha[i]);
					float x = first + second;
					x = x > 0 ? x : 0.0f;
					to[i] = x < 1 ? x : 1.0f;
				}
			}
			std::fill_n(&w.dirty[w.pixel[0]], count, 1);
			return true;
		}
	}
	u32 loaded = 0;
	auto const target = [&w, &loaded, contiguous, count] (u32 c) -> float const *
	{
		if (contiguous)
			return &w.color[c][w.pixel[0]];
		if (!BIT(loaded, c))
		{
			float *__restrict const to = w.target[c];
			float const *__restrict const from = w.color[c];
			for (int i = 0; i < count; ++i)
				to[i] = from[w.pixel[i]];
			loaded |= 1U << c;
		}
		return w.target[c];
	};
	// a contiguous run may end at the last pixel: no element beyond the count there
	int const m = contiguous ? count : n;
	lane results[4];
	for (u32 c = 0; c < 4; ++c)
	{
		if (!BIT(color_mask, c))
			continue;
		u32 const blend = operations[c == 3];
		float const *const src = color[c];
		float const src_constant = color_constant[c];
		float *__restrict const out = results[c];
		if (blend == 3)
		{
			float const *const dst = target(c);
			for (int i = 0; i < count; ++i)
			{
				u8 const s = mali_to_integer((src ? src[i] : src_constant) * 255 + 0.5f, 0, 255), d = mali_to_integer(dst[i] * 255 + 0.5f, 0, 255);
				out[i] = mali_logic(factors[c == 3][0] & 15, s, d) / 255.0f;
			}
		}
		else
		{
			// the two factors, constant or one for each fragment
			float const *factor[2] = { nullptr, nullptr };
			float factor_constant[2] = { 0, 0 };
			for (u32 side = 0; side < 2; ++side)
			{
				u32 const function = factors[c == 3][side], k = BIT(function, 4) ? 3 : c;
				bool const inverse = BIT(function, 3);
				float const *from = nullptr;
				float value = 0;
				switch (function & 7)
				{
				case 0:
					from = color[k];
					value = color_constant[k];
					break;
				case 1:
					from = target(k);
					break;
				case 2:
					value = blend_constant[k];
					break;
				case 4:
					if (c == 3)
						value = 1;
					else
					{
						float const *const dst = target(3);
						for (int i = 0; i < m; ++i)
							w.source_factor[side][i] = std::min(color[3] ? color[3][i] : color_constant[3], 1 - dst[i]);
						from = w.source_factor[side];
					}
					break;
				}
				factor_constant[side] = inverse ? 1 - value : value;
				if (from && inverse)
				{
					float *__restrict const to = w.target_factor[side];
					for (int i = 0; i < m; ++i)
						to[i] = 1 - from[i];
					from = to;
				}
				factor[side] = from;
			}
			if (blend == 2)
			{
				// a constant in place of an array that isn't there
				alignas(64) static constexpr lane ZERO{};
				float const *const dst = (factor[1] || factor_constant[1] != 0) ? target(c) : ZERO;
				auto const sum = [m, out, normalized] (auto source, auto by, float const *__restrict destination, auto other)
				{
					for (int i = 0; i < m; ++i)
					{
						float const first = source(i) * by(i);
						float const second = destination[i] * other(i);
						out[i] = first + second;
					}
					if (normalized)
						for (int i = 0; i < m; ++i)
						{
							float const x = out[i] > 0 ? out[i] : 0.0f;
							out[i] = x < 1 ? x : 1.0f;
						}
				};
				auto const array = [] (float const *values) { return [values] (int i) { return values[i]; }; };
				auto const same = [] (float value) { return [value] (int) { return value; }; };
				auto const with_source = [&] (auto source)
				{
					if (factor[0] && factor[1])
						sum(source, array(factor[0]), dst, array(factor[1]));
					else if (factor[0])
						sum(source, array(factor[0]), dst, same(factor_constant[1]));
					else if (factor[1])
						sum(source, same(factor_constant[0]), dst, array(factor[1]));
					else
						sum(source, same(factor_constant[0]), dst, same(factor_constant[1]));
				};
				if (src)
					with_source(array(src));
				else
					with_source(same(src_constant));
				continue;
			}
			auto const weighted = [m] (float *__restrict to, float const *value, float constant, float const *by, float by_constant)
			{
				if (value && by)
					for (int i = 0; i < m; ++i)
						to[i] = value[i] * by[i];
				else if (value)
					for (int i = 0; i < m; ++i)
						to[i] = value[i] * by_constant;
				else if (by)
					for (int i = 0; i < m; ++i)
						to[i] = constant * by[i];
				else
					std::fill_n(to, m, constant * by_constant);
			};
			weighted(out, src, src_constant, factor[0], factor_constant[0]);
			{
				float const *const dst = target(c);
				float *__restrict const other = w.result;
				weighted(other, dst, 0, factor[1], factor_constant[1]);
				switch (blend)
				{
				case 0:
					for (int i = 0; i < m; ++i)
						out[i] = out[i] - other[i];
					break;
				case 1:
					for (int i = 0; i < m; ++i)
						out[i] = other[i] - out[i];
					break;
				case 4:
					for (int i = 0; i < m; ++i)
						out[i] = std::min(out[i] + other[i], dst[i]);
					break;
				case 5:
					for (int i = 0; i < m; ++i)
						out[i] = std::max(out[i] + other[i], dst[i]);
					break;
				}
			}
			if (normalized)
				for (int i = 0; i < m; ++i)
				{
					float const x = out[i] > 0 ? out[i] : 0.0f;
					out[i] = x < 1 ? x : 1.0f;
				}
		}
	}
	for (u32 c = 0; c < 4; ++c)
	{
		if (!BIT(color_mask, c))
			continue;
		float const *__restrict const from = results[c];
		float *__restrict const to = w.color[c];
		if (all && contiguous)
			std::copy_n(from, count, to + w.pixel[0]);
		else if (all)
			for (int i = 0; i < count; ++i)
				to[w.pixel[i]] = from[i];
		else
			for (int i = 0; i < count; ++i)
				if (w.pass[i])
					to[w.pixel[i]] = from[i];
	}
	if (all && contiguous)
		std::fill_n(&w.dirty[w.pixel[0]], count, 1);
	else
		for (int i = 0; i < count; ++i)
			w.dirty[w.pixel[i]] |= w.pass[i];
	return true;
}

bool mali200_device::tile_renderer::write_back(worker &w)
{
	for (u32 unit = 0; unit < 3; ++unit)
	{
		u32 const *const wb = &m_pp[(0x100 + unit * 0x100) / 4];
		if (!(wb[0] & 3))
			continue;
		u32 const format = wb[2] & 15, flags = wb[6] & 63;
		if (wb[3] || wb[7])
			return false;
		u32 const size = format == 4 || format == 13 ? 1 : format == 3 || format == 8 || format == 15 ? 4 : format == 6 ? 8 : 2;
		bool const normalized = !BIT(m_pp[3], 0);

		// the usual surfaces: 32 or 16 bits per pixel, in rows or in blocks like those of textures
		u32 const layout = wb[4] & 3;
		if ((format == 3 || format == 0) && (layout == 0 || layout == 2) && !(wb[9] & 1) && !(flags & 0x28) && normalized)
		{
			// the pixels to write
			alignas(64) u8 mask[PIXELS];
			if (BIT(flags, 0))
				std::copy_n(w.dirty, PIXELS, mask);
			else
				std::fill_n(mask, PIXELS, 1);
			if (BIT(flags, 1))
			{
				u32 const left = (m_pp[10] >> 16) & 15, right = m_pp[10] & 0x3fff, bottom = m_pp[11] & 0x3fff;
				if (w.x * 16 < left || w.x * 16 + 15 > right || w.y * 16 + 15 >= bottom)
					for (u32 i = 0; i < PIXELS; ++i)
					{
						u32 const px = w.x * 16 + (i & 15), py = w.y * 16 + (i >> 4);
						if (px < left || px > right || py >= bottom)
							mask[i] = 0;
					}
			}
			u8 any = 0, every = 1;
			for (u32 i = 0; i < PIXELS; ++i)
			{
				any |= mask[i];
				every &= mask[i];
			}
			if (!any)
				continue;

			alignas(64) u32 value[PIXELS];
			float const *__restrict const red = w.color[BIT(flags, 2) ? 2 : 0], *__restrict const blue = w.color[BIT(flags, 2) ? 0 : 2];
			float const *__restrict const green = w.color[1], *__restrict const alpha = w.color[3];
			if (format == 3)
				for (u32 i = 0; i < PIXELS; ++i)
				{
					int const r = int(red[i] * 255 + 0.5f), g = int(green[i] * 255 + 0.5f), b = int(blue[i] * 255 + 0.5f), a = int(alpha[i] * 255 + 0.5f);
					value[i] = (u32(a) << 24) | (u32(r) << 16) | (u32(g) << 8) | u32(b);
				}
			else
				for (u32 i = 0; i < PIXELS; ++i)
				{
					int const r = int(red[i] * 255 + 0.5f), g = int(green[i] * 255 + 0.5f), b = int(blue[i] * 255 + 0.5f);
					value[i] = ((u32(r) >> 3) << 11) | ((u32(g) >> 2) << 5) | (u32(b) >> 3);
				}

			if (layout == 2)
			{
				u32 const address = wb[1] + (w.y * (wb[5] & 0xffff) + w.x) * 256 * size;
				u8 *const host = (address & 4095) + 256 * size <= 4096 ? w.mem.write_ptr(address) : nullptr;
				if (host && every && size == 4)
				{
					// four pixels that are next to each other at a time: left, right, and below them right, left
					for (u32 y = 0; y < 16; y += 2)
						for (u32 x = 0; x < 16; x += 2)
						{
							u32 const *const from = &value[y * 16 + x];
							u32 const four[4] = { from[0], from[1], from[17], from[16] };
							std::memcpy(host + s_mali_order.value[y][x] * 4, four, 16);
						}
					continue;
				}
				for (u32 i = 0; i < PIXELS; ++i)
				{
					if (!mask[i])
						continue;
					u32 const offset = s_mali_order.value[i >> 4][i & 15] * size;
					if (host)
						std::memcpy(host + offset, &value[i], size); // little-endian host
					else if (!w.mem.write(address + offset, size, value[i]))
						return false;
				}
				continue;
			}

			for (u32 y = 0; y < 16; ++y)
			{
				u32 const address = wb[1] + (w.y * 16 + y) * (wb[5] & 0xffff) * 8 + w.x * 16 * size;
				if (!std::any_of(&mask[y * 16], &mask[y * 16 + 16], [] (u8 visible) { return visible; }))
					continue;
				u8 *const host = (address & 4095) + 16 * size <= 4096 ? w.mem.write_ptr(address) : nullptr;
				if (host && every && size == 4)
				{
					std::memcpy(host, &value[y * 16], 64);
					continue;
				}
				for (u32 x = 0; x < 16; ++x)
				{
					if (!mask[y * 16 + x])
						continue;
					if (host)
						std::memcpy(host + x * size, &value[y * 16 + x], size);
					else if (!w.mem.write(address + x * size, size, value[y * 16 + x]))
						return false;
				}
			}
			continue;
		}

		for (u32 y = 0; y < 16; ++y)
			for (u32 x = 0; x < 16; ++x)
			{
				u32 const pixel = y * 16 + x, px = w.x * 16 + x, py = w.y * 16 + y;
				if (BIT(flags, 0) && !w.dirty[pixel])
					continue;
				if (BIT(flags, 1) && (px < ((m_pp[10] >> 16) & 15) || px > (m_pp[10] & 0x3fff) || py >= (m_pp[11] & 0x3fff)))
					continue;
				float rgba[4] = { w.color[0][pixel], w.color[1][pixel], w.color[2][pixel], w.color[3][pixel] };
				u64 value;
				u32 address;
				bool visible;
				if (!pp_writeback_value(wb, m_pp[3], rgba, w.depth[pixel], w.stencil[pixel], visible, value) ||
						!pp_writeback_address(wb, w.x, w.y, x, y, size, address))
					return false;
				if (visible && !w.mem.write(address, size, value))
					return false;
			}
	}
	return true;
}

void mali200_device::tile_renderer::draw_tiles(worker &w)
{
	w.mem.begin(m_mapping);
	w.fragments = 0;
	float clear[4];
	for (u32 c = 0; c < 4; ++c)
		clear[c] = BIT(m_pp[3], 0) ? mali_half(m_pp[6 + c / 2] >> ((c % 2) * 16)) : ((m_pp[6] >> (c * 8)) & 255) / 255.0f;
	float const clear_depth = (m_pp[4] & 0xffffff) / 16'777'215.0f;
	static constexpr u32 BATCH = 4;
	for (u32 first = m_next_tile.fetch_add(BATCH); first < m_tiles.size(); first = m_next_tile.fetch_add(BATCH))
	{
		for (u32 number = first; number < std::min<u32>(first + BATCH, m_tiles.size()); ++number)
		{
			if (m_failed.load(std::memory_order_relaxed))
				return;
			tile_list const &tile = m_tiles[number];
			w.x = tile.x;
			w.y = tile.y;
			for (u32 c = 0; c < 4; ++c)
				std::fill_n(w.color[c], PIXELS, clear[c]);
			std::fill_n(w.depth, PIXELS, clear_depth);
			std::fill_n(w.stencil, PIXELS, u8(m_pp[5]));
			std::fill_n(w.dirty, PIXELS, 0);
			bool good = true;
			for (u32 i = 0; i < tile.count && good; ++i)
				good = draw(w, m_primitives[tile.first + i]);
			if (!good || !write_back(w))
				m_failed.store(true, std::memory_order_relaxed);
		}
	}
}

void mali200_device::tile_renderer::thread_main(u32 number)
{
	u32 seen = 0;
	std::unique_lock<std::mutex> lock(m_mutex);
	while (true)
	{
		m_wake.wait(lock, [this, seen] { return m_quit || m_job != seen; });
		if (m_quit)
			return;
		seen = m_job;
		lock.unlock();
		prepare();
		draw_tiles(*m_workers[number]);
		lock.lock();
		if (!--m_busy)
			m_done.notify_one();
	}
}

// The first thread to get here reads the lists, the others wait for it.
void mali200_device::tile_renderer::prepare()
{
	if (!m_claimed.exchange(true))
	{
		m_failed = !prepare_job();
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_ready = true;
		}
		m_prepared.notify_all();
	}
	else
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		m_prepared.wait(lock, [this] { return m_ready; });
	}
}

bool mali200_device::tile_renderer::prepare_job()
{
	m_memory.begin(m_mapping);
	if (m_textures.size() > 4096)
		m_textures.clear();
	m_unknown = nullptr;
	if (std::endian::native != std::endian::little)
		return false;
	for (u32 unit = 0; unit < 3; ++unit)
	{
		u32 const *const wb = &m_pp[(0x100 + unit * 0x100) / 4];
		u32 const format = wb[2] & 15;
		if ((wb[0] & 3) && (wb[3] || wb[7] || (format > 8 && format < 13) || (wb[4] & 3) == 3))
			return unknown("writeback");
	}
	return read_lists();
}

// the emulation goes on and may change these
void mali200_device::tile_renderer::copy_registers()
{
	finish();
	std::copy_n(m_device.m_pp, std::size(m_pp), m_pp);
	std::copy_n(m_device.m_mmu, std::size(m_mmu), m_mmu);
	m_mapping = m_new_mapping;
}

void mali200_device::tile_renderer::prepare_only()
{
	copy_registers();
	m_failed = !prepare_job();
}

void mali200_device::tile_renderer::start()
{
	copy_registers();
	m_next_tile = 0;
	m_running = true;
	m_workers[0]->fragments = 0;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_ready = false;
		m_claimed = false;
		++m_job;
		m_busy = m_threads.size();
	}
	m_wake.notify_all();
}

bool mali200_device::tile_renderer::finish()
{
	if (m_running)
	{
		prepare();
		draw_tiles(*m_workers[0]);
		std::unique_lock<std::mutex> lock(m_mutex);
		m_done.wait(lock, [this] { return !m_busy; });
		m_running = false;
	}
	return !m_failed;
}

u64 mali200_device::tile_renderer::fragments() const
{
	u64 result = 0;
	for (auto const &w : m_workers)
		result += w->fragments;
	return result;
}

std::vector<u8> mali200_device::tile_renderer::read_target()
{
	std::vector<u8> result;
	for (tile_list const &tile : m_tiles)
		for (u32 unit = 0; unit < 3; ++unit)
		{
			u32 const *const wb = &m_pp[(0x100 + unit * 0x100) / 4];
			if (!(wb[0] & 3))
				continue;
			u32 const format = wb[2] & 15;
			u32 const size = format == 4 || format == 13 ? 1 : format == 3 || format == 8 || format == 15 ? 4 : format == 6 ? 8 : 2;
			for (u32 i = 0; i < PIXELS; ++i)
			{
				u32 address = 0;
				pp_writeback_address(wb, tile.x, tile.y, i & 15, i >> 4, size, address);
				for (u32 k = 0; k < size; ++k)
				{
					u8 byte = 0;
					m_memory.read(address + k, byte);
					result.push_back(byte);
				}
			}
		}
	return result;
}

void mali200_device::tile_renderer::write_target(std::vector<u8> const &data)
{
	size_t position = 0;
	for (tile_list const &tile : m_tiles)
		for (u32 unit = 0; unit < 3; ++unit)
		{
			u32 const *const wb = &m_pp[(0x100 + unit * 0x100) / 4];
			if (!(wb[0] & 3))
				continue;
			u32 const format = wb[2] & 15;
			u32 const size = format == 4 || format == 13 ? 1 : format == 3 || format == 8 || format == 15 ? 4 : format == 6 ? 8 : 2;
			for (u32 i = 0; i < PIXELS; ++i)
			{
				u32 address = 0;
				pp_writeback_address(wb, tile.x, tile.y, i & 15, i >> 4, size, address);
				for (u32 k = 0; k < size; ++k)
					m_memory.write(address + k, 1, data[position++]);
			}
		}
}
