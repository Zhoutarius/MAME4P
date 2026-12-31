// license:BSD-3-Clause
// copyright-holders:Ville Linde
/*  Konami Cobra System

    Driver by Ville Linde


    Games on this hardware
    ----------------------

    Game                                     ID        Year    Notes
    -----------------------------------------------------------------------
    Fighting Bujutsu / Fighting Wu-Shu     | GN645   | 1997  |
    Racing Jam DX                          | GY676   | 1997  | GY676-PWB(F) LAN board


    Hardware overview:

    COBRA/603 GN645-PWB(A)   CPU Board
    ----------------------------------
        IBM PowerPC 603EV
        Motorola XPC105ARX66CD (MPC105)

    COBRA/403 GN645-PWB(B)   SUB Board
    ----------------------------------
        IBM PowerPC 403GA-JC33C1 (32MHz)
        TI TMS57002
        Ricoh RF5c400
        M48T58-70PC1 Timekeeper
        ADC1038CIN A/D Converter
        2x AM7203A(?) FIFO (2K x 9)

    COBRA/604 GN645-PWB(C)   GFX Board
    ----------------------------------
        IBM PowerPC 604
        Motorola XPC105ARX66CD (MPC105)
        Toshiba TMP47P241VM MCU (internal ROM?)
        4x CY7C4231 FIFO (2K x 9)
        Xilinx XC4300E FPGA
        Xilinx XC9536 FPGA

    GN645-PWB(D) Video Board (Also labeled IBM 36H3800. Seems to be related to the RS/6000 OpenGL accelerators.)
    -----------------------------------
        89G9380 (Xilinx part with an IBM sticker)
        PKA0702
        PLA0702 (4 dies on the chip)
        RAA0800
        BTA0803
        4x TOA2602
        Bt121KPJ80 RAMDAC

    GY676-PWB(F) LAN Board
    ----------------------
        Xilinx XC5210 FPGA
        Xilinx XC5204 FPGA
        Konami K001604 (2D tilemaps + 2x ROZ)
        Bt121KPC80 RAMDAC
*/

/*
    check_color_buffer(): 0, 0
        gfxfifo_exec: ram write 00100: 00000800
        gfxfifo_exec: ram write 00104: 00000000
        gfxfifo_exec: ram write 00108: 00000080
        gfxfifo_exec: ram write 0010C: 00000080
        gfxfifo_exec: ram write 00110: 20200000
        gfxfifo_exec: ram write 00120: 08800800
        gfxfifo_exec: ram write 00124: 00081018
        gfxfifo_exec: ram write 00128: 08080808
        gfxfifo_exec: ram write 80100: 00800000
        gfxfifo_exec: ram write 80104: 00800000
        gfxfifo_exec: ram write 80110: 00800000
        gfxfifo_exec: ram write 800A8: 00000000
        gfxfifo_exec: ram write 80108: 00000000

    check_color_buffer(): 0, 1
        gfxfifo_exec: ram write 00120: 08800800
        gfxfifo_exec: ram write 00124: 00081018
        gfxfifo_exec: ram write 00128: 08080808
        gfxfifo_exec: ram write 80100: 00200000
        gfxfifo_exec: ram write 80104: 00200000
        gfxfifo_exec: ram write 80110: 00200000
        gfxfifo_exec: ram write 800A8: 00000000

    check_overlay_buffer():
        gfxfifo_exec: ram write 00120: 08800800
        gfxfifo_exec: ram write 00124: 00081018
        gfxfifo_exec: ram write 00128: 08080808
        gfxfifo_exec: ram write 80100: 000E0000
        gfxfifo_exec: ram write 80104: 000E0000
        gfxfifo_exec: ram write 80110: 000E0000
        gfxfifo_exec: ram write 800A8: 00000000

    check_z_buffer():
        gfxfifo_exec: ram write 00120: 08000800
        gfxfifo_exec: ram write 00124: 00000010
        gfxfifo_exec: ram write 00128: 00001010
        gfxfifo_exec: ram write 80100: 00000000
        gfxfifo_exec: ram write 80104: 00000800
        gfxfifo_exec: ram write 80110: 00000800
        gfxfifo_exec: ram write 800A8: 80000000

    check_stencil_buffer():
        gfxfifo_exec: ram write 00120: 08000800
        gfxfifo_exec: ram write 00124: 00000010
        gfxfifo_exec: ram write 00128: 00001010
        gfxfifo_exec: ram write 80100: 00000000
        gfxfifo_exec: ram write 80104: 00000200
        gfxfifo_exec: ram write 80110: 00000200
        gfxfifo_exec: ram write 800A8: 80000000



    Bujutsu GL functions (603 board):

    ?         : glDebugSwitch
    0x0000b784: glBindTexture?
    0x0000d40c: glEnable?
    0x0000d7f4: glDisable?
    0x0000d840: glAlphaFunc
    0x0000d9a4: glNewList
    0x0000dab0: glMatrixMode
    ?         : glOrtho
    ?         : glViewport
    0x0000db6c: glIdentity?
    0x0000dbf0: glFrustum
    ?         : glCullFace
    ?         : glClear
    ?         : glCallList
    ?         : glLightfv
    ?         : glMaterialfv
    0x0001b5c8: glBlendFunc
    0x0001b8b0: glStencilOp
    ?         : glStencilFunc
    0x000471e0: glTexParameterf
    0x0004a228: glColorMaterial
    ?         : glFogfv
    ?         : glFogf
    0x0004a7a8: glDepthFunc
    0x000508a8: glMaterialf
    0x000508fc: glLightModelfv
    0x00050a50: glTexEnvf
    ?         : glTexEnvfv
    0x00050cc8: ? (param 0xff) could be glStencilMask
    0x00050d54: glFogi
    0x00050da0: glHint
    0x000cba6c: glTexParameteri



    GFX Registers:

        The meanings come from the games' own GFX programs, which have a list of test modes with
        their names, e.g. "StencilMod(K,K,R)" and "TexWrap(M,R)".

        0x00090:        Viewport width / 2 (256.0 after power-on: the games read it to get the width of the screen)
        0x0009c:        Viewport center X
        0x000a4:        Viewport height / 2 (negative, as Y goes up)
        0x000ac:        Viewport center Y
        0x000b8:        Depth scale
        0x000bc:        Depth offset

        0x000c4:        x------- -------- -------- --------             Triangle strips (0 = fans, see below)

        0x00114:        xxxxxxxx xxxxxxxx -------- --------             Framebuffer pixel read line count
                        -------- -------- xxxxxxxx xxxxxxxx             Framebuffer pixel read pixel count

        0x00118:        xxxxxxxx xxxxxxxx -------- --------             Framebuffer pixel read X pos
                        -------- -------- xxxxxxxx xxxxxxxx             Framebuffer pixel read Y pos

        0x0011c:        Same as above?

        0x00454:        (mask 0xff) 0x80000000                          Tex related

        0x00458:        Set to 0x02100000 (0xff) by texselect()

                        ------xx -------- -------- --------             Texture select (0-3)
                        -------- ---x---- -------- --------             ?

        0x02900:        -------- -------- -------- --------             Texture[0] ?

        0x02904:        -------- ------xx xx------ --------             Texture[0] mag filter (0 = nearest, 1 = linear)
                        -------- -------- --xxxx-- --------             Texture[0] min filter (0 = nearest, 1 = linear)

        0x02908:        -------- ----xxx- -------- --------             Texture[0] wrap S (0 = repeat, 1 = mirror, 2 = clamp)
                        -------- -------x xx------ --------             Texture[0] wrap T

        0x02910:        xxxx---- -------- -------- --------             Texture[0] width shift (size = 1 << X)
                        ----xxxx -------- -------- --------             Texture[0] height shift (size = 1 << X)
                        -------- ----x--- -------- --------             ?
                        -------- -------- -x------ --------             ?
                        -------- -------- -------- xxx-----             Texture[0] format (texel size, 2 = 4-bit, 3 = 8-bit, 4 = 16-bit)
                        -------- -------- -------- ---xxx--             Texture[0] format param

        0x02914:        xxxxxxxx xxxxxxxx xxxx---- --------             Texture[0] address

        0x02980:        Texture[1] ?
        0x02984:        Texture[1] min/mag filter
        0x02988:        Texture[1] wrap
        0x02990:        Texture[1] width/height/format
        0x02994:        Texture[1] address

        0x02a00:        Texture[2] ?
        0x02a04:        Texture[2] min/mag filter
        0x02a08:        Texture[2] wrap
        0x02a10:        Texture[2] width/height/format
        0x02a14:        Texture[2] address

        0x02a80:        Texture[3] ?
        0x02a84:        Texture[3] min/mag filter
        0x02a88:        Texture[3] wrap
        0x02a90:        Texture[3] width/height/format
        0x02a94:        Texture[3] address

        0x40018:        Set to 0x0001040a (0xc0) by mode_stipple()      (bits 24..27 = stipple pattern?)
        0x400d0:        Set to 0x80000000 (0x80) by mode_stipple()

        0x400f4:        xxx----- -------- -------- --------             Texture select (0-3)

        0x40114:        -------- ----x--- -------- --------             Scissor enable

        0x40138:        Set to 0x88800000 (0xe0) by mode_viewclip()

        0x40160:        xxxxxxxx xxxxxxxx -------- --------             Scissor Left
                        -------- -------- xxxxxxxx xxxxxxxx             Scissor Top

        0x40164:        xxxxxxxx xxxxxxxx -------- --------             Scissor Right
                        -------- -------- xxxxxxxx xxxxxxxx             Scissor Bottom

        0x40170:        xxxxxxxx xxxxxxxx -------- --------             Viewport Left
                        -------- -------- xxxxxxxx xxxxxxxx             Viewport Top

        0x40174:        xxxxxxxx xxxxxxxx -------- --------             Viewport Right
                        -------- -------- xxxxxxxx xxxxxxxx             Viewport Bottom

        0x40198:        x------- -------- -------- --------             Alpha test enable?
                        -------- xxx----- -------- --------             Alpha test function (0 = never, 1 = less, 2 = lequal, 3 = greater,
                                                                                             4 = gequal, 5 = equal, 6 = notequal, 7 = always)
                        -------- -------- xxxxxxxx xxxxxxxx             Alpha test reference value (0x7fff = 1.0)

        0x4019c:        x------- -------- -------- --------             Fog enable
                        ----x--- -------- -------- --------             0 = table fog, 1 = linear fog

        0x401a8:        xxxxxxxx xxxxxxxx -------- --------             Fog color R (0x7fff = 1.0)
                        -------- -------- xxxxxxxx xxxxxxxx             Fog color G
        0x401ac:        xxxxxxxx xxxxxxxx -------- --------             Fog color B
        0x401b8:        (mask 0x20): 0x00400000                         ?

        0x401bc:                                                        Texture env mode
                        xxx----- -------- -------- --------             ?
                        ---xxx-- -------- -------- --------             ?

        0x8001c:        (mask 0xfe) 0xc1d60060 = (not equal, 6)         Stencil register
                                    0xca9b0010 = (not equal, 1)
                                    0x037dfff0 = (never)
                                    0x2616fff0 = (greater)
                                    0x459cfff0 = (greater/equal)
                                    0x6672fff0 = (less)
                                    0x8827fff0 = (less/equal)
                                    0xa92b0100 = (equal, 16)

                        -------- -------- xxxxxxxx xxxx----             Stencil compare mask
                        ----xxxx xxxxxxxx -------- --------             Stencil reference value
                        xxx----- -------- -------- --------             Stencil function (0 = never, 1 = less, 2 = lequal, 3 = greater,
                                                                                          4 = gequal, 5 = equal, 6 = notequal, 7 = always)
                                                                        (the stored value is on the left: the opposite of OpenGL)

        0x80020:        -------- ----xxx- -------- --------             Depth test function (as above)

        0x80040:        (mask 0x0f)                                     Fog color R for blending
        0x80044:        (mask 0x0f)                                     Fog color G for blending
        0x80048:        (mask 0x0f)                                     Fog color B for blending

        0x80050:        (mask 0x7c) 0x04445500 = (As, 1-As)             Blend register
                                    0x04111100 = (1, 1)
                                    0x04441100 = (As, 1)
                                    0x04114400 = (1, As)
                                    0x04681100 = (Cd, 1)
                                    0x04680000 = (Cd, 0)
                                    0x04002400 = (0, Cs)
                                    0x04e11100 = (Ad, 1-Ad)
                                    0x04889900 = (pseudo-fog)
                                    0x0c405100 = (As, 1-As), used with fog

                        ----x--- -------- -------- --------             Blend with the fog color instead of the framebuffer
                        -------- xxxx---- -------- --------             Source factor (0 = 0, 1 = 1, 2 = Cs, 4 = As, 5 = 1-As, 6 = Cd,
                                                                                       8 = Ad, 9 = 1-Ad)
                        -------- ----xxxx -------- --------             Source factor for alpha
                        -------- -------- xxxx---- --------             Dest factor
                        -------- -------- ----xxxx --------             Dest factor for alpha

        0x80054:        xxxx---- -------- -------- --------             Stencil operation if the stencil test fails
                        ----xxxx -------- -------- --------             Stencil operation if the depth test fails
                        -------- xxxx---- -------- --------             Stencil operation if both pass
                                                                        (0 = keep, 2 = zero, 4 = replace, 6 = increment, 8 = decrement, a = invert)

        0x800a4:        x------- -------- -------- --------             Logic op enable?
                        -----xxx x------- -------- --------             Logic op (0 = clear, 1 = and, 2 = and reverse, 3 = copy,
                                                                                  4 = and inverted, 5 = noop, 6 = xor, 7 = or inverted,
                                                                                  8 = nor, 9 = equiv, 10 = invert, 11 = or reverse,
                                                                                  12 = copy inverted, 13 = or inverted, 14 = nand, 15 = set)

        0x80114:        (0xcc) by mode_colormask()
        0x80118:        (0xcc) by mode_colormask()

        0x8011c:        xxxxxxxx xxxx---- -------- --------             Stencil mask

        0x80110:        xxxxxxxx xxxxxxxx -------- --------             Buffers to draw to (0x0080 = color 0, 0x0020 = color 1, 0x000e = overlay)
                        -------- -------- ----x--- --------             Depth buffer
                        -------- -------- ------x- --------             Stencil buffer

        0x80120:        -------- -------- xxxxxxxx xxxxxxxx             Depth mask register

        0xc0c00..fff:   Texture RAM readback
        0xc3020:        Start address for texram writes?
        0xc3028:        Reads address from texram?
        0xc4c00..fff:   Texture RAM readback
        0xc8c00..fff:   Texture RAM readback
        0xccc00..fff:   Texture RAM readback



    GFX display registers ("pumpkin"):

        64 bits each, written with the commands 00600000 10500010 (select) and 00600000 10500018 (write).
        init_raster() in the boot ROMs sets all of them, and the registers above, from tables: at 0x6438 and
        0x65e8 in 645a03.u17, with the number of the register and its value.

        0x0000:         xxx (low word)                                  Picture buffer to show (0x0010 in Racing Jam DX)
        0x0008:         xxxxxxxx xxxxxxxx (low word)                    Width / 4 (512 pixels)
                        -------- -------- xxxxxxxx xxxxxxxx             Total width / 4 (640)
        0x0009:                                                         End and start of the horizontal sync / 4
        0x000b:         xxxxxxxx xxxxxxxx (low word)                    Height (400 lines)
                        -------- -------- xxxxxxxx xxxxxxxx             Total height (449)
        0x000c:                                                         End and start of the vertical sync (419, 416)
        0x0100..04ff:   Gamma table, 10 bits for each of the colors.  The games leave it linear.



    GFX test scenes:

        drawcheck() in Fighting Wu-Shu's GFX program draws 122 scenes with names, e.g. "TexFilter", and compares
        CRC-32s of 256x200 pixels of the color, depth and stencil buffers with those of the real chip.  That
        needs the chip's exact arithmetic, so the check is skipped.  Racing Jam DX has the same scenes, and draws
        them, but the results are ignored.  A CRC can be solved for a few unknown pixels:

        - A pixel in a color buffer has 8 bits of R, G, B and A each, with R on top.  Colors are rounded to the
          nearest of 0-255.  (The alpha of the picture isn't emulated: the games don't use it.)
        - The depth buffer has 24 bits.  In a word, the upper 16 of them are at the bottom, and the lower 8 on top.
        - A point is the pixel that it is in.  Lines are sampled at the centers of the pixels, and their colors
          change linearly on the screen, without perspective.
        - A triangle fan is a command with only the first vertex, with 1 as the extra flags, and one with the others.
          This isn't emulated: the games only draw strips and lines.



        Bujutsu status:

        Main:
             0xe948 ->  0x1ea4(): Waiting for [0x168700] != 1  @ 0x1ebc

        Gfx:
            0x3b1a0 -> 0x3ad70(): Waiting for [0x132000] != 0  @ 0x3adf4

*/


#include "emu.h"

#include "k001604.h"
#include "konppc_jvshost.h"
#include "windy2.h"

#include "bus/ata/ataintf.h"
#include "bus/ata/hdd.h"
#include "cpu/powerpc/ppc.h"
#include "cpu/tms57002/tms57002.h"
#include "machine/adc1038.h"
#include "machine/lpci.h"
#include "machine/timekpr.h"
#include "sound/rf5c400.h"
#include "video/rgbutil.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include "corefloat.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>

#define LOG_DEBUG_STATES   (1U << 1)

#define VERBOSE (0)
#include "logmacro.h"

#define LOG_GFX_RAM_WRITES (0)
#define LOG_DRAW_COMMANDS  (0)

namespace {

#define GFXFIFO_IN_VERBOSE          0
#define GFXFIFO_OUT_VERBOSE         0
#define M2SFIFO_VERBOSE             0
#define S2MFIFO_VERBOSE             0

#define ENABLE_BILINEAR             1


class cobra_state;

/* Cobra Renderer class */

struct cobra_polydata
{
	// where it is drawn
	uint8_t buffers;                    // the picture buffers, see BUFFER_*
	int16_t left, top, right, bottom;   // the last two are the first ones outside
	bool depth_write;
	uint16_t stencil_write;             // which bits

	// the tests: 0 = never, 1 = less, 2 = less or equal, 3 = greater, 4 = greater or equal,
	// 5 = equal, 6 = not equal, 7 = always
	uint8_t alpha_func;
	uint8_t depth_func;
	uint8_t stencil_func;
	uint16_t alpha_ref;                 // 0x7fff = 1.0
	uint16_t stencil_ref;
	uint16_t stencil_mask;
	std::array<uint8_t, 3> stencil_op;  // after failing the stencil test, the depth test, and none

	uint8_t blend_src, blend_dst;
	bool fog;                           // blend with the fog colour, not with the picture
	std::array<uint16_t, 3> fog_color;  // 0x7fff = 1.0

	uint32_t tex_format;
	uint32_t tex_address;
	uint8_t tex_wrap_u, tex_wrap_v;     // 0 = repeat, 1 = mirror, 2 = clamp
	bool tex_linear;
};

// The triangles are collected until the picture is finished, something else needs to get at it, or there are
// some and the threads are idle.  Threads then draw them in the background, each of them one band of lines at
// a time.

class cobra_renderer
{
public:
	struct vertex_t
	{
		float x, y;
		std::array<float, 8> p;
	};

	struct extent_t
	{
		struct param_t
		{
			float start, dpdx;
		};

		int32_t startx, stopx;
		std::array<param_t, 8> param;
	};

	cobra_renderer(cobra_state &cobra, screen_device &screen)
		: m_cobra(cobra)
		, m_screen(screen)
		, m_queue(osd_work_queue_alloc(WORK_QUEUE_FLAG_MULTI))
	{
		m_saved_pictures = make_unique_clear<uint32_t[]>(4 * WIDTH * HEIGHT);
		m_texture_ram = make_unique_clear<uint32_t[]>(0x100000);

		m_framebuffer = std::make_unique<bitmap_rgb32>( 1024, 1024);
		m_backbuffer = std::make_unique<bitmap_rgb32>( 1024, 1024);
		m_overlay = std::make_unique<bitmap_rgb32>( 1024, 1024);
		m_zbuffer = std::make_unique<bitmap_ind32>(1024, 1024);
		m_stencil = std::make_unique<bitmap_ind32>(1024, 1024);

		m_gfx_regmask = std::make_unique<uint32_t[]>(0x100);
		for (int i=0; i < 0x100; i++)
		{
			uint32_t mask = 0;
			if (i & 0x01) mask |= 0x0000000f;
			if (i & 0x02) mask |= 0x000000f0;
			if (i & 0x04) mask |= 0x00000f00;
			if (i & 0x08) mask |= 0x0000f000;
			if (i & 0x10) mask |= 0x000f0000;
			if (i & 0x20) mask |= 0x00f00000;
			if (i & 0x40) mask |= 0x0f000000;
			if (i & 0x80) mask |= 0xf0000000;

			m_gfx_regmask[i] = mask;
		}
	}

	~cobra_renderer()
	{
		wait_for_threads();
		osd_work_queue_free(m_queue);
	}

	screen_device &screen() const { return m_screen; }
	template <bool Textured>
	void render_scan(int32_t scanline, const extent_t &extent, const cobra_polydata &state);

	void gfx_init();
	void gfx_exit();
	void gfx_reset();
	void gfx_fifo_exec();
	uint32_t gfx_read_gram(uint32_t address);
	void gfx_write_gram(uint32_t address, uint32_t mask, uint32_t data);
	uint64_t gfx_read_reg();
	void gfx_write_reg(uint64_t data);

	void register_save(device_t &owner);
	void pre_save();
	void post_load();

	void display(bitmap_rgb32 *bitmap, const rectangle &cliprect);

private:
	cobra_state &m_cobra;
	screen_device &m_screen;
	std::unique_ptr<bitmap_rgb32> m_framebuffer;
	std::unique_ptr<bitmap_rgb32> m_backbuffer;
	std::unique_ptr<bitmap_rgb32> m_overlay;
	std::unique_ptr<bitmap_ind32> m_zbuffer;
	std::unique_ptr<bitmap_ind32> m_stencil;

	static constexpr int WIDTH = 512;
	static constexpr int HEIGHT = 400;
	static constexpr int BAND_HEIGHT = 16;
	static constexpr int MAX_VERTICES = 256;            // a command has 8 bits for their number
	static constexpr size_t EARLY_TRIANGLES = 128;      // see draw_early

	struct triangle_t
	{
		std::array<uint32_t, 3> vertex;     // from top to bottom
		uint32_t state;
		int32_t top, bottom;                // the lines that it is on
		bool textured;
	};

	struct batch_t
	{
		std::vector<vertex_t> vertices;
		std::vector<triangle_t> triangles;
		std::vector<cobra_polydata> states;
	};

	static int32_t round_coordinate(float value);
	void add_triangles(const vertex_t *vert, int count, const cobra_polydata &state, bool textured);
	void add_line(const vertex_t &start, const vertex_t &end, const cobra_polydata &state, bool textured);
	void draw();
	void draw_early();
	void wait();
	void wait_for_threads()
	{
		// this can return when only some of the threads have finished
		while (!osd_work_queue_wait(m_queue, osd_ticks_per_second()))
		{
		}
	}
	static void *draw_bands(void *param, int threadid);
	void draw_band(const batch_t &batch, int32_t top, int32_t bottom);
	void draw_triangle(const batch_t &batch, const triangle_t &triangle, int32_t top, int32_t bottom);

	std::unique_ptr<uint32_t[]> m_texture_ram;
	std::unique_ptr<uint32_t[]> m_saved_pictures;       // for save states, as threads can be drawing when one is loaded

	std::unique_ptr<uint32_t[]> m_gfx_gram;
	std::unique_ptr<uint32_t[]> m_gfx_regmask;

	uint32_t m_gfx_register_select = 0;
	std::unique_ptr<uint64_t[]> m_gfx_register;
	uint64_t m_gfx_display = 0;     // the last value written to the buffer flip register

	uint32_t m_texram_ptr = 0;

	osd_work_queue *m_queue;
	std::array<batch_t, 2> m_batches;       // one is collected while the other is drawn
	unsigned m_collecting = 0;
	const batch_t *m_drawing = nullptr;
	std::atomic<int32_t> m_next_line = 0;   // where the next band to draw starts

	enum
	{
		BUFFER_BACK     = 1,
		BUFFER_FRONT    = 2,
		BUFFER_OVERLAY  = 4
	};

	enum
	{
		RE_STATUS_IDLE              = 0,
		RE_STATUS_COMMAND           = 1
	};

	enum
	{
		POLY_Z      = 0,
		POLY_R      = 1,
		POLY_G      = 2,
		POLY_B      = 3,
		POLY_A      = 4,
		POLY_U      = 5,
		POLY_V      = 6,
		POLY_W      = 7
	};
};


/* FIFO class */
class cobra_fifo
{
public:
	enum EventType
	{
		EVENT_EMPTY,
		EVENT_HALF_FULL,
		EVENT_FULL
	};

	typedef delegate<void (EventType)> event_delegate;

	cobra_fifo(running_machine &machine, int capacity, const char *name, bool verbose, event_delegate event_callback)
	{
		m_data = make_unique_clear<uint64_t[]>(capacity);

		m_name = name;
		m_size = capacity;
		m_wpos = 0;
		m_rpos = 0;
		m_num = 0;

		m_verbose = verbose;

		m_event_callback = event_callback;
	}

	void push(const device_t *cpu, uint64_t data);
	bool pop(const device_t *cpu, uint64_t *result);
	bool pop(const device_t *cpu, float *result);
	int current_num();
	int space_left();
	// "more" is what the other side has written, but can't be seen here yet
	bool is_empty(int more = 0) const { return (m_num + more) == 0; }
	bool is_half_full(int more = 0) const { return (m_num + more) > (m_size / 2); }
	bool is_full(int more = 0) const { return (m_num + more) >= m_size; }
	void flush();
	void clear() { m_num = m_rpos = m_wpos = 0; }       // empties it without an event
	uint64_t peek() const { return m_num ? m_data[m_rpos] : 0; }   // the next value, left in place

	void register_save(device_t &owner, int index)
	{
		owner.save_pointer(NAME(m_data), m_size, index);
		owner.save_item(NAME(m_wpos), index);
		owner.save_item(NAME(m_rpos), index);
		owner.save_item(NAME(m_num), index);
	}

private:
	int m_size;
	int m_wpos;
	int m_rpos;
	int m_num;
	bool m_verbose;
	const char *m_name;
	std::unique_ptr<uint64_t[]> m_data;
	event_delegate m_event_callback;
};

/* Cobra driver class */

class cobra_state : public driver_device
{
public:
	cobra_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_subcpu(*this, "subcpu"),
		m_gfxcpu(*this, "gfxcpu"),
		m_gfx_pagetable(*this, "pagetable"),
		m_k001604(*this, "k001604"),
		m_ata(*this, "ata"),
		m_screen(*this, "screen"),
		m_palette(*this, "palette"),
		m_legacy_pci(*this, "pcibus"),
		m_jvs_host(*this, "jvs_host"),
		m_dasp(*this, "dasp"),
		m_main_ram(*this, "main_ram"),
		m_sub_ram(*this, "sub_ram"),
		m_main_ram1(*this, "main_ram_1"),
		m_gfx_ram0(*this, "gfx_main_ram_0"),
		m_gfx_ram1(*this, "gfx_main_ram_1"),
		m_adc(*this, "adc1038"),
		m_mailbox_timeout(nullptr),
		m_mailbox_posted(false)
	{
	}

	required_device<ppc_device> m_maincpu;
	required_device<ppc4xx_device> m_subcpu;
	required_device<ppc_device> m_gfxcpu;
	required_shared_ptr<uint64_t> m_gfx_pagetable;
	required_device<k001604_device> m_k001604;
	required_device<ata_interface_device> m_ata;
	required_device<screen_device> m_screen;
	required_device<palette_device> m_palette;
	required_device<pci_bus_legacy_device> m_legacy_pci;
	required_device<konppc_jvs_host_device> m_jvs_host;
	required_device<tms57002_device> m_dasp;
	required_shared_ptr<uint64_t> m_main_ram;
	required_shared_ptr<uint32_t> m_sub_ram;
	required_shared_ptr<uint64_t> m_main_ram1;
	required_shared_ptr<uint64_t> m_gfx_ram0;
	required_shared_ptr<uint64_t> m_gfx_ram1;
	required_device<adc1038_device> m_adc;

	uint64_t main_comram_r(offs_t offset, uint64_t mem_mask = ~0);
	void main_comram_w(offs_t offset, uint64_t data, uint64_t mem_mask = ~0);
	uint64_t main_fifo_r(offs_t offset, uint64_t mem_mask = ~0);
	void main_fifo_w(offs_t offset, uint64_t data, uint64_t mem_mask = ~0);
	void main_cpu_dc_store(offs_t offset, uint32_t data);
	TIMER_CALLBACK_MEMBER(mailbox_release);

	uint32_t sub_comram_r(offs_t offset);
	void sub_comram_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint8_t sub_unk7e_r(offs_t offset);
	void sub_debug_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t sub_dasp_r(offs_t offset, uint32_t mem_mask = ~0);
	void sub_dasp_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t sub_config_r(offs_t offset, uint32_t mem_mask = ~0);
	void sub_config_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t sub_mainbd_r(offs_t offset, uint32_t mem_mask = ~0);
	void sub_mainbd_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t sub_psac2_r();
	uint16_t sub_lan_r(offs_t offset);
	void sub_sound_dma_w(offs_t offset, uint32_t data);
	uint8_t dasp_pcm_r();
	void sub_volume_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);

	void gfx_fifo0_w(offs_t offset, uint64_t data, uint64_t mem_mask = ~0);
	void gfx_fifo1_w(offs_t offset, uint64_t data, uint64_t mem_mask = ~0);
	void gfx_fifo2_w(offs_t offset, uint64_t data, uint64_t mem_mask = ~0);
	void gfx_debug_state_w(offs_t offset, uint64_t data, uint64_t mem_mask = ~0);
	uint64_t gfx_unk1_r(offs_t offset, uint64_t mem_mask = ~0);
	void gfx_unk1_w(offs_t offset, uint64_t data, uint64_t mem_mask = ~0);
	uint64_t gfx_fifo_r(offs_t offset, uint64_t mem_mask = ~0);
	void gfx_buf_w(uint64_t data);
	void gfx_cpu_dc_store(offs_t offset, uint32_t data);

	void sub_jvs_w(uint8_t data);

	void ide_interrupt(int state);

	std::unique_ptr<cobra_renderer> m_renderer;

	std::unique_ptr<cobra_fifo> m_gfxfifo_in;
	std::unique_ptr<cobra_fifo> m_gfxfifo_out;
	std::unique_ptr<cobra_fifo> m_m2sfifo;
	std::unique_ptr<cobra_fifo> m_s2mfifo;

	// The main CPU runs ahead of the sub CPU, which must not get a message before it was sent: its answer would
	// be there before the main CPU is ready for it.  Fighting Wu-Shu's sound memory check waited forever.
	int m_m2s_on_the_way = 0;
	TIMER_CALLBACK_MEMBER(m2sfifo_push);

	void gfxfifo_in_event_callback(cobra_fifo::EventType event);
	void gfxfifo_out_event_callback(cobra_fifo::EventType event);
	void m2sfifo_event_callback(cobra_fifo::EventType event);
	void s2mfifo_event_callback(cobra_fifo::EventType event);

	enum
	{
		MAIN_INT_M2S = 0x01,
		MAIN_INT_S2M = 0x02,
		MAIN_INT_GFX = 0x04,
		MAIN_INT_FRAME = 0x08
	};

	uint8_t m_m2s_int_enable = 0;
	uint8_t m_frame_int_enable = 0;
	uint8_t m_s2m_int_enable = 0;
	uint8_t m_gfx_int_enable = 0;

	uint8_t m_m2s_int_mode = 0;
	uint8_t m_s2m_int_mode = 0;

	uint8_t m_main_int_active = 0;
	bool m_main_irq = false;
	void update_main_irq();

	// The BIOS handshakes between the main and GFX CPUs through one word near the top of GFX RAM bank 1
	static constexpr offs_t MAILBOX_MAIN_ADDR = 0xc7ff7ffc;     // as the main CPU sees it
	static constexpr offs_t MAILBOX_GFX_ADDR = 0x07ff7ffc;      // as the GFX CPU sees it
	static constexpr int MAILBOX_TRIGGER = 7120;

	emu_timer *m_mailbox_timeout;
	bool m_mailbox_posted;                                      // main CPU is held until the GFX CPU reads the mailbox

	std::unique_ptr<uint32_t[]> m_comram[2];
	int m_comram_page = 0;

	int m_main_debug_state = 0;
	int m_main_debug_state_wc = 0;
	int m_sub_debug_state = 0;
	int m_sub_debug_state_wc = 0;
	int m_gfx_debug_state = 0;
	int m_gfx_debug_state_wc = 0;

	uint32_t m_sub_interrupt = 0;

	uint8_t m_gfx_request = 0;
	uint32_t m_gfx_re_command_word1 = 0;
	uint32_t m_gfx_re_command_word2 = 0;
	int m_gfx_re_word_count = 0;
	int m_gfx_re_status = 0;
	uint32_t m_gfx_unk_status = 0;

	uint64_t m_gfx_fifo_mem[256]{};
	int m_gfx_fifo_cache_addr = 0;
	int m_gfx_fifo_loopback = 0;
	int m_gfx_unknown_v1 = 0;
	bool m_gfx_swap_pending = false;

	bool m_has_psac = false;

	// Stereo samples on their way from the sub CPU's DMA channel 0 to the DSP.  The real FIFO must be
	// smaller: the DSP's self-test relies on a transfer of 15 samples getting stuck in it after an error.
	static constexpr unsigned PCM_FIFO_SIZE = 16;
	uint32_t m_pcm_fifo[PCM_FIFO_SIZE]{};
	uint8_t m_pcm_fifo_pos = 0;
	uint8_t m_pcm_fifo_count = 0;

	// electronic volume controls for outputs 0-1 and 2-3 of the DSP
	uint8_t m_volume[2]{};
	uint8_t m_volume_control[2]{};
	uint8_t m_pcm_fifo_byte = 0;    // which byte of the first sample the DSP reads next

	void init_bujutsu();
	void init_cobra();
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;
	virtual void device_pre_save() override { m_renderer->pre_save(); }
	virtual void device_post_load() override { m_renderer->post_load(); }
	uint32_t screen_update_cobra(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	INTERRUPT_GEN_MEMBER(cobra_vblank);
	void cobra_video_exit();
	int decode_debug_state_value(int v);
	void cobra(machine_config &config);
	void bujutsu(machine_config &config);
	void cobra_gfx_map(address_map &map) ATTR_COLD;
	void cobra_main_map(address_map &map) ATTR_COLD;
	void cobra_sub_map(address_map &map) ATTR_COLD;

	void rf5c400_map(address_map &map) ATTR_COLD;
	void dasp_map(address_map &map) ATTR_COLD;

	uint32_t mpc106_pci_r(int function, int reg, uint32_t mem_mask);
	void mpc106_pci_w(int function, int reg, uint32_t data, uint32_t mem_mask);

	uint32_t m_mpc106_regs[256/4]{};
};

class racjamdx_state : public cobra_state
{
public:
	racjamdx_state(const machine_config &mconfig, device_type type, const char *tag)
		: cobra_state(mconfig, type, tag),
		m_analog(*this, "ANALOG%u", 0U),
		m_lan_in(*this, "LAN"),
		m_lever(*this, "LEVER"),
		m_sub_in(*this, "SUB_IN"),
		m_m48t58(*this, "m48t58")
	{
	}

	void racjamdx(machine_config &config) ATTR_COLD;
	void init_racjamdx() ATTR_COLD;

	ioport_value gear_lever_r();
	DECLARE_INPUT_CHANGED_MEMBER(shift_button);
	DECLARE_INPUT_CHANGED_MEMBER(test_button);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_ioport_array<5> m_analog;
	required_ioport m_lan_in;
	required_ioport m_lever;
	required_ioport m_sub_in;
	required_device<timekeeper_device> m_m48t58;

	// where the shift buttons have put the gear lever: -1 = reverse, 0 = neutral, 1-5
	int m_gear = 0;

	// the steering wheel motor on the LAN board
	uint8_t m_wheel_motor = 0;
	bool m_wheel_test_done = false;

	int adc_input(int input);
	uint32_t sub_config_r(offs_t offset, uint32_t mem_mask = ~0);
	uint32_t sub_psac2_r();
	void sub_psac2_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);

	void racjamdx_sub_map(address_map &map) ATTR_COLD;
};

// how a value compares with a reference, for the alpha, depth and stencil tests
template <typename T>
inline bool compare(uint8_t func, T value, T reference)
{
	switch (func)
	{
		case 0: return false;
		case 1: return value < reference;
		case 2: return value <= reference;
		case 3: return value > reference;
		case 4: return value >= reference;
		case 5: return value == reference;
		case 6: return value != reference;
		default: return true;
	}
}

// what happens to a value in the stencil buffer
inline uint32_t stencil_operation(uint8_t op, uint32_t value, uint32_t reference)
{
	switch (op)
	{
		case 0x2: return 0;
		case 0x4: return reference;
		case 0x6: return std::min<uint32_t>(value + 1, 0xfff);
		case 0x8: return value ? (value - 1) : 0;
		case 0xa: return ~value & 0xfff;
		default:  return value;     // 0: keep it
	}
}

// a blend factor, 256 = 1.0
inline uint32_t blend_factor(uint8_t code, uint32_t source, uint32_t source_alpha, uint32_t dest)
{
	switch (code)
	{
		case 0x0: return 0;
		case 0x1: return 256;
		case 0x2: return source + (source >> 7);
		case 0x3: return 256 - (source + (source >> 7));
		case 0x4: return source_alpha;
		case 0x5: return 256 - source_alpha;
		case 0x6: return dest + (dest >> 7);
		case 0x7: return 256 - (dest + (dest >> 7));
		case 0x9: return 0;
		default:  return 256;       // 8: the alpha of the picture, which isn't kept
	}
}

//-------------------------------------------------
//  round_coordinate - find the first pixel whose
//  centre isn't before a coordinate
//-------------------------------------------------

inline int32_t cobra_renderer::round_coordinate(float value)
{
	// saturate, vertices can be anywhere
	if (value >= 2147483648.0f)
		return std::numeric_limits<int32_t>::max();
	float const ipart = std::floor(value);
	if (ipart < -2147483648.0f)
		return std::numeric_limits<int32_t>::min();

	return int32_t(ipart) + (((value - ipart) > 0.5f) ? 1 : 0);
}


//-------------------------------------------------
//  add_triangles - collect the triangles of a strip
//-------------------------------------------------

void cobra_renderer::add_triangles(const vertex_t *vert, int count, const cobra_polydata &state, bool textured)
{
	batch_t &batch = m_batches[m_collecting];
	uint32_t const first = batch.vertices.size();
	size_t const old_count = batch.triangles.size();

	for (int i = 2; i < count; i++)
	{
		int v1 = i - 2, v2 = i - 1, v3 = i;
		if (vert[v2].y < vert[v1].y)
			std::swap(v1, v2);
		if (vert[v3].y < vert[v2].y)
		{
			std::swap(v2, v3);
			if (vert[v2].y < vert[v1].y)
				std::swap(v1, v2);
		}

		int32_t const top = std::max<int32_t>(round_coordinate(vert[v1].y), state.top);
		int32_t const bottom = std::min<int32_t>(round_coordinate(vert[v3].y), state.bottom);
		if (top < bottom)
			batch.triangles.push_back(triangle_t{ { first + v1, first + v2, first + v3 }, uint32_t(batch.states.size()), top, bottom, textured });
	}

	if (batch.triangles.size() != old_count)
	{
		batch.vertices.insert(batch.vertices.end(), vert, vert + count);
		batch.states.push_back(state);
	}
}


//-------------------------------------------------
//  add_line - collect a line that is a pixel wide,
//  or a point if both ends are the same
//-------------------------------------------------

void cobra_renderer::add_line(const vertex_t &start, const vertex_t &end, const cobra_polydata &state, bool textured)
{
	float const dx = std::abs(end.x - start.x);
	float const dy = std::abs(end.y - start.y);
	bool const point = (dx == 0.0f) && (dy == 0.0f);

	std::array<vertex_t, 4> vert{ start, start, end, end };
	if (point || (dx > dy))
	{
		vert[0].y -= 0.5f;
		vert[1].y += 0.5f;
		vert[2].y -= 0.5f;
		vert[3].y += 0.5f;
	}
	else
	{
		vert[0].x -= 0.5f;
		vert[1].x += 0.5f;
		vert[2].x -= 0.5f;
		vert[3].x += 0.5f;
	}
	if (point)
	{
		vert[0].x -= 0.5f;
		vert[1].x -= 0.5f;
		vert[2].x += 0.5f;
		vert[3].x += 0.5f;
	}

	add_triangles(vert.data(), 4, state, textured);
}


//-------------------------------------------------
//  draw - let threads draw what has been collected
//-------------------------------------------------

void cobra_renderer::draw()
{
	// one after the other
	wait_for_threads();

	m_drawing = &m_batches[m_collecting];
	m_next_line = 0;
	osd_work_item_queue_multiple(m_queue, &cobra_renderer::draw_bands, 8, this, 0, WORK_ITEM_FLAG_AUTO_RELEASE);

	m_collecting ^= 1;
	batch_t &batch = m_batches[m_collecting];
	batch.vertices.clear();
	batch.triangles.clear();
	batch.states.clear();
}


//-------------------------------------------------
//  draw_early - if the threads have nothing to do,
//  let them draw a part of the unfinished picture
//-------------------------------------------------

inline void cobra_renderer::draw_early()
{
	if ((m_batches[m_collecting].triangles.size() >= EARLY_TRIANGLES) && (osd_work_queue_items(m_queue) == 0))
		draw();
}


//-------------------------------------------------
//  wait - draw everything there is
//-------------------------------------------------

void cobra_renderer::wait()
{
	if (!m_batches[m_collecting].triangles.empty())
		draw();
	wait_for_threads();
}


//-------------------------------------------------
//  draw_bands - what the threads do
//-------------------------------------------------

void *cobra_renderer::draw_bands(void *param, int threadid)
{
	cobra_renderer &renderer = *reinterpret_cast<cobra_renderer *>(param);
	while (true)
	{
		int32_t const top = renderer.m_next_line.fetch_add(BAND_HEIGHT, std::memory_order_relaxed);
		if (top >= HEIGHT)
			return nullptr;
		renderer.draw_band(*renderer.m_drawing, top, std::min(top + BAND_HEIGHT, HEIGHT));
	}
}


//-------------------------------------------------
//  draw_band - draw all triangles in some lines
//-------------------------------------------------

void cobra_renderer::draw_band(const batch_t &batch, int32_t top, int32_t bottom)
{
	for (const triangle_t &triangle : batch.triangles)
	{
		if ((triangle.top < bottom) && (triangle.bottom > top))
			draw_triangle(batch, triangle, std::max(triangle.top, top), std::min(triangle.bottom, bottom));
	}
}


//-------------------------------------------------
//  draw_triangle - draw some lines of a triangle
//-------------------------------------------------

void cobra_renderer::draw_triangle(const batch_t &batch, const triangle_t &triangle, int32_t top, int32_t bottom)
{
	const vertex_t &v1 = batch.vertices[triangle.vertex[0]];
	const vertex_t &v2 = batch.vertices[triangle.vertex[1]];
	const vertex_t &v3 = batch.vertices[triangle.vertex[2]];
	const cobra_polydata &state = batch.states[triangle.state];
	int const params = triangle.textured ? 8 : 5;

	// slopes of the sides
	float const dxdy_v1v2 = (v2.y == v1.y) ? 0.0f : (v2.x - v1.x) / (v2.y - v1.y);
	float const dxdy_v1v3 = (v3.y == v1.y) ? 0.0f : (v3.x - v1.x) / (v3.y - v1.y);
	float const dxdy_v2v3 = (v3.y == v2.y) ? 0.0f : (v3.x - v2.x) / (v3.y - v2.y);

	// How the parameters change across the triangle.  This only uses differences between the
	// vertices: a triangle with the same depth everywhere must keep exactly that depth, as the
	// games draw things over others at an equal distance (the sun in front of the sky).
	std::array<float, 8> dpdx, dpdy;
	float const x12 = v2.x - v1.x;
	float const y12 = v2.y - v1.y;
	float const x13 = v3.x - v1.x;
	float const y13 = v3.y - v1.y;
	float const det = (x12 * y13) - (x13 * y12);
	float const idet = (std::abs(det) < 0.00001f) ? 0.0f : (1.0f / det);
	for (int i = 0; i < params; i++)
	{
		float const p12 = v2.p[i] - v1.p[i];
		float const p13 = v3.p[i] - v1.p[i];
		dpdx[i] = ((p12 * y13) - (p13 * y12)) * idet;
		dpdy[i] = ((p13 * x12) - (p12 * x13)) * idet;
	}

	extent_t extent;
	for (int i = 0; i < params; i++)
		extent.param[i].dpdx = dpdx[i];

	for (int32_t y = top; y < bottom; y++)
	{
		float const fully = float(y) + 0.5f;
		float const side1 = v1.x + (fully - v1.y) * dxdy_v1v3;
		float side2;
		if (fully < v2.y)
			side2 = v1.x + (fully - v1.y) * dxdy_v1v2;
		else
			side2 = v2.x + (fully - v2.y) * dxdy_v2v3;

		extent.startx = round_coordinate(side1);
		extent.stopx = round_coordinate(side2);
		if (extent.startx > extent.stopx)
			std::swap(extent.startx, extent.stopx);
		extent.startx = std::max<int32_t>(extent.startx, state.left);
		extent.stopx = std::min<int32_t>(extent.stopx, state.right);
		if (extent.startx >= extent.stopx)
			continue;

		float const offsetx = float(extent.startx) + 0.5f - v1.x;
		float const offsety = fully - v1.y;
		for (int i = 0; i < params; i++)
			extent.param[i].start = v1.p[i] + (offsetx * dpdx[i]) + (offsety * dpdy[i]);

		if (triangle.textured)
			render_scan<true>(y, extent, state);
		else
			render_scan<false>(y, extent, state);
	}
}


//-------------------------------------------------
//  render_scan - draw a line of pixels
//-------------------------------------------------

template <bool Textured>
void cobra_renderer::render_scan(int32_t scanline, const extent_t &extent, const cobra_polydata &state)
{
	// everything that is constant over the line is worked out first, as
	// this takes most of the time spent on graphics
	uint32_t *const back = &m_backbuffer->pix(scanline);
	uint32_t *const front = &m_framebuffer->pix(scanline);
	uint32_t *const overlay = &m_overlay->pix(scanline);
	uint32_t *const fb = (state.buffers & BUFFER_BACK) ? back : (state.buffers & BUFFER_FRONT) ? front : overlay;
	bool const one_buffer = (state.buffers == BUFFER_BACK) || (state.buffers == BUFFER_FRONT) || (state.buffers == BUFFER_OVERLAY);
	float *const zb = reinterpret_cast<float *>(&m_zbuffer->pix(scanline));
	uint32_t *const sb = &m_stencil->pix(scanline);

	float z = extent.param[POLY_Z].start;
	float const dz = extent.param[POLY_Z].dpdx;
	float cr = extent.param[POLY_R].start;
	float const dcr = extent.param[POLY_R].dpdx;
	float cg = extent.param[POLY_G].start;
	float const dcg = extent.param[POLY_G].dpdx;
	float cb = extent.param[POLY_B].start;
	float const dcb = extent.param[POLY_B].dpdx;
	float ca = extent.param[POLY_A].start;
	float const dca = extent.param[POLY_A].dpdx;

	float u = 0.0f, v = 0.0f, w = 1.0f, du = 0.0f, dv = 0.0f, dw = 0.0f;
	if (Textured)
	{
		u = extent.param[POLY_U].start;
		v = extent.param[POLY_V].start;
		w = extent.param[POLY_W].start;
		du = extent.param[POLY_U].dpdx;
		dv = extent.param[POLY_V].dpdx;
		dw = extent.param[POLY_W].dpdx;
	}

	bool const stencil_test = state.stencil_func != 7;
	bool const stencil_write = state.stencil_write && (state.stencil_op[0] || state.stencil_op[1] || state.stencil_op[2]);
	uint32_t const stencil_ref = state.stencil_ref & state.stencil_mask;
	// a pixel that fails the tests can be skipped early if it doesn't leave anything behind
	bool const early = !stencil_write || (!state.stencil_op[0] && !state.stencil_op[1]);
	auto const stencil_update = [&state, sb] (int x, int result)
	{
		uint32_t const value = stencil_operation(state.stencil_op[result], sb[x], state.stencil_ref);
		sb[x] = (sb[x] & ~uint32_t(state.stencil_write)) | (value & state.stencil_write);
	};

	bool const alpha_test = state.alpha_func != 7;
	uint32_t const alpha_ref = state.alpha_ref * 255;
	bool const blend = !state.fog && ((state.blend_src != 1) || (state.blend_dst != 0));
	bool const alpha_blend = (state.blend_src == 4) && (state.blend_dst == 5);
	uint32_t const fog_r = state.fog_color[0] >> 7;
	uint32_t const fog_g = state.fog_color[1] >> 7;
	uint32_t const fog_b = state.fog_color[2] >> 7;

	float const width = float(1 << (state.tex_format >> 28));
	float const height = float(1 << ((state.tex_format >> 24) & 0xf));
	uint32_t const row_shift = state.tex_format >> 28;
	const uint32_t *const texram = m_texture_ram.get();
	uint32_t const tex_base = state.tex_address << 1;
	bool const is_4444 = ((state.tex_format >> 2) & 0x7) == 6;
	auto const fetch = [texram, is_4444] (uint32_t row, uint32_t column) -> uint32_t
	{
		// row is in texels: two of them in each word, the left one on top
		uint32_t const word = texram[(row + column) >> 1 & 0xfffff];
		uint32_t const texel = (column & 1) ? (word & 0xffff) : (word >> 16);
		if (is_4444)
			return ((texel & 0x000f) * 0x11000000) | (((texel & 0xf000) >> 12) * 0x110000) | (((texel & 0x0f00) >> 8) * 0x1100) | (((texel & 0x00f0) >> 4) * 0x11);

		uint32_t const rgb = ((texel & 0xf800) << 8) | ((texel & 0x07c0) << 5) | ((texel & 0x003e) << 2);
		return ((texel & 0x0001) * 0xff000000) | rgb | ((rgb >> 5) & 0x070707);
	};
	auto const wrap = [] (int coordinate, int size, uint8_t mode) -> uint32_t
	{
		switch (mode)
		{
			case 1:
				coordinate &= (2 * size) - 1;
				return (coordinate < size) ? coordinate : ((2 * size) - 1 - coordinate);
			case 2:
				return std::clamp(coordinate, 0, size - 1);
			default:
				return coordinate & (size - 1);
		}
	};
	auto const color = [] (float value) -> uint32_t { return uint32_t(std::clamp(value, 0.0f, 256.0f)); };
	int last_u = 0, last_v = 0;
	bool have_texels = false;
	uint32_t texel00 = 0, texel01 = 0, texel10 = 0, texel11 = 0;

	for (int x = extent.startx; x < extent.stopx; x++, z += dz, cr += dcr, cg += dcg, cb += dcb, ca += dca, u += du, v += dv, w += dw)
	{
		bool const stencil_pass = !stencil_test || compare<uint32_t>(state.stencil_func, sb[x] & state.stencil_mask, stencil_ref);
		bool const depth_pass = compare<float>(state.depth_func, z, zb[x]);
		if (early && !(stencil_pass && depth_pass))
			continue;

		uint32_t r = color(cr), g = color(cg), b = color(cb), a = color(ca);
		if (Textured)
		{
			float const oow = (w == 0.0f) ? 1.0f : (1.0f / w);
			uint32_t texel;
			if (state.tex_linear)
			{
				// the centre of a texel is where it isn't mixed with others
				float const tex_u = (u * oow * width) - 0.5f;
				float const tex_v = (v * oow * height) - 0.5f;
				float const floor_u = std::floor(tex_u);
				float const floor_v = std::floor(tex_v);
				int const iu = int(floor_u);
				int const iv = int(floor_v);

				// neighbouring pixels often use the same four texels
				if (!have_texels || (iu != last_u) || (iv != last_v))
				{
					uint32_t const u0 = wrap(iu, int(width), state.tex_wrap_u);
					uint32_t const u1 = wrap(iu + 1, int(width), state.tex_wrap_u);
					uint32_t const row0 = tex_base + (wrap(iv, int(height), state.tex_wrap_v) << row_shift);
					uint32_t const row1 = tex_base + (wrap(iv + 1, int(height), state.tex_wrap_v) << row_shift);
					texel00 = fetch(row0, u0);
					texel01 = fetch(row0, u1);
					texel10 = fetch(row1, u0);
					texel11 = fetch(row1, u1);
					last_u = iu;
					last_v = iv;
					have_texels = true;
				}
				texel = rgbaint_t::bilinear_filter(texel00, texel01, texel10, texel11, uint8_t((tex_u - floor_u) * 255.0f), uint8_t((tex_v - floor_v) * 255.0f));
			}
			else
			{
				uint32_t const column = wrap(int(std::floor(u * oow * width)), int(width), state.tex_wrap_u);
				uint32_t const row = wrap(int(std::floor(v * oow * height)), int(height), state.tex_wrap_v);
				texel = fetch(tex_base + (row << row_shift), column);
			}

			r = (r * ((texel >> 16) & 0xff)) >> 8;
			g = (g * ((texel >> 8) & 0xff)) >> 8;
			b = (b * (texel & 0xff)) >> 8;
			a = (a * (texel >> 24)) >> 8;
		}
		else
		{
			r = std::min<uint32_t>(r, 255);
			g = std::min<uint32_t>(g, 255);
			b = std::min<uint32_t>(b, 255);
			a = std::min<uint32_t>(a, 255);
		}

		if (alpha_test && !compare<uint32_t>(state.alpha_func, a * 0x7fff, alpha_ref))
			continue;

		if (stencil_write)
			stencil_update(x, !stencil_pass ? 0 : !depth_pass ? 1 : 2);
		if (!stencil_pass || !depth_pass)
			continue;

		if (state.depth_write)
			zb[x] = z;

		uint32_t const alpha = a + (a >> 7);    // 256 = 1.0
		if (state.fog)
		{
			r = ((r * alpha) + (fog_r * (256 - alpha))) >> 8;
			g = ((g * alpha) + (fog_g * (256 - alpha))) >> 8;
			b = ((b * alpha) + (fog_b * (256 - alpha))) >> 8;
		}
		else if (blend)
		{
			uint32_t const dr = (fb[x] >> 16) & 0xff;
			uint32_t const dg = (fb[x] >> 8) & 0xff;
			uint32_t const db = fb[x] & 0xff;
			if (alpha_blend)
			{
				r = ((r * alpha) + (dr * (256 - alpha))) >> 8;
				g = ((g * alpha) + (dg * (256 - alpha))) >> 8;
				b = ((b * alpha) + (db * (256 - alpha))) >> 8;
			}
			else
			{
				auto const mix = [&state, alpha] (uint32_t source, uint32_t dest) -> uint32_t
				{
					return std::min<uint32_t>(((source * blend_factor(state.blend_src, source, alpha, dest)) + (dest * blend_factor(state.blend_dst, source, alpha, dest))) >> 8, 255);
				};
				r = mix(r, dr);
				g = mix(g, dg);
				b = mix(b, db);
			}
		}

		uint32_t const pixel = 0xff000000 | (r << 16) | (g << 8) | b;
		if (one_buffer)
		{
			fb[x] = pixel;
		}
		else
		{
			if (state.buffers & BUFFER_BACK)
				back[x] = pixel;
			if (state.buffers & BUFFER_FRONT)
				front[x] = pixel;
			if (state.buffers & BUFFER_OVERLAY)
				overlay[x] = pixel;
		}
	}
}

void cobra_state::cobra_video_exit()
{
	m_renderer->gfx_exit();
}

void cobra_state::video_start()
{
	machine().add_notifier(MACHINE_NOTIFY_EXIT, machine_notify_delegate(&cobra_state::cobra_video_exit, this));

	m_renderer = std::make_unique<cobra_renderer>(*this, *m_screen);
	m_renderer->gfx_init();
	m_renderer->register_save(*this);
}

uint32_t cobra_state::screen_update_cobra(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	if (m_has_psac)
		m_k001604->draw_back_layer(screen, bitmap, cliprect);

	m_renderer->display(&bitmap, cliprect);

	if (m_has_psac)
		m_k001604->draw_front_layer(screen, bitmap, cliprect);
	return 0;
}




/*****************************************************************************/

int cobra_state::decode_debug_state_value(int v)
{
	switch (v)
	{
		case 0x01: return 0;
		case 0xcf: return 1;
		case 0x92: return 2;
		case 0x86: return 3;
		case 0xcc: return 4;
		case 0xa4: return 5;
		case 0xa0: return 6;
		case 0x8d: return 7;
		case 0x80: return 8;
		case 0x84: return 9;
		case 0x88: return 10;
		case 0xe0: return 11;
		case 0xb1: return 12;
		case 0xc2: return 13;
		case 0xb0: return 14;
		case 0xb8: return 15;
		default: return 0;
	}
}


void cobra_fifo::push(const device_t *cpu, uint64_t data)
{
	if (m_verbose)
	{
		printf("%s %s: push %08X%08X (%d)\n", cpu->machine().describe_context().c_str(), m_name, (uint32_t)(data >> 32), (uint32_t)(data), m_num);
	}

	if (m_num == m_size)
	{
		if (m_verbose)
		{
			int i, j;
			printf("%s %s overflow\n", cpu->machine().describe_context().c_str(), m_name);
			printf("%s dump:\n", m_name);

			for (j=0; j < 128; j+=4)
			{
				printf("    ");
				for (i=0; i < 4; i++)
				{
					uint64_t val = 0;
					pop(cpu, &val);
					printf("%08X ", (uint32_t)(val));
				}
				printf("\n");
			}
			printf("\n");
		}

		return;
	}

	m_data[m_wpos] = data;

	m_wpos++;

	if (m_wpos == m_size)
	{
		m_wpos = 0;
	}

	m_num++;

	if (m_num >= m_size)
		m_event_callback(EVENT_FULL);
	if (m_num == (m_size / 2))
		m_event_callback(EVENT_HALF_FULL);
}

bool cobra_fifo::pop(const device_t *cpu, uint64_t *result)
{
	uint64_t r;

	if (m_num == 0)
	{
		if (m_verbose)
		{
			printf("%s %s underflow\n", cpu->machine().describe_context().c_str(), m_name);
		}
		return false;
	}

	r = m_data[m_rpos];

	if (m_verbose)
	{
		printf("%s %s: pop %08X%08X (%d)\n", cpu->machine().describe_context().c_str(), m_name, (uint32_t)(r >> 32), (uint32_t)(r), m_num-1);
	}

	m_rpos++;

	if (m_rpos == m_size)
	{
		m_rpos = 0;
	}

	m_num--;

	if (m_num == 0)
		m_event_callback(EVENT_EMPTY);
	if (m_num == (m_size / 2))
		m_event_callback(EVENT_HALF_FULL);

	*result = r;

	return true;
}

bool cobra_fifo::pop(const device_t *cpu, float *result)
{
	uint64_t value = 0;
	bool status = pop(cpu, &value);
	*result = u2f((uint32_t)(value));
	return status;
}

int cobra_fifo::current_num()
{
	return m_num;
}

int cobra_fifo::space_left()
{
	return m_size - m_num;
}

void cobra_fifo::flush()
{
	m_num = 0;
	m_rpos = 0;
	m_wpos = 0;

	m_event_callback(EVENT_EMPTY);
}


/*****************************************************************************/

void cobra_state::m2sfifo_event_callback(cobra_fifo::EventType event)
{
	switch (event)
	{
		case cobra_fifo::EVENT_EMPTY:
		{
			m_subcpu->set_input_line(INPUT_LINE_IRQ0, CLEAR_LINE);

			// Give sub cpu time to see what was written, unless the main CPU is being
			// held for the mailbox.
			if (!m_mailbox_posted)
			{
				m_maincpu->spin_until_time(attotime::from_usec(1));
			}

			if (m_m2s_on_the_way == 0)
			{
				m_main_int_active |= MAIN_INT_M2S;
				update_main_irq();
			}

			break;
		}

		case cobra_fifo::EVENT_HALF_FULL:
			break;

		case cobra_fifo::EVENT_FULL:
			break;
	}
}

void cobra_state::s2mfifo_event_callback(cobra_fifo::EventType event)
{
	switch (event)
	{
		case cobra_fifo::EVENT_EMPTY:
			m_main_int_active &= ~MAIN_INT_S2M;
			update_main_irq();
			break;

		case cobra_fifo::EVENT_HALF_FULL:
			break;

		case cobra_fifo::EVENT_FULL:
			break;
	}
}

void cobra_state::gfxfifo_in_event_callback(cobra_fifo::EventType event)
{
}

void cobra_state::gfxfifo_out_event_callback(cobra_fifo::EventType event)
{
}

/*****************************************************************************/
// Main board (PPC603)

// MPC106 mem settings:
// Bank 0: start 0x00, end 0x7f
// Bank 1: start 0x81, end 0x81
// Bank 2: start 0x82, end 0x82
// Bank 3: start 0x83, end 0x83
// Bank 4: start 0x84, end 0x84
// Bank 5: start 0x85, end 0x85
// Bank 6: start 0x86, end 0x86
// Bank 7: start 0x87, end 0x87

// IBAT0 U: 0xfff00003 L: 0xfff00001    (0xfff00000, 128K)
// IBAT1 U: 0x0000007f L: 0x00000001    (0x00000000, 4MB)
// IBAT2 U: 0x0040007f L: 0x07c00001    (0x07c00000, 4MB)
// IBAT3 U: 0x00000000 L: 0x00000001    unused
// DBAT0 U: 0xfff0001f L: 0xfff0002a    (0xfff00000, 1MB)
// DBAT1 U: 0x0000007f L: 0x00000002    (0x00000000, 4MB)
// DBAT2 U: 0x0040007f L: 0x07c00002    (0x07c00000, 4MB)
// DBAT3 U: 0xc0000fff L: 0xc0000002    (0xc0000000, 128MB)

// RPA: 0x8010C000

// Interrupts (0xFFFF0003):
// 0x01: M2S FIFO
// 0x02: S2M FIFO
// 0x04: Vblank?

uint32_t cobra_state::mpc106_pci_r(int function, int reg, uint32_t mem_mask)
{
	//printf("MPC106: PCI read %d, %02X, %08X\n", function, reg, mem_mask);

	switch (reg)
	{
	}

	return m_mpc106_regs[reg/4];
}

void cobra_state::mpc106_pci_w(int function, int reg, uint32_t data, uint32_t mem_mask)
{
	//printf("MPC106: PCI write %d, %02X, %08X, %08X\n", function, reg, data, mem_mask);
	COMBINE_DATA(&m_mpc106_regs[reg/4]);
}

uint64_t cobra_state::main_fifo_r(offs_t offset, uint64_t mem_mask)
{
	uint64_t r = 0;

	if (ACCESSING_BITS_56_63)
	{
		// Register 0xffff0000:
		// Main-to-Sub FIFO status register
		// Sub-to-Main FIFO status register
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		//               x      M2S FIFO full flag
		//             x        M2S FIFO empty flag
		//           x          M2S FIFO half-full flag
		//       x              S2M FIFO full flag
		//     x                S2M FIFO empty flag
		//   x                  S2M FIFO half-full flag
		// x                    Comram page

		int value = 0x00;
		value |= m_m2sfifo->is_full(m_m2s_on_the_way) ? 0x00 : 0x01;
		value |= m_m2sfifo->is_empty(m_m2s_on_the_way) ? 0x00 : 0x02;
		value |= m_m2sfifo->is_half_full(m_m2s_on_the_way) ? 0x00 : 0x04;

		value |= m_s2mfifo->is_full() ? 0x00 : 0x10;
		value |= m_s2mfifo->is_empty() ? 0x00 : 0x20;
		value |= m_s2mfifo->is_half_full() ? 0x00 : 0x40;

		value |= m_comram_page ? 0x80 : 0x00;

		r |= (uint64_t)(value) << 56;
	}
	if (ACCESSING_BITS_48_55)
	{
		// Register 0xffff0001:
		// Sub board FIFO unknown register
	}
	if (ACCESSING_BITS_40_47)
	{
		// Register 0xffff0002:
		// Sub-to-Main FIFO read data

		uint64_t value = 0;
		if (machine().side_effects_disabled())
			value = m_s2mfifo->peek();
		else
			m_s2mfifo->pop(m_maincpu.target(), &value);

		r |= (uint64_t)(value & 0xff) << 40;
	}
	if (ACCESSING_BITS_32_39)
	{
		// Register 0xffff0003:
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		//               x   Frame interrupt active (enabled and
		//                   acknowledged by 0xffff0007 bit 7)
		//             x     S2M FIFO interrupt active
		//           x       Request from the graphics board active
		//                   (acknowledged by 0xffff0004 bit 7)
		//         x         M2S FIFO interrupt active

		int value = 0;

		value |= (m_main_int_active & MAIN_INT_FRAME) ? 0x00 : 0x01;
		value |= (m_main_int_active & MAIN_INT_S2M) ? 0x00 : 0x02;
		value |= (m_main_int_active & MAIN_INT_M2S) ? 0x00 : 0x08;
		value |= (m_main_int_active & MAIN_INT_GFX) ? 0x00 : 0x04;

		r |= (uint64_t)(value) << 32;
	}

	return r;
}

void cobra_state::main_fifo_w(offs_t offset, uint64_t data, uint64_t mem_mask)
{
	if (ACCESSING_BITS_40_47)
	{
		// Register 0xffff0002:
		// Main-to-Sub FIFO write data

		m_m2s_on_the_way++;
		machine().scheduler().synchronize(timer_expired_delegate(FUNC(cobra_state::m2sfifo_push), this), (uint8_t)(data >> 40));

		if (!m_m2s_int_mode)
			m_main_int_active &= ~MAIN_INT_M2S;
		update_main_irq();
	}
	if (ACCESSING_BITS_32_39)
	{
		// Register 0xffff0003:
		// Main-to-Sub FIFO unknown
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		//         x            M2S interrupt mode (0 = empty, 1 = half full)
		// x                    Comram page

		m_m2s_int_mode = ((data >> 32) & 0x8) ? 1 : 0;

		if (m_m2s_int_mode)
		{
			if (!m_m2sfifo->is_half_full(m_m2s_on_the_way))
			{
				m_main_int_active |= MAIN_INT_M2S;
			}
			else
			{
				m_main_int_active &= ~MAIN_INT_M2S;
			}
		}
		else
		{
			if (m_m2sfifo->is_empty(m_m2s_on_the_way))
			{
				m_main_int_active |= MAIN_INT_M2S;
			}
			else
			{
				m_main_int_active &= ~MAIN_INT_M2S;
			}
		}

		update_main_irq();

		m_comram_page = ((data >> 32) & 0x80) ? 1 : 0;
	}
	if (ACCESSING_BITS_24_31)
	{
		// Register 0xffff0004:
		// Interrupt enable for requests from the graphics board,
		// acknowledged by clearing it
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		// x                    Enable

		m_gfx_int_enable = (uint8_t)(data >> 24);

		if ((m_gfx_int_enable & 0x80) == 0)
			m_main_int_active &= ~MAIN_INT_GFX;
		update_main_irq();
	}
	if (ACCESSING_BITS_16_23)
	{
		// Register 0xffff0005:
		// Interrupt enable for S2MFIFO
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		// x                    ?

		m_s2m_int_enable = (uint8_t)(data >> 16);

		if ((m_s2m_int_enable & 0x80) == 0)
			m_main_int_active &= ~MAIN_INT_S2M;
		update_main_irq();
	}
	if (ACCESSING_BITS_8_15)
	{
		// Register 0xffff0006:
		// Interrupt enable for M2SFIFO
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		// x                    ?

		m_m2s_int_enable = (uint8_t)(data >> 8);

		if ((m_m2s_int_enable & 0x80) == 0)
			m_main_int_active &= ~MAIN_INT_M2S;
		update_main_irq();
	}
	if (ACCESSING_BITS_0_7)
	{
		// Register 0xffff0007:
		// Interrupt enable for the frame interrupt, acknowledged by
		// clearing it
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		// x                    ?

		m_frame_int_enable = (uint8_t)(data);

		if ((m_frame_int_enable & 0x80) == 0)
			m_main_int_active &= ~MAIN_INT_FRAME;
		update_main_irq();
	}

	if (ACCESSING_BITS_56_63)
	{
		// Register 0xffff0000
		// Debug state write
		m_main_debug_state |= decode_debug_state_value((data >> 56) & 0xff) << 4;
		m_main_debug_state_wc++;
	}
	if (ACCESSING_BITS_48_55)
	{
		// Register 0xffff0001
		// Debug state write
		m_main_debug_state |= decode_debug_state_value((data >> 48) & 0xff);
		m_main_debug_state_wc++;
	}

	if (m_main_debug_state_wc >= 2)
	{
		if (m_main_debug_state != 0)
		{
			LOGMASKED(LOG_DEBUG_STATES, "MAIN: debug state %02X\n", m_main_debug_state);
		}

		if (m_main_debug_state == 0x6b)
		{
			// install HD patches for bujutsu
			if (strcmp(machine().system().name, "bujutsu") == 0)
			{
				uint32_t *main_ram = (uint32_t*)(uint64_t*)m_main_ram;
				uint32_t *sub_ram = (uint32_t*)m_sub_ram;
				uint32_t *gfx_ram = (uint32_t*)(uint64_t*)m_gfx_ram0;

				main_ram[(0x0005ac^4) / 4] = 0x60000000;        // skip IRQ fail

				sub_ram[0x568 / 4] = 0x60000000;                // skip IRQ fail

				gfx_ram[(0x38632c^4) / 4] = 0x38600000;     // skip check_one_scene() (see "GFX test scenes")
			}
			// racjamdx
			else if (strcmp(machine().system().name, "racjamdx") == 0)
			{
				uint32_t *sub_ram = (uint32_t*)m_sub_ram;
				uint32_t *gfx_ram = (uint32_t*)(uint64_t*)m_gfx_ram0;

				sub_ram[0x838c / 4] = 0x48000008;           // ignore checksum of RF5C400 address 0 to 0x27bff (undumped ROM? Nothing is played from it)
				sub_ram[0x23f4 / 4] = 0x4800001c;           // skip "Lanc Fpga2 Initialize error"

				// HACK: let the external interrupt dispatcher return without
				// an error when it finds no source (it is fatal otherwise).
				// FIXME: an input line the sub board clears itself (reading
				// the vblank status, emptying the main-to-sub FIFO) is only
				// cleared at the next synchronisation, so the CPU can still
				// take that interrupt
				if (m_sub_ram[0x2090 / 4] == 0x3860ffff)
				{
					m_sub_ram[0x2090 / 4] = 0x38600000;     // li r3,0
					m_subcpu->ppcdrc_discard_code();
				}

				// ignore the results of check_one_scene() in drawcheck() (see "GFX test scenes").  The scenes are
				// drawn, as the time they take matters: meanwhile, the sub board loads the sound samples from the
				// disk.  Without them, the main board asks for its files too early.  All requests go through a queue
				// with 32 places, which only starts from the first one again when it is empty.  With both boards
				// asking in turn, it never is, and the queue runs past its end.
				gfx_ram[(0x38635c^4) / 4] = 0x60000000;
			}
		}

		m_main_debug_state = 0;
		m_main_debug_state_wc = 0;
	}
}

TIMER_CALLBACK_MEMBER(cobra_state::m2sfifo_push)
{
	m_m2s_on_the_way--;
	m_m2sfifo->push(m_maincpu.target(), param);

	m_subcpu->set_input_line(INPUT_LINE_IRQ0, ASSERT_LINE);

	// EXISR needs to update for the *next* instruction during FIFO tests
	m_subcpu->set_state_int(PPC_EXISR, m_subcpu->state_int(PPC_EXISR) | 0x10);
}

uint64_t cobra_state::main_comram_r(offs_t offset, uint64_t mem_mask)
{
	uint64_t r = 0;
	int page = m_comram_page;

	if (ACCESSING_BITS_32_63)
	{
		r |= (uint64_t)(m_comram[page][(offset << 1) + 0]) << 32;
	}
	if (ACCESSING_BITS_0_31)
	{
		r |= (uint64_t)(m_comram[page][(offset << 1) + 1]);
	}

	return r;
}

void cobra_state::main_comram_w(offs_t offset, uint64_t data, uint64_t mem_mask)
{
	int page = m_comram_page;

	uint32_t w1 = m_comram[page][(offset << 1) + 0];
	uint32_t w2 = m_comram[page][(offset << 1) + 1];
	uint32_t d1 = (uint32_t)(data >> 32);
	uint32_t d2 = (uint32_t)(data);
	uint32_t m1 = (uint32_t)(mem_mask >> 32);
	uint32_t m2 = (uint32_t)(mem_mask);

	m_comram[page][(offset << 1) + 0] = (w1 & ~m1) | (d1 & m1);
	m_comram[page][(offset << 1) + 1] = (w2 & ~m2) | (d2 & m2);
}

void cobra_state::main_cpu_dc_store(offs_t offset, uint32_t data)
{
	// The main CPU caches GFX RAM write-back, so the BIOS flushes each value it posts in the mailbox
	// with dcbst.  It then assumes the GFX CPU sees that value before the next one replaces it, which
	// can be well under 100 usec later, while the GFX CPU only polls between redraws of its progress
	// display.  Hold the main CPU until the GFX CPU has read the mailbox, with a timeout in case it
	// isn't polling.
	if ((offset & ~0x1f) == (MAILBOX_MAIN_ADDR & ~0x1f))
	{
		m_mailbox_posted = true;
		m_mailbox_timeout->adjust(attotime::from_msec(1));
		m_maincpu->spin_until_trigger(MAILBOX_TRIGGER);
	}
}

TIMER_CALLBACK_MEMBER(cobra_state::mailbox_release)
{
	m_mailbox_posted = false;
	m_mailbox_timeout->adjust(attotime::never);
	machine().scheduler().trigger(MAILBOX_TRIGGER);
}

void cobra_state::cobra_main_map(address_map &map)
{
	map(0x00000000, 0x003fffff).ram().share("main_ram");
	map(0x07c00000, 0x07ffffff).ram().share("main_ram_1");
	map(0x80000cf8, 0x80000cff).rw(m_legacy_pci, FUNC(pci_bus_legacy_device::read_64be), FUNC(pci_bus_legacy_device::write_64be));
	map(0xc0000000, 0xc03fffff).ram().share("gfx_main_ram_0");              // GFX board main ram, bank 0
	map(0xc7c00000, 0xc7ffffff).ram().share("gfx_main_ram_1");              // GFX board main ram, bank 1
	map(0xfff00000, 0xfff7ffff).rom().region("user1", 0);                   /* Boot ROM */
	map(0xfff80000, 0xfffbffff).rw(FUNC(cobra_state::main_comram_r), FUNC(cobra_state::main_comram_w));
	map(0xffff0000, 0xffff0007).rw(FUNC(cobra_state::main_fifo_r), FUNC(cobra_state::main_fifo_w));
}


/*****************************************************************************/
// Sub board (PPC403)

// Interrupts:

// Serial Transmit      JVS
// DMA0:                Music, to the TMS57002
// DMA2:                SCSI?
// DMA3:                JVS
// External IRQ0        M2SFIFO
// External IRQ1        S2MFIFO (mostly dummy, only disables the interrupt)
// External IRQ2        SCSI Interrupt?

uint32_t cobra_state::sub_dasp_r(offs_t offset, uint32_t mem_mask)
{
	uint32_t r = 0;

	if (ACCESSING_BITS_24_31)
	{
		// Register 0x7E180000
		// DSP data read
		if (!machine().side_effects_disabled())
			r |= m_dasp->data_r() << 24;
	}
	if (ACCESSING_BITS_16_23)
	{
		// Register 0x7E180001
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		//               x    No coefficients waiting to be updated
		// The games don't look at the others

		if (!machine().side_effects_disabled())
			r |= (m_dasp->empty_r() ? 0x01 : 0x00) << 16;
	}

	return r;
}

void cobra_state::sub_dasp_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	if (ACCESSING_BITS_16_23)
	{
		// Register 0x7E180001
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		//               x    Chip select (active low)
		//             x      Program load (active low)
		//           x        Coefficient load (active low)
		//     x              ? (always set)
		//   x                Read data
		// x                  Reset (active low)

		m_dasp->pload_w(BIT(data, 16 + 1));
		m_dasp->cload_w(BIT(data, 16 + 2));
		m_dasp->set_input_line(INPUT_LINE_RESET, BIT(data, 16 + 7) ? CLEAR_LINE : ASSERT_LINE);
		if (!BIT(data, 16 + 7))
			m_pcm_fifo_byte = 0;
	}
	if (ACCESSING_BITS_24_31)
	{
		// Register 0x7E180000
		// DSP data write
		m_dasp->data_w(data >> 24);
	}
}

uint32_t cobra_state::sub_mainbd_r(offs_t offset, uint32_t mem_mask)
{
	uint32_t r = 0;

	if (ACCESSING_BITS_24_31)
	{
		// Register 0x7E380000
		// M2S FIFO read

		uint64_t value = 0;
		if (machine().side_effects_disabled())
			value = m_m2sfifo->peek();
		else
			m_m2sfifo->pop(m_subcpu.target(), &value);

		r |= (value & 0xff) << 24;
	}
	if (ACCESSING_BITS_16_23)
	{
		// Register 0x7E380001
		// Main-to-sub FIFO status register
		// Sub-to-main FIFO status register
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		//               x    S2M FIFO full flag
		//             x      S2M FIFO empty flag
		//           x        S2M FIFO half-full flag
		//       x            M2S FIFO full flag
		//     x              M2S FIFO empty flag
		//   x                M2S FIFO half-full flag
		// x                  Comram page

		uint32_t value = 0x00;
		value |= m_s2mfifo->is_full() ? 0x00 : 0x01;
		value |= m_s2mfifo->is_empty() ? 0x00 : 0x02;
		value |= m_s2mfifo->is_half_full() ? 0x00 : 0x04;

		value |= m_m2sfifo->is_full() ? 0x00 : 0x10;
		value |= m_m2sfifo->is_empty() ? 0x00 : 0x20;
		value |= m_m2sfifo->is_half_full() ? 0x00 : 0x40;

		value |= m_comram_page ? 0x80 : 0x00;

		r |= (value) << 16;
	}

	return r;
}

void cobra_state::sub_mainbd_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	if (ACCESSING_BITS_24_31)
	{
		// Register 0x7E380000
		// Sub-to-Main FIFO data

		m_s2mfifo->push(m_subcpu.target(), (uint8_t)(data >> 24));

		m_main_int_active |= MAIN_INT_S2M;
		update_main_irq();
	}
	if (ACCESSING_BITS_16_23)
	{
		// Register 0x7E380001
		//
		// 7 6 5 4 3 2 1 0
		//----------------
		//               x    S2M interrupt mode (0 = empty, 1 = half full)

		m_s2m_int_mode = (data & 0x10000) ? 1 : 0;

		if (m_s2m_int_mode)
		{
			if (!m_s2mfifo->is_half_full())
			{
				m_subcpu->set_state_int(PPC_EXISR, m_subcpu->state_int(PPC_EXISR) | 0x08);
			}
			else
			{
				m_subcpu->set_state_int(PPC_EXISR, m_subcpu->state_int(PPC_EXISR) & ~0x08);
			}
		}
		else
		{
			if (m_s2mfifo->is_empty())
			{
				m_subcpu->set_state_int(PPC_EXISR, m_subcpu->state_int(PPC_EXISR) | 0x08);
			}
			else
			{
				m_subcpu->set_state_int(PPC_EXISR, m_subcpu->state_int(PPC_EXISR) & ~0x08);
			}
		}
	}
}

uint8_t cobra_state::sub_unk7e_r(offs_t offset)
{
	uint8_t r = 0;

	if (offset == 3)
	{
		r |= !m_jvs_host->sense();
	}

	return ~r;
}

void cobra_state::sub_debug_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	if (ACCESSING_BITS_24_31)
	{
		m_sub_debug_state |= decode_debug_state_value((data >> 24) & 0xff) << 4;
		m_sub_debug_state_wc++;
	}
	if (ACCESSING_BITS_16_23)
	{
		m_sub_debug_state |= decode_debug_state_value((data >> 16) & 0xff);
		m_sub_debug_state_wc++;
	}

	if (m_sub_debug_state_wc >= 2)
	{
		if (m_sub_debug_state != 0)
		{
			LOGMASKED(LOG_DEBUG_STATES, "SUB: debug state %02X\n", m_sub_debug_state);
		}

		m_sub_debug_state = 0;
		m_sub_debug_state_wc = 0;
	}
}

uint32_t cobra_state::sub_config_r(offs_t offset, uint32_t mem_mask)
{
	uint32_t r = 0;

	if (ACCESSING_BITS_8_15)
	{
		r |= (0x2) << 8;        // if bit 0x2 is zero, maskrom boot
	}
	if (ACCESSING_BITS_0_7)
	{
		// bit 7: IDE, bit 5: vblank (acknowledged by the read), bit 1: ADC
		// busy (SARS), bit 0: ADC data out
		r |= (m_sub_interrupt & ~0x03) | m_adc->do_read() | (m_adc->sars_read() << 1);
		if (!machine().side_effects_disabled() && !(m_sub_interrupt & 0x20))
		{
			m_sub_interrupt |= 0x20;
			m_subcpu->set_input_line(PPC_IRQ_LINE_4, CLEAR_LINE);
		}
	}

	return r;
}

void cobra_state::sub_config_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	if (ACCESSING_BITS_8_15)
	{
		// ADC1038: bit 7 DI, bit 2 CLK
		m_adc->di_write(BIT(data, 8 + 7));
		m_adc->clk_write(BIT(data, 8 + 2));
	}
}

uint32_t racjamdx_state::sub_config_r(offs_t offset, uint32_t mem_mask)
{
	uint32_t r = cobra_state::sub_config_r(offset, mem_mask);

	if (ACCESSING_BITS_24_31)
	{
		// switches, active low
		r |= (m_sub_in->read() & 0xff) << 24;
	}

	return r;
}

INPUT_CHANGED_MEMBER(racjamdx_state::shift_button)
{
	if (newval)
		m_gear = std::clamp(m_gear + int(param), -1, 5);
}

INPUT_CHANGED_MEMBER(racjamdx_state::test_button)
{
	// the lever moves the cursor in the test menu: take it out of gear
	m_gear = 0;
}

ioport_value racjamdx_state::gear_lever_r()
{
	// bit 0: left, 1: right, 2: up, 3: down
	static constexpr uint8_t positions[7] = { 0x0a, 0x00, 0x05, 0x09, 0x04, 0x08, 0x06 };

	uint8_t const controls = m_lever->read();
	uint8_t const lever = (controls & 0x0f) | (BIT(controls, 6, 2) << 2);
	return lever ? lever : positions[m_gear + 1];
}

int racjamdx_state::adc_input(int input)
{
	if (input >= 5)
		return 0;
	int value = m_analog[input]->read() & 0x3ff;
	if ((input == 0) && !m_wheel_test_done && (std::abs(value - 0x200) < 0x20))
	{
		// nobody holds the wheel: the motor turns it (the game checks at
		// startup that it moves left then right)
		// HACK: the wheel follows the motor only until the end of that
		// test, which the hardware doesn't know of; the player holds the
		// wheel after it.
		// FIXME: model the wheel following the motor throughout
		int const torque = (m_wheel_motor & 0x0f) * 0x22;
		value = std::clamp<int>(value + ((m_wheel_motor & 0x10) ? torque : -torque), 0, 0x3ff);
	}
	return value;
}

uint32_t cobra_state::sub_comram_r(offs_t offset)
{
	int page = m_comram_page ^ 1;

	return m_comram[page][offset];
}

void cobra_state::sub_comram_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	int page = m_comram_page ^ 1;

	COMBINE_DATA(m_comram[page].get() + offset);
}

uint32_t cobra_state::sub_psac2_r()
{
	// bits 4-6 follow the video timing (the boot ROM measures the time
	// between their edges)
	return m_screen->vblank() ? 0x70 : 0x00;
}

uint32_t racjamdx_state::sub_psac2_r()
{
	// the LAN board's switches
	return (m_lan_in->read() & ~0x70) | cobra_state::sub_psac2_r();
}

uint16_t cobra_state::sub_lan_r(offs_t offset)
{
	// the LAN controller (unemulated): the 2-bit status of each node, four
	// nodes in the high byte of 0x0c and 0x0e, reads 1 (no node); 0 would
	// be a packet received from it
	if ((offset == 0x0c / 2) || (offset == 0x0e / 2))
		return 0x5500;
	return 0;
}

void racjamdx_state::sub_psac2_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	// the steering wheel motor, bits 0-3 the torque, bit 4 the direction
	// (to the right)
	if ((offset == 0) && ACCESSING_BITS_24_31)
	{
		uint8_t const motor = data >> 24;

		// the startup test ends with full torque to the right, then off
		if ((m_wheel_motor == 0x1d) && (motor == 0x00))
			m_wheel_test_done = true;
		m_wheel_motor = motor;
	}
}

// Music comes from the hard disk: the sub CPU sends it to the DSP by DMA, through a FIFO
void cobra_state::sub_sound_dma_w(offs_t offset, uint32_t data)
{
	// let the DSP finish the silence before it
	if (m_pcm_fifo_count == 0)
		m_dasp->update_stream();

	m_pcm_fifo[(m_pcm_fifo_pos + m_pcm_fifo_count) % PCM_FIFO_SIZE] = data;
	m_pcm_fifo_count++;
	if (m_pcm_fifo_count == PCM_FIFO_SIZE)
		m_subcpu->ppc4xx_set_dma_request(0, CLEAR_LINE);
}

// The DSP has the FIFO on its external memory bus, and its BIO pin tells it whether there is something to read
uint8_t cobra_state::dasp_pcm_r()
{
	const uint8_t data = m_pcm_fifo[m_pcm_fifo_pos] >> (24 - (m_pcm_fifo_byte * 8));

	if (!machine().side_effects_disabled() && (m_pcm_fifo_count != 0))
	{
		m_pcm_fifo_byte = (m_pcm_fifo_byte + 1) & 3;
		if (m_pcm_fifo_byte == 0)
		{
			m_pcm_fifo_pos = (m_pcm_fifo_pos + 1) % PCM_FIFO_SIZE;
			m_pcm_fifo_count--;
			m_subcpu->ppc4xx_set_dma_request(0, ASSERT_LINE);
		}
	}

	return data;
}

void cobra_state::sub_volume_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	// Two volume controls with 64 steps, one in each byte
	// bit 0: enable, bit 4: clock, bit 7: 1 = down, 0 = up, bit 5: unknown (only set when bit 0 isn't)
	if (offset != 0)
		return;

	for (int i = 0; i < 2; i++)
	{
		int const shift = 24 - (i * 8);
		if (!BIT(mem_mask, shift))
			continue;

		uint8_t const control = data >> shift;
		if (BIT(control, 0) && BIT(control & ~m_volume_control[i], 4))
		{
			if (!BIT(control, 7))
				m_volume[i] = std::min(m_volume[i] + 1, 63);
			else if (m_volume[i] != 0)
				m_volume[i]--;

			// TODO: linear is a guess
			for (int output = 0; output < 2; output++)
				m_dasp->set_output_gain((i * 2) + output, m_volume[i] / 63.0f);
		}
		m_volume_control[i] = control;
	}
}

void cobra_state::sub_jvs_w(uint8_t data)
{
	bool accepted = m_jvs_host->write(data);
	if (accepted)
		m_jvs_host->read();
}

void cobra_state::cobra_sub_map(address_map &map)
{
	map(0x00000000, 0x003fffff).ram().share("sub_ram");                       // Main RAM
	map(0x70000000, 0x7003ffff).rw(FUNC(cobra_state::sub_comram_r), FUNC(cobra_state::sub_comram_w));         // Double buffered shared RAM between Main and Sub
//  map(0x78000000, 0x780000ff).noprw();                                           // SCSI controller (unused)
	map(0x78040000, 0x7804ffff).rw("rfsnd", FUNC(rf5c400_device::rf5c400_r), FUNC(rf5c400_device::rf5c400_w));
	map(0x78080000, 0x7808000f).rw(m_ata, FUNC(ata_interface_device::cs0_swap_r), FUNC(ata_interface_device::cs0_swap_w));
	map(0x780c0010, 0x780c001f).rw(m_ata, FUNC(ata_interface_device::cs1_swap_r), FUNC(ata_interface_device::cs1_swap_w));
	map(0x78200000, 0x782000ff).rw(m_k001604, FUNC(k001604_device::reg_r), FUNC(k001604_device::reg_w));              // PSAC registers
	map(0x78210000, 0x78217fff).ram().w(m_palette, FUNC(palette_device::write32)).share("palette");    // PSAC palette RAM, RRGGBBxx
	map(0x78220000, 0x7823ffff).rw(m_k001604, FUNC(k001604_device::tile_r), FUNC(k001604_device::tile_w));            // PSAC tile RAM
	map(0x78240000, 0x7827ffff).rw(m_k001604, FUNC(k001604_device::char_r), FUNC(k001604_device::char_w));            // PSAC character RAM
	map(0x78280000, 0x782800ff).r(FUNC(cobra_state::sub_lan_r)).nopw();           // LAN controller
	map(0x78300000, 0x7830000f).r(FUNC(cobra_state::sub_psac2_r)).nopw();           // PSAC
	map(0x7e000000, 0x7e000003).rw(FUNC(cobra_state::sub_unk7e_r), FUNC(cobra_state::sub_debug_w));
	map(0x7e040000, 0x7e041fff).rw("m48t58", FUNC(timekeeper_device::read), FUNC(timekeeper_device::write));    /* M48T58Y RTC/NVRAM */
	map(0x7e180000, 0x7e180003).rw(FUNC(cobra_state::sub_dasp_r), FUNC(cobra_state::sub_dasp_w));             // TMS57002
	map(0x7e200000, 0x7e200003).rw(FUNC(cobra_state::sub_config_r), FUNC(cobra_state::sub_config_w));
	map(0x7e280000, 0x7e280003).nopr().w(FUNC(cobra_state::sub_volume_w));
	map(0x7e300000, 0x7e30ffff).noprw();                                           // LANC
	map(0x7e380000, 0x7e380003).rw(FUNC(cobra_state::sub_mainbd_r), FUNC(cobra_state::sub_mainbd_w));
	map(0x7ff80000, 0x7fffffff).rom().region("user2", 0);                     /* Boot ROM */
}

void racjamdx_state::racjamdx_sub_map(address_map &map)
{
	cobra_sub_map(map);
	map(0x78300000, 0x7830000f).rw(FUNC(racjamdx_state::sub_psac2_r), FUNC(racjamdx_state::sub_psac2_w));     // PSAC, LAN board switches and wheel motor
	map(0x7e200000, 0x7e200003).r(FUNC(racjamdx_state::sub_config_r));
}


/*****************************************************************************/
// Graphics board (PPC604)

// MPC106 mem settings:
// Bank 0: start 0x00, end 0x7f
// Bank 1: start 0x81, end 0x81
// Bank 2: start 0x82, end 0x82
// Bank 3: start 0x83, end 0x83
// Bank 4: start 0x84, end 0x84
// Bank 5: start 0x100, end 0x13f
// Bank 6: start 0x180, end 0x1bf
// Bank 7: start 0x1e0, end 0x1ef

// IBAT0 U: 0xfff00003 L: 0xfff00001    (0xfff00000, 0xfff00000, 128KB)
// IBAT1 U: 0x0000007f L: 0x00000001    (0x00000000, 0x00000000, 4MB)
// IBAT2 U: 0x0040007f L: 0x07c00001    (0x00400000, 0x07c00000, 4MB)
// IBAT3 U: 0x00000000 L: 0x00000001    unused
// DBAT0 U: 0xfff0001f L: 0xfff0002a    (0xfff00000, 0xfff00000, 1MB)
// DBAT1 U: 0x0000007f L: 0x00000002    (0x00000000, 0x00000000, 4MB)
// DBAT2 U: 0x0040007f L: 0x07c00002    (0x00400000, 0x07c00000, 4MB)
// DBAT3 U: 0xf8fe0003 L: 0xf8fe002a    (0xf8fe0000, 0xf8fe0000, 128KB)

// DBAT3 U: 0x10001fff L: 0x1000000a    (0x10000000, 0x10000000, 256MB)

// SR0:  0x00000000  SR1:  0x00000001  SR2:  0x00000002  SR3:  0x00000003
// SR4:  0x00000004  SR5:  0x00000005  SR6:  0x00000006  SR7:  0x00000007
// SR8:  0x00000008  SR9:  0x00000009  SR10: 0x0000000a  SR11: 0x0000000b
// SR12: 0x0000000c  SR13: 0x0000000d  SR14: 0x0000000e  SR15: 0x0000000f


void cobra_renderer::display(bitmap_rgb32 *bitmap, const rectangle &cliprect)
{
	// one of the two buffers is shown while the next picture is drawn in the other one
	if (m_gfx_display & 0x4)
		wait_for_threads();
	else
		wait();
	const bitmap_rgb32 &shown = (m_gfx_display & 0x2) ? *m_backbuffer : *m_framebuffer;
	copybitmap_trans(*bitmap, shown, 0, 0, cliprect.min_x, cliprect.min_y, cliprect, 0);
}

void cobra_renderer::gfx_init()
{
	m_gfx_gram = make_unique_clear<uint32_t[]>(0x40000);

	m_gfx_register = make_unique_clear<uint64_t[]>(0x3000);
	m_gfx_register_select = 0;

	m_zbuffer->fill(0);
	m_stencil->fill(0);
	m_framebuffer->fill(0);
	m_backbuffer->fill(0);
	m_overlay->fill(0);
}

void cobra_renderer::register_save(device_t &owner)
{
	owner.save_pointer(NAME(m_saved_pictures), 4 * WIDTH * HEIGHT);
	owner.save_pointer(NAME(m_texture_ram), 0x100000);
	owner.save_pointer(NAME(m_gfx_gram), 0x40000);
	owner.save_pointer(NAME(m_gfx_register), 0x3000);
	owner.save_item(NAME(m_gfx_register_select));
	owner.save_item(NAME(m_gfx_display));
	owner.save_item(NAME(m_texram_ptr));
}

void cobra_renderer::pre_save()
{
	wait();

	uint32_t *dest = m_saved_pictures.get();
	for (int y = 0; y < HEIGHT; y++)
	{
		dest = std::copy_n(&m_framebuffer->pix(y), WIDTH, dest);
		dest = std::copy_n(&m_backbuffer->pix(y), WIDTH, dest);
		dest = std::copy_n(&m_zbuffer->pix(y), WIDTH, dest);
		dest = std::copy_n(&m_stencil->pix(y), WIDTH, dest);
	}
}

void cobra_renderer::post_load()
{
	// forget what was about to be drawn before
	wait_for_threads();
	m_batches[m_collecting].vertices.clear();
	m_batches[m_collecting].triangles.clear();
	m_batches[m_collecting].states.clear();

	const uint32_t *source = m_saved_pictures.get();
	for (int y = 0; y < HEIGHT; y++)
	{
		std::copy_n(source, WIDTH, &m_framebuffer->pix(y));
		std::copy_n(source + WIDTH, WIDTH, &m_backbuffer->pix(y));
		std::copy_n(source + (2 * WIDTH), WIDTH, &m_zbuffer->pix(y));
		std::copy_n(source + (3 * WIDTH), WIDTH, &m_stencil->pix(y));
		source += 4 * WIDTH;
	}
}

void cobra_renderer::gfx_exit()
{
	wait();

	/*
	FILE *file;
	file = fopen("texture_ram.bin","wb");
	for (int i=0; i < 0x100000; i++)
	{
	    fputc((uint8_t)(m_texture_ram[i] >> 24), file);
	    fputc((uint8_t)(m_texture_ram[i] >> 16), file);
	    fputc((uint8_t)(m_texture_ram[i] >> 8), file);
	    fputc((uint8_t)(m_texture_ram[i] >> 0), file);
	}
	fclose(file);
	*/
}

void cobra_renderer::gfx_reset()
{
	m_cobra.m_gfx_re_status = RE_STATUS_IDLE;

	// The games read this once, before they write to it, and take twice the value as the
	// width of the screen.
	m_gfx_gram[0x00090/4] = f2u(256.0f);

	// The start-up tests draw before they have set these (values as for everything switched off)
	m_gfx_gram[0x8001c/4] = 0xe000fff0;     // stencil test
	m_gfx_gram[0x80020/4] = 0x000e0000;     // depth test
	m_gfx_gram[0x80050/4] = 0x04110000;     // blend
	m_gfx_gram[0x8011c/4] = 0xfff00000;     // stencil mask
}

uint32_t cobra_renderer::gfx_read_gram(uint32_t address)
{
	if (!DWORD_ALIGNED(address))
	{
		printf("gfx_read_gram: %08X, not dword aligned!\n", address);
		return 0;
	}

	switch ((address >> 16) & 0xf)
	{
		case 0xc:       // 0xCxxxx
		{
			if ((address >= 0xc0c00 && address < 0xc1000) ||
				(address >= 0xc4c00 && address < 0xc5000) ||
				(address >= 0xc8c00 && address < 0xc9000) ||
				(address >= 0xccc00 && address < 0xcd000))
			{
				uint32_t a = (((address >> 2) & 0xff) * 2) + ((address & 0x4000) ? 1 : 0);
				uint32_t page = ((m_gfx_gram[0xc3028/4] >> 9) * 0x800) +
								((address & 0x8000) ? 0x400 : 0) +
								((m_gfx_gram[0xc3028/4] & 0x100) ? 0x200 : 0);

				return m_texture_ram[page + a];
			}
			break;
		}
	}

	return m_gfx_gram[address/4];
}

void cobra_renderer::gfx_write_gram(uint32_t address, uint32_t mask, uint32_t data)
{
	switch ((address >> 16) & 0xf)
	{
		case 0x4:       // 0x4xxxx
		{
			if (address == 0x40fff)
			{
				printf("gfx: reg 40fff = %d, %d\n", (uint16_t)(data >> 16), (uint16_t)(data));
			}
			break;
		}

		case 0xc:       // 0xCxxxx
		{
			switch (address & 0xffff)
			{
				case 0x3020:
				case 0x0020:
				{
					m_texram_ptr = (data & mask) * 4;
					break;
				}
			}

			break;
		}
	}

	if (!DWORD_ALIGNED(address))
	{
		printf("gfx_write_gram: %08X, %08X, not dword aligned!\n", address, data);
		return;
	}

	m_gfx_gram[address/4] &= ~mask;
	m_gfx_gram[address/4] |= data & mask;
}

uint64_t cobra_renderer::gfx_read_reg()
{
	return m_gfx_register[m_gfx_register_select];
}

void cobra_renderer::gfx_write_reg(uint64_t data)
{
	switch (m_gfx_register_select)
	{
		case 0x0000:        // Fighting Wu-Shu
		case 0x0010:        // Racing Jam DX
		{
			m_gfx_display = data;
			m_cobra.m_gfx_swap_pending = true;
			draw();
			break;
		}
	}

	m_gfx_register[m_gfx_register_select] = data;
}

void cobra_renderer::gfx_fifo_exec()
{
	if (m_cobra.m_gfx_fifo_loopback != 0)
		return;

	vertex_t vert[MAX_VERTICES];

	cobra_fifo *fifo_in = m_cobra.m_gfxfifo_in.get();
	cobra_fifo *fifo_out = m_cobra.m_gfxfifo_out.get();

	while (fifo_in->current_num() >= 2)
	{
		uint64_t in1, in2 = 0;
		uint32_t w1, w2;

		if (m_cobra.m_gfx_re_status == RE_STATUS_IDLE)
		{
			fifo_in->pop(nullptr, &in1);
			fifo_in->pop(nullptr, &in2);
			w1 = (uint32_t)(in1);
			w2 = (uint32_t)(in2);

			m_cobra.m_gfx_re_command_word1 = w1;
			m_cobra.m_gfx_re_command_word2 = w2;
			m_cobra.m_gfx_re_word_count = 0;

			m_cobra.m_gfx_re_status = RE_STATUS_COMMAND;
		}
		else
		{
			w1 = m_cobra.m_gfx_re_command_word1;
			w2 = m_cobra.m_gfx_re_command_word2;
		}



		switch ((w1 >> 24) & 0xff)
		{
			case 0x00:
			{
				uint64_t param[6];
				uint32_t w[6];

				if (fifo_in->current_num() < 6)
				{
					// wait until there's enough data in FIFO
					memset(param, 0, sizeof(param));
					memset(w, 0, sizeof(w));
					return;
				}

				fifo_in->pop(nullptr, &param[0]);
				fifo_in->pop(nullptr, &param[1]);
				fifo_in->pop(nullptr, &param[2]);
				fifo_in->pop(nullptr, &param[3]);
				fifo_in->pop(nullptr, &param[4]);
				fifo_in->pop(nullptr, &param[5]);

				w[0] = (uint32_t)param[0];    w[1] = (uint32_t)param[1];    w[2] = (uint32_t)param[2];
				w[3] = (uint32_t)param[3];    w[4] = (uint32_t)param[4];    w[5] = (uint32_t)param[5];

				// mbuslib_pumpkin(): 0x00600000 0x10500010
				//                    0x00600000 0x10500018

				if (w2 == 0x10500010)
				{
					// GFX register select
					m_gfx_register_select = w[3];

				//  printf("GFX: register select %08X\n", m_gfx_register_select);
				}
				else if (w2 == 0x10500018)
				{
					// register write to the register selected above?
					// 64-bit registers, top 32-bits in word 2, low 32-bit in word 3
				//  printf("GFX: register write %08X: %08X %08X\n", m_gfx_register_select, w[2], w[3]);

					gfx_write_reg(((uint64_t)(w[2]) << 32) | w[3]);
				}
				else if (w2 == 0x10521000)
				{
					printf("gfxfifo_exec: unknown %08X %08X %08X %08X\n", w1, w2, w[0], w[1]);
					printf("                      %08X %08X %08X %08X\n", w[2], w[3], w[4], w[5]);
				}
				else
				{
					m_cobra.logerror("gfxfifo_exec: unknown %08X %08X\n", w1, w2);
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}
			case 0x0f:
			case 0xf0:
			{
				uint64_t in3 = 0, in4 = 0, ignore;

				// check_mergebus_self(): 0x0F600000 0x10520C00

				if (fifo_in->current_num() < 6)
				{
					// wait until there's enough data in FIFO
					return;
				}

				if (w1 != 0x0f600000 && w1 != 0xf0600000)
				{
					m_cobra.logerror("gfxfifo_exec: unknown %08X %08X\n", w1, w2);
				}

				//printf("gfxfifo_exec: unhandled %08X %08X\n", w1, w2);

				fifo_in->pop(nullptr, &in3);
				fifo_in->pop(nullptr, &in4);
				fifo_in->pop(nullptr, &ignore);
				fifo_in->pop(nullptr, &ignore);
				fifo_in->pop(nullptr, &ignore);
				fifo_in->pop(nullptr, &ignore);

				if (w1 == 0x0f600000 && w2 == 0x10520c00)
				{
					fifo_out->push(nullptr, w1);
					fifo_out->push(nullptr, w2);
					fifo_out->push(nullptr, in3);
					fifo_out->push(nullptr, in4);
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0xf1:
			case 0xf4:
			{
				//printf("gfxfifo_exec: unhandled %08X %08X\n", w1, w2);

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0xe0:
			case 0xe2:
			case 0xe3:
			{
				// Draw graphics primitives

				// 0x00: xxxx---- -------- -------- --------    Command
				// 0x00: ----xxxx -------- -------- --------    Primitive type (0 = triangle, 2 = point, 3 = line)
				// 0x00: -------- xx------ -------- --------    ?
				// 0x00: -------- -------- -------- xxxxxxxx    Number of units (amount of bits is uncertain)
				//
				// 0x01: -x------ -------- -------- --------    Has extra flags word (used by lines only)
				// 0x01: --x----- -------- -------- --------    Has extra unknown float (seems to be fog-related?)
				// 0x01: ---x---- -------- -------- --------    Always 1?
				// 0x01: -------- xx------ -------- --------    ?
				// 0x01: -------- --x----- -------- --------    Has texture coords
				// 0x01: -------- ---x---- -------- --------    ?
				// 0x01: -------- ----x--- -------- --------    ?
				// 0x01: -------- -------- ------xx xx------    ? (always set to 1s?)
				// 0x01: -------- -------- -------- -------x    Has extra unknown float

				int num = 0;
				int units = w1 & 0xff;

				// determine the expected packet size to see if we can process it yet
				int unit_size = 8;
				if (w2 & 0x40000000)    unit_size += 1;     // lines only
				if (w2 & 0x20000000)    unit_size += 1;     // unknown float
				if (w2 & 0x00200000)    unit_size += 3;     // texture coords?
				if (w2 & 0x00000001)    unit_size += 1;     // ?

				num = unit_size * units;


				if (fifo_in->current_num() < num)
				{
					// wait until there's enough data in FIFO
					return;
				}



				float vp_width      = u2f(m_gfx_gram[0x00090/4]);
				float vp_height     = u2f(m_gfx_gram[0x000a4/4]);
				float vp_center_x   = u2f(m_gfx_gram[0x0009c/4]);
				float vp_center_y   = u2f(m_gfx_gram[0x000ac/4]);

				// The depth buffer is never cleared: the game swaps its far and near ends for every
				// picture and only uses half of its range, so that whatever is left from the last
				// picture is always behind the new one.
				float const depth_scale = u2f(m_gfx_gram[0x000b8/4]);
				float const depth_offset = u2f(m_gfx_gram[0x000bc/4]);

				if (LOG_DRAW_COMMANDS) m_cobra.logerror("--- Draw command %08X %08X ---\n", w1, w2);

				// extract vertex data
				for (int i=0; i < units; i++)
				{
					float x, y, z, w;
					float r, g, b, a;
					w = 1.0f;

					uint64_t in[4];
					if (w2 & 0x40000000)        // line flags
					{
						fifo_in->pop(nullptr, &in[0]);
					}

					if (w2 & 0x20000000)        // unknown float (0.0f ... 1.0f)
					{
						fifo_in->pop(nullptr, &in[1]);
					}

					fifo_in->pop(nullptr, &x);                     // X coord
					fifo_in->pop(nullptr, &y);                     // Y coord
					fifo_in->pop(nullptr, &in[2]);                 // coord?
					fifo_in->pop(nullptr, &z);                     // Z coord

					if (w2 & 0x00200000)        // texture coords
					{
						fifo_in->pop(nullptr, &w);                 // W coord (1 / Z)
						fifo_in->pop(nullptr, &vert[i].p[POLY_U]); // U/Z coord
						fifo_in->pop(nullptr, &vert[i].p[POLY_V]); // V/Z coord
					}

					fifo_in->pop(nullptr, &a);                     // Gouraud Color Alpha
					fifo_in->pop(nullptr, &r);                     // Gouraud Color R
					fifo_in->pop(nullptr, &g);                     // Gouraud Color G
					fifo_in->pop(nullptr, &b);                     // Gouraud Color B

					if (w2 & 0x00000001)        // unknown float (0.0f ... 1.0f)
					{
						fifo_in->pop(nullptr, &in[3]);
					}

					vert[i].x = ((x / z) * vp_width) + vp_center_x;
					vert[i].y = ((y / z) * vp_height) + vp_center_y;
					vert[i].p[POLY_Z] = (u2f(uint32_t(in[2])) / z) * depth_scale + depth_offset;
					vert[i].p[POLY_W] = w;
					vert[i].p[POLY_R] = r * 256.0f;
					vert[i].p[POLY_G] = g * 256.0f;
					vert[i].p[POLY_B] = b * 256.0f;
					vert[i].p[POLY_A] = a * 256.0f;

					if (w2 & 0x40000000)
					{
						if (LOG_DRAW_COMMANDS) m_cobra.logerror("    ?: %08X\n", (uint32_t)in[0]);
					}
					if (w2 & 0x20000000)
					{
						if (LOG_DRAW_COMMANDS) m_cobra.logerror("    ?: %08X\n", (uint32_t)in[1]);
					}

					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    x: %f\n", x);
					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    y: %f\n", y);
					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    ?: %08X\n", (uint32_t)in[2]);
					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    z: %f\n", z);

					if (w2 & 0x00200000)
					{
						if (LOG_DRAW_COMMANDS) m_cobra.logerror("    w: %f\n", w);
						if (LOG_DRAW_COMMANDS) m_cobra.logerror("    u: %f\n", vert[i].p[POLY_U]);
						if (LOG_DRAW_COMMANDS) m_cobra.logerror("    v: %f\n", vert[i].p[POLY_V]);
					}

					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    a: %f\n", a);
					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    r: %f\n", r);
					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    g: %f\n", g);
					if (LOG_DRAW_COMMANDS) m_cobra.logerror("    b: %f\n", b);

					if (w2 & 0x00000001)
					{
						if (LOG_DRAW_COMMANDS) m_cobra.logerror("    ?: %08X\n", (uint32_t)in[3]);
					}

					if (LOG_DRAW_COMMANDS) m_cobra.logerror("\n");
				}


				cobra_polydata extra;

				int texture = (m_gfx_gram[0x400f4/4] >> 29);

				uint32_t const enable = m_gfx_gram[0x80110/4];
				extra.buffers =
						((enable & 0x00200000) ? BUFFER_BACK : 0) |
						((enable & 0x00800000) ? BUFFER_FRONT : 0) |
						((enable & 0x000e0000) ? BUFFER_OVERLAY : 0);

				extra.left = extra.top = 0;
				extra.right = WIDTH;
				extra.bottom = HEIGHT;
				if (BIT(m_gfx_gram[0x40114/4], 19))     // scissor
				{
					uint32_t const first = m_gfx_gram[0x40160/4];
					uint32_t const last = m_gfx_gram[0x40164/4];
					extra.left = std::max(util::sext(first >> 16, 12), 0);
					extra.top = std::max(util::sext(first, 12), 0);
					extra.right = std::min(util::sext(last >> 16, 12) + 1, WIDTH);
					extra.bottom = std::min(util::sext(last, 12) + 1, HEIGHT);
				}

				uint32_t const alpha = m_gfx_gram[0x40198/4];
				extra.alpha_func = BIT(alpha, 31) ? BIT(alpha, 21, 3) : 7;
				extra.alpha_ref = alpha & 0xffff;

				extra.depth_func = BIT(m_gfx_gram[0x80020/4], 17, 3);
				extra.depth_write = BIT(enable, 11) && (m_gfx_gram[0x80120/4] != 0);

				uint32_t const stencil = m_gfx_gram[0x8001c/4];
				uint32_t const stencil_op = m_gfx_gram[0x80054/4];
				extra.stencil_func = stencil >> 29;
				extra.stencil_ref = BIT(stencil, 16, 12);
				extra.stencil_mask = BIT(stencil, 4, 12);
				extra.stencil_op = { uint8_t(BIT(stencil_op, 28, 4)), uint8_t(BIT(stencil_op, 24, 4)), uint8_t(BIT(stencil_op, 20, 4)) };
				extra.stencil_write = BIT(enable, 9) ? (m_gfx_gram[0x8011c/4] >> 20) : 0;

				uint32_t const blend = m_gfx_gram[0x80050/4];
				extra.fog = BIT(blend, 27);
				extra.blend_src = BIT(blend, 20, 4);
				extra.blend_dst = BIT(blend, 12, 4);
				for (int i = 0; i < 3; i++)
					extra.fog_color[i] = m_gfx_gram[0x80040/4 + i] & 0x7fff;

				uint32_t const wrap = m_gfx_gram[(0x2908 + (texture << 7)) / 4];
				extra.tex_wrap_u = BIT(wrap, 17, 2);
				extra.tex_wrap_v = BIT(wrap, 14, 2);
				extra.tex_linear = BIT(m_gfx_gram[(0x2904 + (texture << 7)) / 4], 14);
				extra.tex_format = m_gfx_gram[(0x2910 + (texture << 7)) / 4];
				extra.tex_address = (m_gfx_gram[(0x2914 + (texture << 7)) / 4] >> 12) & 0xfffff;


				// render
				switch ((w1 >> 24) & 0xf)
				{
					case 0x0:           // triangles
					{
						add_triangles(vert, units, extra, (w2 & 0x00200000) != 0);
						break;
					}

					case 0x2:           // points
					{
						for (int i=0; i < units; i++)
							add_line(vert[i], vert[i], extra, (w2 & 0x00200000) != 0);
						break;
					}

					case 0x3:           // lines
					{
						// pairs of vertices, or a strip if their number is odd
						for (int i=0; (i + 1) < units; i += (units & 1) ? 1 : 2)
							add_line(vert[i], vert[i + 1], extra, (w2 & 0x00200000) != 0);
						break;
					}

					default:
					{
						printf("gfxfifo_exec: unhandled %08X %08X\n", w1, w2);
						break;
					}
				}
				draw_early();

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0xe8:
			{
				// Write into a pixelbuffer

				int num = w2;
				int i;

				if (fifo_in->current_num() < num)
				{
					// wait until there's enough data in FIFO
					return;
				}

				if (num & 3)
					fatalerror("gfxfifo_exec: e8 with num %d\n", num);

				wait();

				int x = (m_gfx_gram[0x118/4] >> 16) & 0xffff;
				int y = m_gfx_gram[0x118/4] & 0xffff;

				x &= 0x3ff;
				y &= 0x3ff;

				for (i=0; i < num; i+=4)
				{
					uint32_t *buffer;
					switch (m_gfx_gram[0x80104/4])
					{
						case 0x800000:      buffer = &m_framebuffer->pix(y); break;
						case 0x200000:      buffer = &m_backbuffer->pix(y); break;
						case 0x0e0000:      buffer = &m_overlay->pix(y); break;
						case 0x000800:      buffer = &m_zbuffer->pix(y); break;
						case 0x000200:      buffer = &m_stencil->pix(y); break;

						default:
						{
							fatalerror("gfxfifo_exec: fb write to buffer %08X!\n", m_gfx_gram[0x80100/4]);
						}
					}

					uint64_t param[4];
					param[0] = param[1] = param[2] = param[3] = 0;
					fifo_in->pop(nullptr, &param[0]);
					fifo_in->pop(nullptr, &param[1]);
					fifo_in->pop(nullptr, &param[2]);
					fifo_in->pop(nullptr, &param[3]);

					buffer[x+0] = (uint32_t)(param[0]);
					buffer[x+1] = (uint32_t)(param[1]);
					buffer[x+2] = (uint32_t)(param[2]);
					buffer[x+3] = (uint32_t)(param[3]);

					//printf("gfx: fb write %d, %d: %08X %08X %08X %08X\n", x, y, (uint32_t)(param[0]), (uint32_t)(param[1]), (uint32_t)(param[2]), (uint32_t)(param[3]));

					y++;
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0xe9:
			{
				// Read a specified pixel position from a pixelbuffer

//              printf("GFX: FB read X: %d, Y: %d, %08X\n", (uint16_t)(m_gfx_gram[0x118/4] >> 16), (uint16_t)(m_gfx_gram[0x118/4]), m_gfx_gram[0x114/4]);

				wait();

				int x = (m_gfx_gram[0x118/4] >> 16) & 0xffff;
				int y = m_gfx_gram[0x118/4] & 0xffff;

				int pix_count = m_gfx_gram[0x114/4] & 0xffff;
				int line_count = (m_gfx_gram[0x114/4] >> 16) & 0xffff;

				// flush fifo_out so we have fresh data at top
				fifo_out->flush();

				if (pix_count != 4)
					fatalerror("GFX: fb read line count %d, pix count %d\n", line_count, pix_count);

				for (int i=0; i < line_count; i++)
				{
					uint32_t *buffer;
					switch (m_gfx_gram[0x80104/4])
					{
						case 0x800000:      buffer = &m_framebuffer->pix(y+i); break;
						case 0x200000:      buffer = &m_backbuffer->pix(y+i); break;
						case 0x0e0000:      buffer = &m_overlay->pix(y+i); break;
						case 0x000800:      buffer = &m_zbuffer->pix(y+i); break;
						case 0x000200:      buffer = &m_stencil->pix(y+i); break;

						default:
						{
							fatalerror("gfxfifo_exec: fb read from buffer %08X!\n", m_gfx_gram[0x80100/4]);
						}
					}

					fifo_out->push(nullptr, buffer[x+0]);
					fifo_out->push(nullptr, buffer[x+1]);
					fifo_out->push(nullptr, buffer[x+2]);
					fifo_out->push(nullptr, buffer[x+3]);
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0x8f:
			{
				// buf_flush(): 0x8FFF0000 0x00000000

				if (w1 != 0x8fff0000 || w2 != 0x00000000)
				{
					m_cobra.logerror("gfxfifo_exec: buf_flush: %08X %08X\n", w1, w2);
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0x80:
			case 0xa4:
			case 0xa8:
			case 0xac:
			{
				// 0xA80114CC           prm_flashcolor()
				// 0xA80118CC
				// 0xA80108FF

				// 0xA80108FF           prm_flashmisc()
				// 0xA80110FF
				// 0xA8011CE0

				// 0xA401BCC0           texenvmode()

				// 0xA4019CC0           mode_fog()

				// 0xA40018C0           mode_stipple()
				// 0xA400D080

				// 0xA40138E0           mode_viewclip()

				// 0xA4011410           mode_scissor()

				// 0xA40198A0           mode_alphatest()

				// 0xA8002010           mode_depthtest()

				// 0xA800507C           mode_blend()

				// 0xA8001CFE           mode_stenciltest()

				// 0xA8002010           mode_stencilmod()
				// 0xA80054E0
				// 0xA8001CFE

				// 0xA80118CC           mode_colormask()
				// 0xA80114CC

				// 0xAxxxxxxx is different form in mbuslib_regwrite()

				// mbuslib_regwrite(): 0x800000FF 0x00000001
				//                     0xa40000FF 0x00000001

				int reg = (w1 >> 8) & 0xfffff;
				uint32_t mask = m_gfx_regmask[w1 & 0xff];

				gfx_write_gram(reg, mask, w2);

				if (reg != 0x118 && reg != 0x114 && reg != 0x11c)
				{
					if (LOG_GFX_RAM_WRITES) m_cobra.logerror("gfxfifo_exec: ram write %05X (mask %08X): %08X (%f)\n", reg, mask, w2, u2f(w2));
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0xb0:
			{
				// write multiple registers

				// mbuslib_pip_ints(): 0xB0300800 0x000001FE

				int reg = (w1 >> 8) & 0xfffff;
				int num = w2;
				int i;

				if (fifo_in->current_num() < num)
				{
					return;
				}

				printf("gfxfifo_exec: pip_ints %d\n", num);

				// writes to n ram location starting from x?
				for (i = 0; i < num; i++)
				{
					uint64_t value = 0;
					fifo_in->pop(nullptr, &value);

					gfx_write_gram(reg + (i*4), 0xffffffff, value);
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}

			case 0xc0:
			case 0xc4:
			case 0xc8:
			case 0xcc:
			{
				// mbuslib_regread(): 0xC0300800 0x00000000

				// read from register

				int reg = (w1 >> 8) & 0xfffff;

				uint32_t ret = gfx_read_gram(reg);
				fifo_out->push(nullptr, ret);

		//      printf("GFX: reg read %08X\n", reg);

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}
			case 0xd0:
			{
				// read multiple registers

				// 0xD0301000 0x000001FC

				int reg = (w1 >> 8) & 0xfffff;
				int num = w2;
				int i;

				if (fifo_out->space_left() < num)
				{
					return;
				}

				// reads back n ram locations starting from x?
				for (i=0; i < num; i++)
				{
					uint32_t value = gfx_read_gram(reg + (i*4));

					fifo_out->push(nullptr, value);
				}

				m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				break;
			}
			case 0xed:
			{
				// mbuslib_tex_ints()?

				//int reg = (w1 >> 8) & 0xff;
				int num = w2;

				int num_left = num - m_cobra.m_gfx_re_word_count;

				if (fifo_in->current_num() < num_left)
				{
					num_left = fifo_in->current_num();
				}

				m_cobra.m_gfx_unk_status |= 0x400;

				if (m_cobra.m_gfx_re_word_count == 0 && num_left > 0)
					printf("gfxfifo_exec: tex_ints %d words left\n", num - m_cobra.m_gfx_re_word_count);

				wait();

				for (int i=0; i < num_left; i++)
				{
					uint64_t param = 0;
					fifo_in->pop(nullptr, &param);
					m_cobra.m_gfx_re_word_count++;

					m_texture_ram[m_texram_ptr] = (uint32_t)(param);
					m_texram_ptr++;
				}


				if (m_cobra.m_gfx_re_word_count >= num)
				{
					m_cobra.m_gfx_re_status = RE_STATUS_IDLE;
				}
				break;
			}
			default:
			{
				int c = 0;
				printf("gfxfifo_exec: unknown command %08X %08X\n", w1, w2);

				if (fifo_in->current_num() < 0)
				{
					return;
				}

				while (fifo_in->current_num() > 0)
				{
					uint64_t param;
					fifo_in->pop(nullptr, &param);

					if (c == 0)
						printf("              ");
					printf("%08X ", (uint32_t)(param));

					c++;

					if (c == 4)
					{
						printf("\n");
						c = 0;
					}
				};
				m_cobra.logerror("\n");
			}
		}

//      printf("gfxfifo_exec: %08X %08X\n", w1, w2);
	};

	// the polygons are left to be drawn while the CPUs go on: whatever uses
	// the buffers or the texture RAM waits for them first
}

uint64_t cobra_state::gfx_fifo_r(offs_t offset, uint64_t mem_mask)
{
	uint64_t r = 0;

	m_renderer->gfx_fifo_exec();

	if (ACCESSING_BITS_32_63)
	{
		uint64_t data = 0;
		m_gfxfifo_out->pop(m_gfxcpu.target(), &data);

		data &= 0xffffffff;

		r |= (uint64_t)(data) << 32;
	}
	if (ACCESSING_BITS_0_31)
	{
		uint64_t data = 0;
		m_gfxfifo_out->pop(m_gfxcpu.target(), &data);

		data &= 0xffffffff;

		r |= (uint64_t)(data);
	}
//  printf("GFX FIFO read %08X%08X\n", (uint32_t)(r >> 32), (uint32_t)(r));

	return r;
}

void cobra_state::gfx_fifo0_w(offs_t offset, uint64_t data, uint64_t mem_mask)
{
	m_gfx_fifo_cache_addr = 2;
	COMBINE_DATA(m_gfx_fifo_mem + offset);
}

void cobra_state::gfx_fifo1_w(offs_t offset, uint64_t data, uint64_t mem_mask)
{
	m_gfx_fifo_cache_addr = 0;
	COMBINE_DATA(m_gfx_fifo_mem + offset);
}

void cobra_state::gfx_fifo2_w(offs_t offset, uint64_t data, uint64_t mem_mask)
{
	m_gfx_fifo_cache_addr = 1;
	COMBINE_DATA(m_gfx_fifo_mem + offset);
}

uint64_t cobra_state::gfx_unk1_r(offs_t offset, uint64_t mem_mask)
{
	uint64_t r = 0;

	if (ACCESSING_BITS_56_63)
	{
		uint64_t v = 0;
		// mbuslib_init fails if bits 3-7 (0x78) are not set

		v |= 0x78;

		// bit 0: 1 outside vblank?
		// bit 1: the last swap is waiting for vblank. The GFX CPU doesn't
		// ask for another one until this is clear.
		// bit 3 (0x8) may be graphics engine idle flag

		if (!m_screen->vblank())
			v |= 0x01;
		if (m_gfx_swap_pending)
			v |= 0x02;

		r |= v << 56;
	}
	if (ACCESSING_BITS_40_47)
	{
		// mbuslib_init fails if this is not 0x7f

		r |= (uint64_t) 0x7f << 40;
	}
	if (ACCESSING_BITS_24_31)           // this register returns FIFO number during check_fifo (see below)
	{
		r |= (m_gfx_unknown_v1 & 3) << 24;
	}

	return r;
}

void cobra_state::gfx_unk1_w(offs_t offset, uint64_t data, uint64_t mem_mask)
{
//  printf("gfx_unk1_w: %08X %08X, %08X%08X\n", (uint32_t)(data >> 32), (uint32_t)(data), (uint32_t)(mem_mask >> 32), (uint32_t)(mem_mask));

	if (ACCESSING_BITS_56_63)
	{
		if ((data >> 63) & 1)
		{
			m_gfx_fifo_loopback = 0;
		}
	}

	if (ACCESSING_BITS_24_31)
	{
		uint64_t in1, in2;
		int value = (data >> 24) & 0xff;
		// used in check_fifo(). fifo loopback or something?

		if (value == 0xc0)
		{
			m_gfxfifo_in->pop(m_gfxcpu.target(), &in1);
			m_gfxfifo_in->pop(m_gfxcpu.target(), &in2);
			m_gfx_unknown_v1 = (uint32_t)(in1 >> 32);         // FIFO number is read back from this same register

			m_gfxfifo_out->push(m_gfxcpu.target(), in1 & 0xffffffff);
			m_gfxfifo_out->push(m_gfxcpu.target(), in2 & 0xffffffff);
		}
		else if (value == 0x80)
		{
			// used in check_fifo() before the fifo test...
			m_gfx_fifo_loopback = 1;
		}
		else
		{
			printf("gfx_unk1_w: unknown value %02X\n", value);
		}
	}
}

void cobra_state::gfx_buf_w(uint64_t data)
{
//  printf("buf_w: top = %08X\n", gfxfifo_get_top());

	// buf_prc_read: 0x00A00001 0x10520200
	//               0x00A00001 0x10500018

	// teximage_load() / mbuslib_prc_read():    0x00A00001 0x10520800

//  printf("prc_read %08X%08X at %08X\n", (uint32_t)(data >> 32), (uint32_t)(data), m_gfxcpu->pc());

	m_renderer->gfx_fifo_exec();

	if (data == 0x00a0000110500018U)
	{
		m_gfxfifo_out->flush();

		// reads back the register selected by gfx register select

		uint64_t regdata = m_renderer->gfx_read_reg();

		m_gfxfifo_out->push(m_gfxcpu.target(), (uint32_t)(regdata >> 32));
		m_gfxfifo_out->push(m_gfxcpu.target(), (uint32_t)(regdata));
	}
	else if (data == 0x00a0000110520800U)
	{
		// in teximage_load()
		// some kind of busy flag for mbuslib_tex_ints()...

		// mbuslib_tex_ints() waits for bit 0x400 to be set
		// memcheck_teximage() wants 0x400 cleared

		m_gfxfifo_out->push(m_gfxcpu.target(), m_gfx_unk_status);

		m_gfx_unk_status &= ~0x400;
	}
	else if (data != 0x00a0000110520200U)       // mbuslib_regread()
	{
		// prc_read always expects a value...

		m_gfxfifo_out->push(m_gfxcpu.target(), 0);
	}
}

void cobra_state::gfx_cpu_dc_store(offs_t offset, uint32_t data)
{
	uint32_t addr = offset >> 24;
	if (addr == 0x10 || addr == 0x18 || addr == 0x1e)
	{
		uint64_t i = (uint64_t)(m_gfx_fifo_cache_addr) << 32;
		cobra_fifo *fifo_in = m_gfxfifo_in.get();

		uint32_t a = (offset / 8) & 0xff;

		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+0] >> 32) | i);
		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+0] >>  0) | i);
		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+1] >> 32) | i);
		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+1] >>  0) | i);
		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+2] >> 32) | i);
		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+2] >>  0) | i);
		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+3] >> 32) | i);
		fifo_in->push(m_gfxcpu, (uint32_t)(m_gfx_fifo_mem[a+3] >>  0) | i);

		m_renderer->gfx_fifo_exec();
	}
	else
	{
		logerror("gfx: data cache store at %08X\n", offset);
	}
}

void cobra_state::gfx_debug_state_w(offs_t offset, uint64_t data, uint64_t mem_mask)
{
	if (ACCESSING_BITS_40_47)
	{
		// Bit 7 interrupts the main CPU.  In the games this means that a
		// picture is finished: the GFX CPU sets it, waits for the main CPU
		// to count a byte in GFX RAM up, and clears it.
		uint8_t const old = m_gfx_request;
		m_gfx_request = (uint8_t)(data >> 40);

		if (BIT(m_gfx_request & ~old, 7))
			m_main_int_active |= MAIN_INT_GFX;
		else if (!BIT(m_gfx_request, 7))
			m_main_int_active &= ~MAIN_INT_GFX;
		update_main_irq();
	}

	if (ACCESSING_BITS_56_63)
	{
		m_gfx_debug_state |= decode_debug_state_value((data >> 56) & 0xff) << 4;
		m_gfx_debug_state_wc++;
	}
	if (ACCESSING_BITS_48_55)
	{
		m_gfx_debug_state |= decode_debug_state_value((data >> 48) & 0xff);
		m_gfx_debug_state_wc++;
	}

	if (m_gfx_debug_state_wc >= 2)
	{
		if (m_gfx_debug_state != 0)
		{
			LOGMASKED(LOG_DEBUG_STATES, "GFX: debug state %02X\n", m_gfx_debug_state);
		}

		m_gfx_debug_state = 0;
		m_gfx_debug_state_wc = 0;
	}
}

void cobra_state::cobra_gfx_map(address_map &map)
{
	map(0x00000000, 0x003fffff).ram().share("gfx_main_ram_0");
	map(0x07c00000, 0x07ffffff).ram().share("gfx_main_ram_1");
	map(0x10000000, 0x100007ff).w(FUNC(cobra_state::gfx_fifo0_w));
	map(0x18000000, 0x180007ff).w(FUNC(cobra_state::gfx_fifo1_w));
	map(0x1e000000, 0x1e0007ff).w(FUNC(cobra_state::gfx_fifo2_w));
	map(0x20000000, 0x20000007).w(FUNC(cobra_state::gfx_buf_w));                            // this might really map to 0x1e000000, depending on the pagetable
	map(0x7f000000, 0x7f00ffff).ram().share("pagetable");
	map(0xfff00000, 0xfff7ffff).rom().region("user3", 0);                   /* Boot ROM */
	map(0xfff80000, 0xfff80007).w(FUNC(cobra_state::gfx_debug_state_w));
	map(0xffff0000, 0xffff0007).rw(FUNC(cobra_state::gfx_unk1_r), FUNC(cobra_state::gfx_unk1_w));
	map(0xffff0010, 0xffff001f).r(FUNC(cobra_state::gfx_fifo_r));
}


/*****************************************************************************/
INPUT_PORTS_START( cobra )
INPUT_PORTS_END

INPUT_PORTS_START( racjamdx )
	PORT_START("LAN")
	PORT_BIT( 0x00001fff, IP_ACTIVE_LOW, IPT_UNKNOWN )      // bits 4-6: the LAN board's video timing
	PORT_BIT( 0x00002000, IP_ACTIVE_LOW, IPT_SERVICE1 ) PORT_NAME("Service Button")
	PORT_BIT( 0x00004000, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_SERVICE_NO_TOGGLE( 0x00008000, IP_ACTIVE_LOW ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(racjamdx_state::test_button), 0)
	PORT_BIT( 0x00ff0000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0f000000, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(racjamdx_state::gear_lever_r))
	PORT_BIT( 0x70000000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80000000, IP_ACTIVE_LOW, IPT_START1 ) PORT_NAME("Start / View Change")

	// The H-pattern gear lever: left and right select the column, up and down the gear (1-2, 3-4, 5-R).  It isn't on
	// the same controls as the steering wheel, as these would change gears in bends.  The shift buttons move it from
	// gear to gear, and leave it there.
	PORT_START("LEVER")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_LEFT ) PORT_NAME("Gear Lever Left")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_RIGHT ) PORT_NAME("Gear Lever Right")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_UP ) PORT_NAME("Gear Lever Up")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_DOWN ) PORT_NAME("Gear Lever Down")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON6 ) PORT_NAME("Shift Up") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(racjamdx_state::shift_button), 1)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_NAME("Shift Down") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(racjamdx_state::shift_button), -1)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Test Menu Up") PORT_CODE(KEYCODE_UP)          // the lever, too
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Test Menu Down") PORT_CODE(KEYCODE_DOWN)

	PORT_START("SUB_IN")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("ANALOG0")
	PORT_BIT( 0x3ff, 0x200, IPT_PADDLE ) PORT_MINMAX(0x000, 0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(16) PORT_CENTERDELTA(16) PORT_NAME("Steering Wheel")

	PORT_START("ANALOG1")
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL ) PORT_MINMAX(0x000, 0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Gas Pedal")

	PORT_START("ANALOG2")
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL2 ) PORT_MINMAX(0x000, 0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Brake Pedal")

	PORT_START("ANALOG3")
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL3 ) PORT_MINMAX(0x000, 0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Hand Brake Lever")

	PORT_START("ANALOG4")
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL3 ) PORT_MINMAX(0x000, 0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Clutch Pedal") PORT_PLAYER(2)
INPUT_PORTS_END

void cobra_state::ide_interrupt(int state)
{
	if (state == CLEAR_LINE)
	{
		m_sub_interrupt |= 0x80;
	}
	else
	{
		m_sub_interrupt &= ~0x80;
	}
}


INTERRUPT_GEN_MEMBER(cobra_state::cobra_vblank)
{
	// the display shows the picture that was finished last
	m_gfx_swap_pending = false;

	// the sub board gets vblank on its IRQ4 (status bit 5, active low)
	m_sub_interrupt &= ~0x20;
	m_subcpu->set_input_line(PPC_IRQ_LINE_4, ASSERT_LINE);
	// The frame interrupt is the games' clock: Fighting Wu-Shu waits for it
	// before each step of the game, and Racing Jam DX timestamps it to time
	// its frames, and reads its coins
	if (m_frame_int_enable & 0x80)
		m_main_int_active |= MAIN_INT_FRAME;
	update_main_irq();
}

// the main board's IRQ0 is the OR of its enabled sources: the frame interrupt
// and requests from the graphics board, until acknowledged by clearing their
// enables, and the sub-to-main and main-to-sub FIFOs
void cobra_state::update_main_irq()
{
	bool const irq = (m_main_int_active & MAIN_INT_FRAME) ||
			((m_main_int_active & MAIN_INT_GFX) && (m_gfx_int_enable & 0x80)) ||
			((m_main_int_active & MAIN_INT_S2M) && (m_s2m_int_enable & 0x80)) ||
			((m_main_int_active & MAIN_INT_M2S) && (m_m2s_int_enable & 0x80));
	if (irq != m_main_irq)
	{
		m_main_irq = irq;
		m_maincpu->set_input_line(INPUT_LINE_IRQ0, irq ? ASSERT_LINE : CLEAR_LINE);
	}
}

void cobra_state::machine_start()
{
	m_maincpu->ppcdrc_set_options(PPCDRC_COMPATIBLE_OPTIONS | PPCDRC_SKIP_IDLE_LOOPS);
	m_subcpu->ppcdrc_set_options(PPCDRC_COMPATIBLE_OPTIONS | PPCDRC_SKIP_IDLE_LOOPS);
	m_gfxcpu->ppcdrc_set_options(PPCDRC_COMPATIBLE_OPTIONS | PPCDRC_SKIP_IDLE_LOOPS);

	/* configure fast RAM regions for DRC */
	m_maincpu->ppcdrc_add_fastram(0x00000000, 0x003fffff, false, m_main_ram);
	m_maincpu->ppcdrc_add_fastram(0x07c00000, 0x07ffffff, false, m_main_ram1);      // has the stack
	m_maincpu->ppcdrc_add_fastram(0xc0000000, 0xc03fffff, false, m_gfx_ram0);
	m_maincpu->ppcdrc_add_fastram(0xc7c00000, 0xc7ffffff, false, m_gfx_ram1);

	m_subcpu->ppcdrc_add_fastram(0x00000000, 0x003fffff, false, m_sub_ram);

	m_gfxcpu->ppcdrc_add_fastram(0x00000000, 0x003fffff, false, m_gfx_ram0);

	// the GFX CPU's reads of the mailbox release the main CPU, so keep it off the fast path (just the mailbox: the stack is right below)
	const offs_t mailbox = MAILBOX_GFX_ADDR & ~0xf;
	m_gfxcpu->ppcdrc_add_fastram(0x07c00000, mailbox - 1, false, m_gfx_ram1);
	m_gfxcpu->ppcdrc_add_fastram(mailbox + 0x10, 0x07ffffff, false, &m_gfx_ram1[(mailbox + 0x10 - 0x07c00000) / 8]);

	// the mailbox is the low half of its doubleword on this big-endian bus
	m_gfxcpu->space(AS_PROGRAM).install_read_tap(MAILBOX_GFX_ADDR & ~7, MAILBOX_GFX_ADDR | 7, "mailbox_r",
			[this] (offs_t offset, uint64_t &data, uint64_t mem_mask)
			{
				if (m_mailbox_posted && ACCESSING_BITS_0_31)
				{
					mailbox_release(0);
				}
			});

	m_mailbox_timeout = timer_alloc(FUNC(cobra_state::mailbox_release), this);

	// register state for saving
	m_gfxfifo_in->register_save(*this, 0);
	m_gfxfifo_out->register_save(*this, 1);
	m_m2sfifo->register_save(*this, 2);
	m_s2mfifo->register_save(*this, 3);

	save_item(NAME(m_m2s_int_enable));
	save_item(NAME(m_frame_int_enable));
	save_item(NAME(m_s2m_int_enable));
	save_item(NAME(m_gfx_int_enable));
	save_item(NAME(m_m2s_int_mode));
	save_item(NAME(m_s2m_int_mode));
	save_item(NAME(m_main_int_active));
	save_item(NAME(m_main_irq));
	save_item(NAME(m_mailbox_posted));
	save_pointer(NAME(m_comram[0]), 0x40000/4);
	save_pointer(NAME(m_comram[1]), 0x40000/4);
	save_item(NAME(m_comram_page));
	save_item(NAME(m_main_debug_state));
	save_item(NAME(m_main_debug_state_wc));
	save_item(NAME(m_sub_debug_state));
	save_item(NAME(m_sub_debug_state_wc));
	save_item(NAME(m_gfx_debug_state));
	save_item(NAME(m_gfx_debug_state_wc));
	save_item(NAME(m_sub_interrupt));
	save_item(NAME(m_gfx_request));
	save_item(NAME(m_gfx_re_command_word1));
	save_item(NAME(m_gfx_re_command_word2));
	save_item(NAME(m_gfx_re_word_count));
	save_item(NAME(m_gfx_re_status));
	save_item(NAME(m_gfx_unk_status));
	save_item(NAME(m_gfx_fifo_mem));
	save_item(NAME(m_gfx_fifo_cache_addr));
	save_item(NAME(m_gfx_fifo_loopback));
	save_item(NAME(m_gfx_unknown_v1));
	save_item(NAME(m_gfx_swap_pending));
	save_item(NAME(m_pcm_fifo));
	save_item(NAME(m_pcm_fifo_pos));
	save_item(NAME(m_pcm_fifo_count));
	save_item(NAME(m_volume));
	save_item(NAME(m_volume_control));
	save_item(NAME(m_pcm_fifo_byte));
	save_item(NAME(m_mpc106_regs));

	// silent until the sub CPU sets the volume
	for (int output = 0; output < 4; output++)
		m_dasp->set_output_gain(output, 0.0f);
}

void cobra_state::machine_reset()
{
	m_sub_interrupt = 0xff;

	// the boot ROMs test the main/sub FIFOs, and expect them empty
	m_m2sfifo->clear();
	m_s2mfifo->clear();
	m_m2s_int_mode = 0;
	m_s2m_int_mode = 0;

	// the CPU core forgets a pending interrupt on reset
	m_main_int_active = 0;
	m_m2s_int_enable = 0;
	m_frame_int_enable = 0;
	m_s2m_int_enable = 0;
	m_gfx_int_enable = 0;
	m_gfx_request = 0;
	m_main_irq = false;
	m_maincpu->set_input_line(INPUT_LINE_IRQ0, CLEAR_LINE);

	// a reset abandons any mailbox handshake in progress
	m_mailbox_posted = false;
	m_mailbox_timeout->adjust(attotime::never);

	ide_hdd_device *hdd = m_ata->subdevice<ata_slot_device>("0")->subdevice<ide_hdd_device>("hdd");
	uint16_t *identify_device = hdd->identify_device_buffer();

	// Cobra expects these settings or the BIOS fails
	identify_device[51] = 0x0200;        /* 51: PIO data transfer cycle timing mode */
	identify_device[67] = 0x01e0;        /* 67: minimum PIO transfer cycle time without flow control */

	m_renderer->gfx_reset();
	m_gfx_swap_pending = false;

	m_pcm_fifo_pos = 0;
	m_pcm_fifo_count = 0;
	m_pcm_fifo_byte = 0;
	m_subcpu->ppc4xx_set_dma_request(0, ASSERT_LINE);
}

void cobra_state::cobra(machine_config &config)
{
	/* basic machine hardware */
	PPC603(config, m_maincpu, 100000000);      /* 603EV, 100? MHz */
	m_maincpu->set_bus_frequency(XTAL(66'666'700)); /* Multiplier 1.5, Bus = 66MHz, Core = 100MHz */
	m_maincpu->set_addrmap(AS_PROGRAM, &cobra_state::cobra_main_map);
	m_maincpu->set_vblank_int("screen", FUNC(cobra_state::cobra_vblank));

	PPC403GA(config, m_subcpu, 32000000);      /* 403GA, 33? MHz */
	m_subcpu->set_serial_clock(XTAL(7'372'800)); // set serial clock to 7.3728MHz to allow for JVS comm at 115200 baud
	m_subcpu->set_addrmap(AS_PROGRAM, &cobra_state::cobra_sub_map);

	// 604, 100? MHz.  It can execute several instructions at the same time, but the CPU core counts one cycle for
	// each of them.  Without making up for that, it can't keep up with the display: fights in Fighting Wu-Shu 2nd!
	// slow down.
	PPC604(config, m_gfxcpu, 100000000 * 3 / 2);
	m_gfxcpu->set_bus_frequency(XTAL(66'666'700));   /* Multiplier 1.5, Bus = 66MHz, Core = 100MHz */
	m_gfxcpu->set_addrmap(AS_PROGRAM, &cobra_state::cobra_gfx_map);

	config.set_maximum_quantum(attotime::from_hz(55005));

	PCI_BUS_LEGACY(config, m_legacy_pci, 0, 0);
	m_legacy_pci->set_device(0, FUNC(cobra_state::mpc106_pci_r), FUNC(cobra_state::mpc106_pci_w));

	ATA_INTERFACE(config, m_ata).options(ata_devices, "hdd", nullptr, true);
	m_ata->irq_handler().set(FUNC(cobra_state::ide_interrupt));

	/* video hardware */

	SCREEN(config, m_screen, SCREEN_TYPE_RASTER);
	// The boot ROMs of the GFX boards set 512x400 pixels out of 640x449.  The clock is unverified, but this is
	// 55.7 Hz: in a video of a real Fighting Wu-Shu 2nd!, something that takes 16 refreshes lasts 0.287 seconds,
	// and Racing Jam DX's clock counts 1/56 of a second for each refresh.
	// The picture starts at 40, 31 because of Racing Jam DX's K001604.
	m_screen->set_raw(XTAL(16'000'000), 640, 40, 512+40, 449, 31, 400+31);
	m_screen->set_screen_update(FUNC(cobra_state::screen_update_cobra));
	PALETTE(config, m_palette).set_format(palette_device::RGBx_888, 65536);

	SPEAKER(config, "speaker", 2).front();

	// the DSP mixes the RF5C400 with the music from the hard disk
	TMS57002(config, m_dasp, XTAL(16'934'400));     // clock unverified
	m_dasp->set_addrmap(AS_DATA, &cobra_state::dasp_map);
	m_dasp->set_run_in_stream(true);
	m_dasp->bio_callback().set([this] () { return (m_pcm_fifo_count != 0) ? 1 : 0; });
	m_dasp->add_route(0, "speaker", 1.0, 0);
	m_dasp->add_route(1, "speaker", 1.0, 1);
	// outputs 2 and 3 only have the music, at a fixed volume: not used here

	rf5c400_device &rfsnd(RF5C400(config, "rfsnd", XTAL(16'934'400)));
	rfsnd.set_addrmap(0, &cobra_state::rf5c400_map);
	rfsnd.set_detailed(true);
	rfsnd.add_route(0, m_dasp, 1.0, 0);
	rfsnd.add_route(1, m_dasp, 1.0, 1);
	rfsnd.add_route(2, m_dasp, 1.0, 2);
	rfsnd.add_route(3, m_dasp, 1.0, 3);

	M48T58(config, "m48t58");

	ADC1038(config, m_adc, 3'000'000);     // conversion clock unverified

	K001604(config, m_k001604);     // on the LAN board in Racing Jam DX
	m_k001604->set_palette(m_palette);

	KONPPC_JVS_HOST(config, m_jvs_host, 4000000);
	m_jvs_host->output_callback().set([this](uint8_t c) { m_subcpu->ppc4xx_spu_receive_byte(c); });
}

void cobra_state::bujutsu(machine_config &config)
{
	cobra(config);
	KONAMI_WINDY2_JVS_IO_2L12B_PANEL(config, "windy2_jvsio", m_jvs_host);
}

void racjamdx_state::racjamdx(machine_config &config)
{
	cobra(config);
	m_subcpu->set_addrmap(AS_PROGRAM, &racjamdx_state::racjamdx_sub_map);
	m_adc->set_input_callback(FUNC(racjamdx_state::adc_input));
	m_screen->set_visarea(40, 511+40, 31, 383+31);

	// There is another pair of speakers for the music: during a race it only comes from these.  The sound
	// options have a balance between SE and BGM for the two pairs, and Scale Check 1 and 2 to test them.
	// Their position is unverified.
	SPEAKER(config, "rear", 2).rear();

	// The volume setting is 20 by default, which is also what the volume controls are set to, instead of 63
	// as in the other game.  The amplifier must make up for it.
	// TODO: the sound goes through a Spatializer 3D stereo processor (nwk-tr.cpp has the response of the one on that board)
	m_dasp->reset_routes();
	m_dasp->add_route(0, "speaker", 2.2, 0);
	m_dasp->add_route(1, "speaker", 2.2, 1);
	m_dasp->add_route(2, "rear", 2.2, 0);
	m_dasp->add_route(3, "rear", 2.2, 1);
}

void racjamdx_state::machine_start()
{
	cobra_state::machine_start();

	save_item(NAME(m_wheel_motor));
	save_item(NAME(m_wheel_test_done));
	save_item(NAME(m_gear));
}

void racjamdx_state::machine_reset()
{
	cobra_state::machine_reset();

	// the game tests the wheel motor again
	m_wheel_test_done = false;

	m_gear = 0;

	// The game sets the clock to December 11, 1997, 21:00 if the year is before 97, so from 2000 on.  Give it a year
	// with the same days of the week, if there is one: 1998 for 2026.
	system_time now;
	machine().current_datetime(now);
	system_time::full_time const &time = now.local_time;
	if (time.year > 1999)
		m_m48t58->set_time(true, 1997 + ((time.year - 1997) % 28 % 3), time.month + 1, time.mday, time.weekday + 1, time.hour, time.minute, time.second);
}

void cobra_state::rf5c400_map(address_map& map)
{
	map(0x000000, 0xffffff).ram().share("rf5c400_ram");
}

void cobra_state::dasp_map(address_map& map)
{
	map(0x00000, 0xfffff).r(FUNC(cobra_state::dasp_pcm_r)).nopw();
}

/*****************************************************************************/

/*****************************************************************************/

void cobra_state::init_cobra()
{
	m_gfxfifo_in  = std::make_unique<cobra_fifo>(machine(),
								8192,
								"GFXFIFO_IN",
								GFXFIFO_IN_VERBOSE != 0,
								cobra_fifo::event_delegate(&cobra_state::gfxfifo_in_event_callback, this)
								);

	m_gfxfifo_out = std::make_unique<cobra_fifo>(machine(),
								8192,
								"GFXFIFO_OUT",
								GFXFIFO_OUT_VERBOSE != 0,
								cobra_fifo::event_delegate(&cobra_state::gfxfifo_out_event_callback, this)
								);

	m_m2sfifo     = std::make_unique<cobra_fifo>(machine(),
								2048,
								"M2SFIFO",
								M2SFIFO_VERBOSE != 0,
								cobra_fifo::event_delegate(&cobra_state::m2sfifo_event_callback, this)
								);

	m_s2mfifo     = std::make_unique<cobra_fifo>(machine(),
								2048,
								"S2MFIFO",
								S2MFIFO_VERBOSE != 0,
								cobra_fifo::event_delegate(&cobra_state::s2mfifo_event_callback, this)
								);

	m_maincpu->ppc_set_dcstore_callback(write32sm_delegate(*this, FUNC(cobra_state::main_cpu_dc_store)));

	m_gfxcpu->ppc_set_dcstore_callback(write32sm_delegate(*this, FUNC(cobra_state::gfx_cpu_dc_store)));

	m_subcpu->ppc4xx_set_dma_write_handler(0, write32sm_delegate(*this, FUNC(cobra_state::sub_sound_dma_w)), 0);
	m_subcpu->ppc4xx_spu_set_tx_handler(write8smo_delegate(*this, FUNC(cobra_state::sub_jvs_w)));


	m_comram[0] = make_unique_clear<uint32_t[]>(0x40000/4);
	m_comram[1] = make_unique_clear<uint32_t[]>(0x40000/4);

	m_comram_page = 0;

	// setup fake pagetable until we figure out what really maps there...
	//m_gfx_pagetable[0x80 / 8] = 0x800001001e0001a8U;
	m_gfx_pagetable[0x80 / 8] = 0x80000100200001a8U;        // should this map to 0x1e000000?
}

void cobra_state::init_bujutsu()
{
	init_cobra();

	// HACK: in fights the main CPU spends most of its time in the same delay
	// loop as Racing Jam DX's (see init_racjamdx), waiting for the GFX CPU:
	// each pass takes 15 cycles instead of 3 under the DRC only.
	m_maincpu->ppcdrc_add_hotspot(0x0000508c, 0xfc210032, 12);

	// at boot it waits for the GFX CPU, with a function call for each time it looks
	m_maincpu->ppcdrc_add_hotspot(0x000019e4, 0x48000381, 250);

	// the sub CPU's idle loop polls an empty queue until an interrupt comes;
	// let each pass take longer (still far less than the scheduling quantum)
	m_subcpu->ppcdrc_add_hotspot(0x8000259c, 0x4bfffffc, 250);

	// the same for the GFX CPU, that waits until the last picture is displayed
	m_gfxcpu->ppcdrc_add_hotspot(0x0003074c, 0x8939fff0, 250);

	// rom hacks for sub board...
	{
		uint32_t *rom = (uint32_t*)memregion("user2")->base();

		rom[0x62094 / 4] = 0x60000000;          // skip hardcheck()...
	}


	// rom hacks for gfx board...
	{
		int i;
		uint32_t sum = 0;

		uint32_t *rom = (uint32_t*)memregion("user3")->base();

		rom[(0x022d4^4) / 4] = 0x60000000;      // skip init_raster() for now ...

		// calculate the checksum of the patched rom...
		for (i=0; i < 0x20000/4; i++)
		{
			sum += (uint8_t)((rom[i] >> 24) & 0xff);
			sum += (uint8_t)((rom[i] >> 16) & 0xff);
			sum += (uint8_t)((rom[i] >>  8) & 0xff);
			sum += (uint8_t)((rom[i] >>  0) & 0xff);
		}

		rom[(0x0001fff0^4) / 4] = sum;
		rom[(0x0001fff4^4) / 4] = ~sum;
	}



	// fill in M48T58 data for now...
	{
		uint8_t *rom = (uint8_t*)memregion("m48t58")->base();
		rom[0x00] = 0x47;       // G
		rom[0x01] = 0x4e;       // N        // N = 2-player, Q = 1-player?
		rom[0x02] = 0x36;       // 6
		rom[0x03] = 0x34;       // 4
		rom[0x04] = 0x35;       // 5
		rom[0x05] = 0x00;
		rom[0x06] = 0x00;
		rom[0x07] = 0x00;

		rom[0x08] = 0x00;
		rom[0x09] = 0x00;
		rom[0x0a] = 0x4a;       // J
		rom[0x0b] = 0x41;       // A
		rom[0x0c] = 0x41;       // A
		rom[0x0d] = 0x00;

		// calculate checksum
		uint16_t sum = 0;
		for (int i=0; i < 14; i+=2)
		{
			sum += ((uint16_t)(rom[i]) << 8) | (rom[i+1]);
		}
		sum ^= 0xffff;

		rom[0x0e] = (uint8_t)(sum >> 8);
		rom[0x0f] = (uint8_t)(sum);
	}

	// hd patches
	// (gfx)
	// 0x18932c = 0x38600000                    skips check_one_scene()

	// (sub)
	// 0x2d3568 = 0x60000000 [0x4082001c]       skip IRQ fail

	// (main)
	// 0x5025ac = 0x60000000 [0x4082055c]       skip IRQ fail...

	m_has_psac = false;
}

void racjamdx_state::init_racjamdx()
{
	init_cobra();

	// HACK: the main CPU waits for the GFX CPU to free a command buffer by
	// polling it with a delay loop (fmul, frsp, bdnz 1000 times) in between,
	// most of its time in the race. This makes each pass of the loop take 15
	// cycles instead of 3 under the DRC only: it changes the timing, the
	// delay is five times longer.
	m_maincpu->ppcdrc_add_hotspot(0x00004b84, 0xfc210032, 12);

	// at boot it waits for the GFX CPU and for a transfer, with a function call for each time it looks
	m_maincpu->ppcdrc_add_hotspot(0x00001a60, 0x480004d1, 250);
	m_maincpu->ppcdrc_add_hotspot(0x0000e27c, 0x4bff3aa5, 250);

	// the GFX CPU waits until the last picture is displayed
	m_gfxcpu->ppcdrc_add_hotspot(0x0003c850, 0x897efff0, 250);

	// HACK: ROM hacks for sub board...
	{
		uint32_t *rom = (uint32_t*)memregion("user2")->base();

		rom[0x62094 / 4] = 0x60000000;          // skip hardcheck()...

		// calculate the checksum of the patched rom...
		uint32_t sum = 0;
		for (int i=0; i < 0x20000/4; i++)
		{
			sum += (uint8_t)((rom[(0x60000/4)+i] >> 24) & 0xff);
			sum += (uint8_t)((rom[(0x60000/4)+i] >> 16) & 0xff);
			sum += (uint8_t)((rom[(0x60000/4)+i] >>  8) & 0xff);
			sum += (uint8_t)((rom[(0x60000/4)+i] >>  0) & 0xff);
		}

		rom[(0x0007fff0^4) / 4] = ~sum;
		rom[(0x0007fff4^4) / 4] = sum;
	}


	// rom hacks for gfx board...
	{
		uint32_t sum = 0;

		uint32_t *rom = (uint32_t*)memregion("user3")->base();

		rom[(0x02448^4) / 4] = 0x60000000;      // skip init_raster() for now ...

		rom[(0x02438^4) / 4] = 0x60000000;      // awfully long delay loop (5000000 * 166)

		// calculate the checksum of the patched rom...
		for (int i = 0; i < 0x20000/4; i++)
		{
			sum += (uint8_t)((rom[i] >> 24) & 0xff);
			sum += (uint8_t)((rom[i] >> 16) & 0xff);
			sum += (uint8_t)((rom[i] >>  8) & 0xff);
			sum += (uint8_t)((rom[i] >>  0) & 0xff);
		}

		rom[(0x0001fff0^4) / 4] = sum;
		rom[(0x0001fff4^4) / 4] = ~sum;
	}


	// fill in M48T58 data for now...
	{
		uint8_t *rom = (uint8_t*)memregion("m48t58")->base();
		rom[0x00] = 0x47;       // G
		rom[0x01] = 0x59;       // Y
		rom[0x02] = 0x36;       // 6
		rom[0x03] = 0x37;       // 7
		rom[0x04] = 0x36;       // 6
		rom[0x05] = 0x00;
		rom[0x06] = 0x00;
		rom[0x07] = 0x00;

		// calculate checksum
		uint16_t sum = 0;
		for (int i=0; i < 14; i+=2)
		{
			sum += ((uint16_t)(rom[i]) << 8) | (rom[i+1]);
		}
		sum ^= 0xffff;

		rom[0x0e] = (uint8_t)(sum >> 8);
		rom[0x0f] = (uint8_t)(sum);
	}

	m_has_psac = true;
}

/*****************************************************************************/

ROM_START(bujutsu)
	ROM_REGION64_BE(0x80000, "user1", 0)        /* Main CPU program (PPC603) */
	ROM_LOAD("645a01.33d", 0x00000, 0x80000, CRC(cb1a8683) SHA1(77b7dece84dc17e9d63242347b7202e879b9a10e) )

	ROM_REGION32_BE(0x80000, "user2", 0)        /* Sub CPU program (PPC403) */
	ROM_LOAD("645a02.24r", 0x00000, 0x80000, CRC(7d1c31bd) SHA1(94907c4068a488a74b2fa9a486c832d380c5b184) )

	ROM_REGION64_BE(0x80000, "user3", 0)        /* Gfx CPU program (PPC604) */
	ROM_LOAD("645a03.u17", 0x00000, 0x80000, CRC(086abd0b) SHA1(24df439eb9828ed3842f43f5f4014a3fc746e1e3) )

	ROM_REGION(0x2000, "m48t58", ROMREGION_ERASE00)
	ROM_LOAD( "m48t58-70pc1.17l", 0x000000, 0x002000, NO_DUMP )

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE_READONLY( "645c04", 0, SHA1(c0aabe69f6eb4e4cf748d606ae50674297af6a04) )
ROM_END

ROM_START(racjamdx)
	ROM_REGION64_BE(0x80000, "user1", 0)        /* Main CPU program (PPC603) */
	ROM_LOAD( "676a01.33d", 0x000000, 0x080000, CRC(1e6238f1) SHA1(d55949d98e9e290ceb8c018ed60ca090ec16c9dd) )

	ROM_REGION32_BE(0x80000, "user2", 0)        /* Sub CPU program (PPC403) */
	ROM_LOAD( "676a02.24r", 0x000000, 0x080000, CRC(371978ed) SHA1(c83f0cf04204212db00588df91b32122f37900f8) )

	ROM_REGION64_BE(0x80000, "user3", 0)        /* Gfx CPU program (PPC604) */
	ROM_LOAD( "676a03.u17", 0x000000, 0x080000, CRC(66f77cbd) SHA1(f1c7e50dbbfcc27ac011cbbb8ad2fd376c2e9056) )

	ROM_REGION(0x2000, "m48t58", ROMREGION_ERASE00)
	ROM_LOAD( "m48t58-70pc1.17l", 0x000000, 0x002000, NO_DUMP )

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE_READONLY( "676a04", 0, SHA1(8e89d3e5099e871b99fccba13adaa3cf8a6b71f0) )
ROM_END

} // anonymous namespace


/*************************************************************************/

GAME( 1997, bujutsu,  0, bujutsu, cobra, cobra_state, init_bujutsu,  ROT0, "Konami", "Fighting Wu-Shu 2nd! (ver JAA)", MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND | MACHINE_IMPERFECT_TIMING )
GAME( 1997, racjamdx, 0, racjamdx, racjamdx, racjamdx_state, init_racjamdx, ROT0, "Konami", "Racing Jam DX", MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND | MACHINE_IMPERFECT_TIMING | MACHINE_NODEVICE_LAN )
