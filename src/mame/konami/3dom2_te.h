// license:BSD-3-Clause
// copyright-holders:Philip Bennett
/***************************************************************************

    3DO M2 BDA Triangle Engine

***************************************************************************/
#ifndef MAME_KONAMI_3DOM2_TE_H
#define MAME_KONAMI_3DOM2_TE_H

#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

/***************************************************************************
    FORWARD DECLARATIONS
***************************************************************************/

class m2_bda_device;

/***************************************************************************
    TRIANGLE ENGINE DEVICE
***************************************************************************/

class m2_te_device : public device_t
{
public:
	m2_te_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	// Static configuration helpers
	auto general_int_handler() { return m_general_int_handler.bind(); }
	auto dfinstr_int_handler() { return m_dfinstr_int_handler.bind(); }
	auto iminstr_int_handler() { return m_iminstr_int_handler.bind(); }
	auto listend_int_handler() { return m_listend_int_handler.bind(); }
	auto winclip_int_handler() { return m_winclip_int_handler.bind(); }

	uint32_t read(offs_t offset);
	void write(offs_t offset, uint32_t data);

	uint32_t *tram_ptr() const { return &m_tram[0]; }

	enum te_reg_wmode
	{
		REG_WRITE,
		REG_INVALID,
		REG_SET,
		REG_CLEAR,
	};

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_stop() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override;

	TIMER_CALLBACK_MEMBER(command_done);

private:

	enum te_state
	{
		TE_STOPPED,
		TE_PAUSED,
		TE_RUNNING,
	};

	enum misc
	{
		PIP_RAM_WORDS           = 256,
		TEXTURE_RAM_WORDS       = 4096,
		PIP_RAM_BYTEMASK        = PIP_RAM_WORDS * 4 - 1,
		TEXTURE_RAM_BYTEMASK    = TEXTURE_RAM_WORDS * 4 - 1,
	};

	enum inst_type
	{
		INST_WRITE_REG  = 0x10000000,
		INST_VTX_SHORT  = 0x20000000,
		INST_VTX_LONG   = 0x30000000,
		INST_VTX_POINT  = 0x40000000,
		INST_MASK       = 0xf0000000,
	};

	enum vtx_flag
	{
		VTX_FLAG_SHAD   = 0x00010000,
		VTX_FLAG_TEXT   = 0x00020000,
		VTX_FLAG_PRSP   = 0x00040000,
		VTX_FLAG_NEW    = 0x00080000,
		VTX_FLAG_RM     = 0x00100000,
	};

	struct se_vtx
	{
		float x, y;
		float r, g, b, a;
		float w;
		float uw, vw;
		float iv[8];
	};

	struct slope_params
	{
		float y23;
		float y31;
		float y12;
		float x23;
		float x31;
		float x12;
		float xstep_long;
		float iAria;
	};

	struct rgba { uint8_t r, g, b, a; };

	// Defined below (after m_gc/m_es/m_tm/m_db, whose types it captures via
	// decltype) - see the definition for what this is and why it exists.
	struct render_snapshot;
	struct span_regs;

	// A supersampled copy of one framebuffer or Z buffer that the Triangle
	// Engine draws into when supersampling is on.  RAM stays the truth: the
	// samples are refreshed from RAM when a list first draws to the surface
	// (rows that differ from the last write-back) and averaged back down into
	// RAM when the list ends.
	struct ss_surface
	{
		uint32_t base = 0;          // RAM address of native row 0
		uint32_t stride = 0;        // native pixels per RAM row
		uint32_t bpp = 0;           // bytes per native pixel
		bool is_z = false;
		uint32_t width = 0;         // native pixels
		uint32_t height = 0;
		uint32_t pitch = 0;         // samples per row
		uint32_t rows = 0;          // sample rows
		bool valid = false;
		uint32_t gen = ~uint32_t(0);    // list generation this surface was last refreshed for
		uint32_t row_slot = 0;      // bytes of native_copy per native row
		std::unique_ptr<uint32_t []> data;
		std::unique_ptr<uint8_t []> native_copy;
		std::unique_ptr<uint8_t []> dirty;      // one flag per sample row
		bool touched = false;
	};

	// Destination-blender working state of one pixel (previously the member
	// field m_dbstate).  walk_span() keeps it in a local, so it is safe to run
	// from several worker threads at once and the compiler can hold it in
	// registers.
	struct pixel_scratch
	{
		uint32_t    x;
		uint32_t    y;

		rgba    ti;
		uint8_t ssb;

		rgba    src;
		uint8_t dsb; // from the source pixel
		uint8_t dst_dsb; // to the destination pixel

		rgba    srcpath;
		rgba    texpath;
		rgba    blend;
		rgba    dst;

		uint32_t status_bits = 0;
		uint32_t stats[16] = {};
	};

	// Status and statistics bits gathered while a band's spans are drawn.
	// They are merged into the real m_db.status/g_statistics once every band
	// has finished, so no two threads ever update the same copy.
	struct render_result
	{
		uint32_t status_bits = 0;
		uint32_t stats[16] = {};
	};

	// Drawing runs on worker threads while the emulation thread carries on
	// with the display list.  walk_edges() queues every row of a triangle as a
	// span_job, and flush_span_jobs() waits for the drawing to finish where the
	// CPU needs the picture.

	// What the rows of one triangle have in common.  Several triangles are
	// queued at once, so this cannot be read from m_es at drawing time.
	struct span_triangle
	{
		const render_snapshot *snapshot;    // register state the triangle was set up with
		uint32_t wrange;
		uint32_t r2l;
		uint32_t ddx_r, ddx_g, ddx_b, ddx_a;
		uint32_t ddx_uw, ddx_vw, ddx_w;
		uint32_t ddy_uw, ddy_vw, ddy_w;     // plane gradients per sample row (supersampling)
	};

	struct span_job
	{
		const span_triangle *tri;
		uint32_t y, xs, xe;
		int32_t r, g, b, a;
		uint32_t uw, vw, w;
		bool omit_right;
	};

	// Each row belongs to one band of rows, and a band's jobs are drawn in
	// order by one thread at a time, so no two threads ever write the same row
	// and the framebuffer needs no locking.
	//
	// The jobs of a band are a ring buffer.  The emulation thread writes jobs
	// and advances published; whichever thread owns the band draws them and
	// advances drawn.  A band is owned (active) from the moment that its bit in
	// render_sync::ready is set until the thread that took the bit finds
	// nothing left to draw.
	static constexpr uint32_t NUM_RENDER_BANDS = 32;
	static constexpr uint32_t RENDER_BAND_SHIFT = 3;    // log2 of the native rows in a band
	static constexpr uint32_t BAND_JOBS = 1024;         // must be a power of two

	// The members are spread over cache lines by the thread that writes them
	static constexpr size_t RENDER_ALIGN = 128;

	struct render_band
	{
		// Written by the emulation thread
		alignas(RENDER_ALIGN) std::atomic<uint32_t> published = 0;
		uint32_t queued = 0;                // jobs written so far, published or not
		uint32_t drawn_seen = 0;            // last known value of drawn
		std::unique_ptr<span_job []> jobs;

		// Written by the band's owner.  The emulation thread may use result
		// when everything is drawn.
		alignas(RENDER_ALIGN) std::atomic<uint32_t> drawn = 0;
		render_result result;

		// Written by both
		alignas(RENDER_ALIGN) std::atomic<bool> active = false;
	};

	struct render_sync
	{
		alignas(RENDER_ALIGN) std::atomic<uint32_t> ready = 0;      // one bit for each band with work and no thread
		alignas(RENDER_ALIGN) std::atomic<bool> list_open = false;  // more work may follow soon
		std::atomic<int32_t> workers = 0;                           // work items queued or running
	};

	const span_triangle &begin_triangle(uint32_t wrange);
	void queue_span_job(const span_triangle &tri, bool omit_right, uint32_t y, uint32_t xs, uint32_t xe, int32_t r, int32_t g, int32_t b, int32_t a, uint32_t uw, uint32_t vw, uint32_t w);
	void publish_span_jobs();
	void start_render_workers();
	static void *render_worker(void *param, int threadid);
	void draw_ready_bands(uint32_t start, bool wait);
	void draw_band(render_band &band);
	void wait_for_spans();
	void flush_span_jobs();

	// Supersampling (log2 of the scale per axis; 0 = off)
	uint32_t m_ss_shift = 0;
	uint32_t m_ss_ddy_uw = 0;
	uint32_t m_ss_ddy_vw = 0;
	uint32_t m_ss_ddy_w = 0;
	uint32_t m_list_gen = 0;
	std::vector<std::unique_ptr<ss_surface>> m_ss_surfaces;
	ss_surface *ss_get(uint32_t base, uint32_t stride, uint32_t bpp, bool is_z, uint32_t width, uint32_t height, bool create);
	void ss_acquire(ss_surface &s);
	void ss_resolve(render_snapshot &snap);
	void ss_writeback();
	void ss_writeback_rows(ss_surface &s, uint32_t row_begin, uint32_t row_end);
	static void *ss_writeback_work(void *param, int threadid);

	// One chunk of a surface's write-back, run on a worker thread
	struct ss_writeback_item
	{
		m2_te_device *dev;
		ss_surface *surf;
		uint32_t row_begin;
		uint32_t row_end;
	};
	static constexpr uint32_t SS_WRITEBACK_CHUNKS = 24;
	static constexpr uint32_t SS_WRITEBACK_MIN_ROWS = 16;  // fewer changed rows are written back inline
	std::array<ss_writeback_item, SS_WRITEBACK_CHUNKS> m_wb_items;
	uint32_t ss_read(const ss_surface &s, uint32_t x, uint32_t y) const { return (x < s.pitch && y < s.rows) ? s.data[y * s.pitch + x] : 0; }
	// The dirty flags of neighbouring rows share cache lines and the rows are
	// drawn by different worker threads, so a flag is only stored when it changes
	void ss_write(ss_surface &s, uint32_t x, uint32_t y, uint32_t v) { if (x < s.pitch && y < s.rows) { s.data[y * s.pitch + x] = v; if (!s.dirty[y]) s.dirty[y] = 1; } }

	void set_interrupt(uint32_t mask);
	void update_interrupts();

	void teicntl_w(uint32_t data, te_reg_wmode wmode);
	void tedcntl_w(uint32_t data, te_reg_wmode wmode);
	void master_mode_w(uint32_t data, te_reg_wmode wmode);

	void execute();
	void illegal_inst();
	uint32_t irp_fetch();
	float irp_fetch_float();

	void add_vertex(const se_vtx &vtx, uint32_t flags);
	void log_triangle(uint32_t flags);
	void setup_triangle(uint32_t flags);
	void calculate_slope(const slope_params &sp, float q1, float q2, float q3, float &slope_out, float &ddx_out);
	void walk_edges(uint32_t wrange);

	// walk_span() draws one span.  The mode registers of a list decide what
	// happens to each pixel, and decoding them again for every pixel costs far
	// more than the drawing itself, so the function is compiled once for each
	// of the register setups the games spend their time in, with Setup as a
	// constant, and once for everything else (SPAN_GENERAL).
	template <uint64_t Setup, bool Supersampled> void walk_span(render_result &result, const span_job &job);
	template <uint64_t Setup> static void apply_span_setup(span_regs &rg);
	using span_func = void (m2_te_device::*)(render_result &, const span_job &);
	struct span_version
	{
		uint64_t setup;
		span_func func[2];      // indexed by whether supersampling is on
	};
	template <uint64_t... Setups> static constexpr auto make_span_versions(std::integer_sequence<uint64_t, Setups...>);
	static uint64_t get_span_setup(const render_snapshot &snap);
	span_func get_span_func(const render_snapshot &snap) const;

	void texcoord_gen(pixel_scratch &ps, const span_regs &rg, uint32_t uw, uint32_t vw, uint32_t w,
						uint32_t & uo, uint32_t & vo);

	uint32_t lod_calc(uint32_t u0, uint32_t v0, uint32_t u1, uint32_t v1);

	uint32_t get_tram_bitdepth(pixel_scratch &ps, const span_regs &rg);

	void addr_calc(pixel_scratch &ps, const span_regs &rg, uint32_t u, uint32_t v, uint32_t lod,
					uint32_t & texaddr, uint32_t & texbit, uint32_t & tdepth);

	void get_texture_color(pixel_scratch &ps, const span_regs &rg, uint32_t u, uint32_t v, uint32_t lod,
							uint32_t & r, uint32_t & g, uint32_t & b, uint32_t & a, uint32_t & s);

	void get_texel(pixel_scratch &ps, const span_regs &rg, uint32_t u, uint32_t v, uint32_t lod,
		uint32_t &r_ti, uint32_t &g_ti, uint32_t &b_ti, uint32_t &a_ti, uint32_t &ssb_ti);

	void texture_fetch(uint32_t texaddr, uint32_t texbit, uint32_t tdepth,
		uint32_t &r_ti, uint32_t &g_ti, uint32_t &b_ti, uint32_t &a_ti, uint32_t &ssb_ti);

	void select_lerp(pixel_scratch &ps, const span_regs &rg, uint32_t sel,
					uint32_t ri, uint32_t gi, uint32_t bi, uint32_t ai,
					uint32_t rt, uint32_t gt, uint32_t bt, uint32_t at, uint32_t ssbt,
					uint32_t & ar, uint32_t & ag, uint32_t & ab );

	void select_mul(pixel_scratch &ps, const span_regs &rg, uint32_t sel, uint32_t ai, uint32_t at, uint32_t ssbt,
					uint32_t & a );

	void texture_blend(pixel_scratch &ps, const span_regs &rg, uint32_t ri, uint32_t gi, uint32_t bi, uint32_t ai,
						uint32_t rt, uint32_t gt, uint32_t bt, uint32_t at, uint32_t ssbt,
						uint32_t &ro, uint32_t &go, uint32_t &bo, uint32_t &ao, uint32_t &ssbo);

	void destination_blend(pixel_scratch &ps, const span_regs &rg, uint32_t x, uint32_t y, const rgba & ti_color, uint8_t ssb);

	uint8_t color_blend(pixel_scratch &ps, const span_regs &rg, uint8_t ct, uint8_t cti, uint8_t cs, uint8_t csrc,
						uint8_t dm10, uint8_t dm11,
						uint8_t dm20, uint8_t dm21);

	void select_alpha_dsb(pixel_scratch &ps, const span_regs &rg);
	uint8_t get_tex_coef(pixel_scratch &ps, const span_regs &rg, uint8_t cs, uint8_t dm1const0, uint8_t dm1const1);
	uint8_t get_src_coef(pixel_scratch &ps, const span_regs &rg, uint8_t cti, uint8_t dm2const0, uint8_t dm2const1);
	uint8_t dither(uint8_t in, uint8_t dithval);
	uint8_t alu_calc(pixel_scratch &ps, const span_regs &rg, uint16_t a, uint16_t b);
	void select_src_pixel(pixel_scratch &ps, const span_regs &rg);
	void select_tex_pixel(pixel_scratch &ps, const span_regs &rg);
	void write_dst_pixel(pixel_scratch &ps, const span_regs &rg);

	uint8_t read_tram8(offs_t address) const;
	uint16_t read_tram16(offs_t address) const;
	uint32_t read_tram32(offs_t address) const;
	void write_tram8(offs_t address, uint8_t data);
	void write_tram16(offs_t address, uint16_t data);
	void write_tram32(offs_t address, uint32_t data);

	uint8_t read_pipram8(offs_t address) const;
	uint16_t read_pipram16(offs_t address) const;
	uint32_t read_pipram32(offs_t address) const;
	void write_pipram32(offs_t address, uint32_t data);

	uint32_t readbits_from_ram(uint32_t & src_addr, uint32_t & bit_offs, uint32_t bits);
	void load_texture();

	emu_timer           *m_done_timer;
	m2_bda_device       *m_bda;

	devcb_write_line    m_general_int_handler;
	devcb_write_line    m_dfinstr_int_handler;
	devcb_write_line    m_iminstr_int_handler;
	devcb_write_line    m_listend_int_handler;
	devcb_write_line    m_winclip_int_handler;

	// Registers
	union
	{
		struct
		{
			uint32_t te_master_mode;
			uint32_t reserved;
			uint32_t teicntl_data;
			uint32_t teicntl;
			uint32_t tedcntl_data;
			uint32_t tedcntl;
			uint32_t iwp;
			uint32_t irp;
			uint32_t int_enable;
			uint32_t int_status;
			uint32_t vertex_ctrl;
		};
		uint32_t m_regs[11];
	} m_gc;

	union
	{
		struct
		{
			se_vtx  vertices[3];
			uint32_t    reserved[16];
			uint32_t    vertex_state;
		};
		uint32_t m_regs[65];
	} m_se;

	struct
	{
		union
		{
			struct
			{
				uint32_t es_cntl;
				uint32_t es_capaddr;
				uint32_t es_capdata;
			};
			uint32_t m_regs[3];
		};
		union
		{
			struct
			{
				uint32_t x1;
				uint32_t y1;
				uint32_t r1;
				uint32_t g1;
				uint32_t b1;
				uint32_t a1;
				uint32_t w1;
				uint32_t uw1;
				uint32_t vw1;
				uint32_t x2;
				uint32_t y2;
				uint32_t y3;
				uint32_t xstep_0;
				uint32_t xstep_1;
				uint32_t xstep_long;
				uint32_t xystep_0;
				uint32_t xystep_1;
				uint32_t xystep_long;
				uint32_t dy_0;
				uint32_t dy_1;
				uint32_t dy_long;
				uint32_t ddx_r;
				uint32_t ddx_g;
				uint32_t ddx_b;
				uint32_t ddx_a;
				uint32_t ddx_w;
				uint32_t ddx_uw;
				uint32_t ddx_vw;
				uint32_t slope_r;
				uint32_t slope_g;
				uint32_t slope_b;
				uint32_t slope_a;
				uint32_t slope_uw;
				uint32_t slope_vw;
				uint32_t slope_w;
				uint32_t r2l;
			};
			uint32_t m_buffer_regs[36];
		};
	} m_es;

	union
	{
		struct
		{
			uint32_t tex_cntl;
			uint32_t texld_cntl;
			uint32_t tex_addr_cntl;
			uint32_t tex_pip_cntl;
			uint32_t tex_tab_cntl;
			union
			{
				uint32_t tex_lod_base0;
				uint32_t texld_dstbase;
				uint32_t tex_mm_dstbase;
			};
			uint32_t tex_lod_base1;
			uint32_t tex_lod_base2;
			uint32_t tex_lod_base3;
			union
			{
				uint32_t texld_srcbase;
				uint32_t tex_mm_srcbase;
			};
			union
			{
				uint32_t tex_bytecnt;
				uint32_t tex_rowcnt;
				uint32_t tex_texcnt;
			};
			uint32_t uv_max;
			uint32_t uv_mask;
			uint32_t tex_srctype01;
			uint32_t tex_srctype23;
			uint32_t tex_exptype;
			union
			{
				uint32_t tex_srcconst0;
				uint32_t tex_clrconst;
				uint32_t tex_catconst0;
			};
			union
			{
				uint32_t tex_srcconst1;
				uint32_t tex_pipconst1;
			};
			union
			{
				uint32_t tex_srcconst2;
				uint32_t tex_catiConst0;
			};
			union
			{
				uint32_t tex_srcconst3;
				uint32_t tex_caticonst1;
			};
			uint32_t tex_srcexp;
		};
		uint32_t m_regs[21];
	} m_tm;

	union
	{
		struct
		{
			uint32_t snoop;
			uint32_t supergen_ctrl;
			uint32_t usergen_ctrl;
			uint32_t discard_ctrl;
			uint32_t status;
			uint32_t int_ctrl;
			uint32_t fbclip;
			uint32_t x_winclip;
			uint32_t y_winclip;
			uint32_t dst_ctrl;
			uint32_t dst_baseaddr;
			uint32_t dst_xstride;
			uint32_t src_ctrl;
			uint32_t src_baseaddr;
			uint32_t src_xstride;
			uint32_t src_offset;
			uint32_t z_ctrl;
			uint32_t z_baseaddr;
			uint32_t z_offset;
			uint32_t z_clip;
			uint32_t ssbdsb_ctrl;
			uint32_t const_in;
			uint32_t txt_mult_cntl;
			uint32_t txt_coef_const0;
			uint32_t txt_coef_const1;
			uint32_t src_mult_cntl;
			uint32_t src_coef_const0;
			uint32_t src_coef_const1;
			uint32_t alu_ctrl;
			uint32_t src_alpha_ctrl;
			uint32_t dst_alpha_ctrl;
			uint32_t dst_alpha_const;
			uint32_t dither_mat_a;
			uint32_t dither_mat_b;
		};
		uint32_t m_regs[34];
	} m_db;

	te_state    m_state;

	std::unique_ptr<uint32_t[]> m_pipram;
	std::unique_ptr<uint32_t[]> m_tram;

	// Definition of the forward-declared render_snapshot (see its forward
	// declaration above, near pixel_scratch, for what it's for). Defined
	// here since it captures m_gc/m_es/m_tm/m_db's types via decltype.
	struct texture_snapshot
	{
		std::array<uint32_t, PIP_RAM_WORDS> pipram;
		std::array<uint32_t, TEXTURE_RAM_WORDS> tram;
	};

	struct render_snapshot
	{
		decltype(m_gc) gc;
		decltype(m_es) es;
		decltype(m_tm) tm;
		decltype(m_db) db;
		const texture_snapshot *tex = nullptr;
		ss_surface *dst_surf = nullptr;
		ss_surface *z_surf = nullptr;
		ss_surface *src_surf = nullptr;
		span_func draw = nullptr;       // the version of walk_span() for this setup
	};

	// Register state the per-pixel functions read, copied per span from a
	// render_snapshot - see walk_span()
	struct span_regs
	{
		decltype(m_gc) gc;
		decltype(m_es) es;
		decltype(m_tm) tm;
		decltype(m_db) db;
		const uint32_t *tram;
		const uint32_t *pipram;
		ss_surface *dst_surf;
		ss_surface *z_surf;
		ss_surface *src_surf;
		uint32_t ss_shift;
		uint8_t *ram;
		uint32_t ram_mask;
	};

	// Most-recently-taken snapshot and whether a register write has touched
	// any of render_snapshot's fields since it was taken. begin_triangle()
	// takes a fresh snapshot (copying the current live m_gc/m_es/m_tm/m_db/
	// m_pipram/m_tram) the first time it's called after the dirty flag is
	// set, and reuses it for every subsequent triangle until the next write().
	// This is what lets write() mutate the live members immediately, without
	// waiting for already-queued jobs to finish drawing first - they point to
	// the snapshot that was current when they were queued, so they're immune
	// to the live members changing under them.
	const render_snapshot *m_cur_snapshot = nullptr;
	bool m_snapshot_dirty = true;

	// Texture RAM and PIP RAM are copied into a snapshot of their own, only
	// when load_texture() or a PIP RAM register write has changed them, and
	// shared by every register snapshot taken until the next change.
	const texture_snapshot *m_cur_tex = nullptr;
	bool m_tex_dirty = true;

	// Triangles and snapshots that queued jobs point to.  They are used from
	// the start again whenever everything has been drawn.
	static constexpr uint32_t MAX_TRIANGLES = 4096;
	static constexpr uint32_t MAX_SNAPSHOTS = 1024;
	static constexpr uint32_t MAX_TEXTURES = 128;
	std::unique_ptr<span_triangle []> m_triangles;
	std::unique_ptr<render_snapshot []> m_snapshots;
	std::array<std::unique_ptr<texture_snapshot>, MAX_TEXTURES> m_textures;
	uint32_t m_triangles_used = 0;
	uint32_t m_snapshots_used = 0;
	uint32_t m_textures_used = 0;

	// Jobs are handed to the workers whenever this much work has built up, so
	// drawing overlaps triangle setup instead of starting at list end.  A unit
	// is roughly the cost of a pixel.
	static constexpr uint32_t PUBLISH_WORK = 2048;
	static constexpr uint32_t SPAN_WORK = 16;           // cost of a span on top of its pixels

	// How often a worker looks for more work in vain before it goes to sleep
	static constexpr uint32_t MAX_IDLE_SPINS = 10000;

	std::unique_ptr<render_band []> m_bands;
	std::unique_ptr<render_sync> m_render_sync;
	osd_work_queue *m_render_queue = nullptr;
	int32_t m_render_workers = 0;
	std::thread::id m_emulation_thread;
	uint32_t m_staged_bands = 0;    // bands with jobs that have not been published yet
	uint32_t m_staged_work = 0;
};

DECLARE_DEVICE_TYPE(M2_TE, m2_te_device)

#endif // MAME_KONAMI_3DOM2_TE_H
