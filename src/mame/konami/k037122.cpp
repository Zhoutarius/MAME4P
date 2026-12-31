// license:BSD-3-Clause
// copyright-holders:Fabio Priuli,Acho A. Tang, R. Belmont
/*
Konami 037122

    This chip has CLUT, CRTC, Variable size single tilemap

    Color lookup table is 16 bit BRG format, total 8192 entries (256 color per each tile * 32 banks))

    Color format (4 byte (1x32bit word) per each color)
    Bits                              Description
    fedcba9876543210 fedcba9876543210
    ---------------- xxxxx----------- Blue
    ---------------- -----xxxxx------ Red
    ---------------- ----------xxxxxx Green
    --------x------- ---------------- Blending with the picture behind (the Voodoo's)
    ---------x------ ---------------- Weight of the picture behind (0: 2^-n, 1: 1 - 2^-n)
    ----------x----- ---------------- Set along with blending, except for black panels in NBA Play By Play, meaning unknown
    -----------xx--- ---------------- n
    -------------x-- ---------------- Weight of the tilemap (0: 2^-n, 1: 1 - 2^-n)
    --------------x- ---------------- Set by both Silent Scopes for every color, meaning unknown

    The weights are those of both Silent Scopes: their programs turn an opacity of 0 to 255 into one of nine codes with
    a table, and scale the color by opacity / (weight * 256 - 1), so that both together give the opacity they want.
    0: 0 (code 01001), 1-31: 1/8 (11110), 32-63: 1/4 (11100), 64-127: 1/2 (01011), 128-191: 3/4 (01101),
    192-223: 7/8 (01111), 224-255: 1 (11000). They use it for the edges and backgrounds of letters and for text boxes, NBA
    Play By Play for its score panels. Checked against a direct recording of a Silent Scope 2 board. Without the blending
    bit colors are solid, and pen 0 is always transparent.

    Tilemap can be rotated, zoomed, similar to K053936 "simple mode"
    Tilemap can be configured either as 256x64 tiles (2048x512 pixels) or 128x128 tiles (1024x1024 pixels), Each tile is 8bpp 8x8.

    Tile format (4 byte (1x32bit word) per each tile)
    Bits                              Description
    fedcba9876543210 fedcba9876543210
    --------x------- ---------------- Flip Y
    ---------x------ ---------------- Flip X
    ----------xxxxx- ---------------- CLUT Bank index (256 color granularity)
    ---------------- --xxxxxxxxxxxxxx Tile code (from character RAM, 8x8 pixel granularity (128 byte))

    Other bits unknown

    Register map
    00-0f Display timing
    10-17 Interrupts, line counter
    20-2f Scroll/ROZ register
    30-3f Control, etc

    Offset Bits                              Description
           fedcba9876543210 fedcba9876543210
    00     xxxxxxxxxxxxxxxx ---------------- Horizontal total pixels - 1
           ---------------- xxxxxxxxxxxxxxxx Horizontal sync width - 1
    04     xxxxxxxxxxxxxxxx ---------------- Horizontal front porch - 5
           ---------------- xxxxxxxxxxxxxxxx Horizontal back porch + 5
    08     xxxxxxxxxxxxxxxx ---------------- Vertical total pixels - 1
           ---------------- xxxxxxxxxxxxxxxx Vertical sync width - 1
    0c     xxxxxxxxxxxxxxxx ---------------- Vertical front porch + 1
           ---------------- xxxxxxxxxxxxxxxx Vertical back porch - 2
    10     xxxxxxxxxxxxxxxx ---------------- Raster interrupt every n + 1 lines (Silent Scope: 7)
           ---------------- xxxxxxxxxxxxxxxx Write: acknowledge the vblank interrupt
    14     xxxxxxxxxxxxxxxx ---------------- Write: acknowledge the raster interrupt
           ---------------- ------xxxxxxxxxx Read: line counter. It counts up from minus the total number of lines, from the start of
                                             the vertical sync, so the lines of the front porch come last (up to 0x3ff)
    20     sxxxxxxxxxxxxxxx ---------------- X counter starting value (12.4 fixed point)
           ---------------- sxxxxxxxxxxxxxxx Y counter starting value (12.4 fixed point)
           The X counter starts one pixel after the end of sync: the games write 1 less than the back porch
    24     sxxxxxxxxxxxxxxx ---------------- amount to add to the X counter after each line (4.12 fixed point)
           ---------------- sxxxxxxxxxxxxxxx amount to add to the Y counter after each line (4.12 fixed point)
    28     sxxxxxxxxxxxxxxx ---------------- amount to add to the X counter after each horizontal pixel (4.12 fixed point)
           ---------------- sxxxxxxxxxxxxxxx amount to add to the Y counter after each horizontal pixel (4.12 fixed point)
    30     ---------------x ---------------- Tilemap size
           ---------------0 ---------------- 128x128
           ---------------1 ---------------- 256x64
           -----x---------- ---------------- Raster interrupt enable
           ---------------- -------------xxx Character RAM bank
    34     ---------------- -------------x-- CLUT location
           ---------------- -------------0-- CLUT at 0x00000-0x08000
           ---------------- -------------1-- CLUT at 0x18000-0x20000
           ---------------x ---------------- Tilemap Y origin
           ---------------0 ---------------- Origin at tilemap center
           ---------------1 ---------------- Origin at 0

    Other bits/registers unknown, some registers are used

TODO:
    - verify and implement display timing registers
    - verify other unknown but used registers
*/

#include "emu.h"
#include "k037122.h"
#include "konami_helper.h"
#include "screen.h"

//#define VERBOSE 1
#include "logmacro.h"

#include <algorithm>


#define K037122_NUM_TILES       16384

DEFINE_DEVICE_TYPE(K037122, k037122_device, "k037122", "Konami 037122 2D Tilemap")

k037122_device::k037122_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, K037122, tag, owner, clock),
	device_video_interface(mconfig, *this),
	device_gfx_interface(mconfig, *this, nullptr, DEVICE_SELF),
	device_palette_interface(mconfig, *this),
	m_vblank_irq_cb(*this),
	m_raster_irq_cb(*this),
	m_tile_ram(nullptr),
	m_char_ram(nullptr),
	m_reg(nullptr)
{
}

//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void k037122_device::device_start()
{
	static const gfx_layout k037122_char_layout = {
			8, 8,
			K037122_NUM_TILES,
			8,
			{ 0,1,2,3,4,5,6,7 },
			{ 1*16, 0*16, 3*16, 2*16, 5*16, 4*16, 7*16, 6*16 },
			{ 0*128, 1*128, 2*128, 3*128, 4*128, 5*128, 6*128, 7*128 },
			8*128 };

	m_char_ram = make_unique_clear<uint32_t[]>(0x200000 / 4);
	m_tile_ram = make_unique_clear<uint32_t[]>(0x20000 / 4);
	m_reg = make_unique_clear<uint32_t[]>(0x400 / 4);

	m_tilemap_128 = &machine().tilemap().create(*this, tilemap_get_info_delegate(*this, FUNC(k037122_device::tile_info)), TILEMAP_SCAN_ROWS, 8, 8, 128, 128);
	m_tilemap_256 = &machine().tilemap().create(*this, tilemap_get_info_delegate(*this, FUNC(k037122_device::tile_info)), TILEMAP_SCAN_ROWS, 8, 8, 256, 64);

	m_tilemap_128->set_transparent_pen(0);
	m_tilemap_256->set_transparent_pen(0);

	set_gfx(0, std::make_unique<gfx_element>(this, k037122_char_layout, (uint8_t *)m_char_ram.get(), 0, entries() / 256, 0));

	m_raster_timer = timer_alloc(FUNC(k037122_device::raster_tick), this);

	save_pointer(NAME(m_reg), 0x400 / 4);
	save_pointer(NAME(m_char_ram), 0x200000 / 4);
	save_pointer(NAME(m_tile_ram), 0x20000 / 4);
	save_item(NAME(m_tilemap_base));
	save_item(NAME(m_palette_base));
	save_item(NAME(m_vblank_irq));
	save_item(NAME(m_raster_irq));
}

//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void k037122_device::device_reset()
{
	memset(m_char_ram.get(), 0, 0x200000);
	memset(m_tile_ram.get(), 0, 0x20000);
	memset(m_reg.get(), 0, 0x400);

	m_tilemap_base = 0;
	m_palette_base = 0;

	m_raster_timer->enable(false);
	set_vblank_irq(false);
	set_raster_irq(false);
}

/*****************************************************************************
    INTERRUPTS
*****************************************************************************/

void k037122_device::set_vblank_irq(bool state)
{
	m_vblank_irq = state;
	m_vblank_irq_cb(state ? ASSERT_LINE : CLEAR_LINE);
}

void k037122_device::set_raster_irq(bool state)
{
	m_raster_irq = state;
	m_raster_irq_cb(state ? ASSERT_LINE : CLEAR_LINE);
}

// start of the vertical sync; the interrupt stays until the program acknowledges it
void k037122_device::vsync_w(int state)
{
	if (state)
		set_vblank_irq(true);
}

void k037122_device::restart_raster_timer()
{
	int const lines = (m_reg[0x10/4] >> 16) + 1;
	int const height = screen().height();

	// whole frames can only be waited for in one go, the time until a line is never more than one
	m_raster_timer->adjust(screen().time_until_pos((screen().vpos() + lines) % height, 0) + screen().frame_period() * ((lines - 1) / height));
}

TIMER_CALLBACK_MEMBER(k037122_device::raster_tick)
{
	// the divider only runs while someone wants to hear from it
	if (BIT(m_reg[0x30/4], 16 + 10))
	{
		set_raster_irq(true);
		restart_raster_timer();
	}
}

uint32_t k037122_device::line_counter()
{
	int const height = screen().height();
	int const sync = (m_reg[0x08/4] & 0xffff) + 1;

	// line 0 of the screen is the first one after the sync
	return ((screen().vpos() + sync) % height - height) & 0x3ff;
}

/*****************************************************************************
    DEVICE HANDLERS
*****************************************************************************/

TILE_GET_INFO_MEMBER(k037122_device::tile_info)
{
	uint32_t const val = m_tile_ram[tile_index + (m_tilemap_base / 4)];
	uint32_t const color = (val >> 17) & 0x1f;
	uint32_t const tile = val & 0x3fff;
	int flags = 0;

	if (BIT(val, 22))
		flags |= TILE_FLIPX;
	if (BIT(val, 23))
		flags |= TILE_FLIPY;

	tileinfo.set(0, tile, color, flags);
}


void k037122_device::tile_draw( screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect )
{
	const rectangle &visarea = screen.visible_area();

	int16_t const scrollx = m_reg[0x8] >> 16;
	int16_t scrolly = m_reg[0x8] & 0xffff;

	int16_t const incxx = m_reg[0xa] >> 16;
	int16_t const incxy = m_reg[0xa] & 0xffff;
	int16_t const incyx = m_reg[0x9] >> 16;
	int16_t const incyy = m_reg[0x9] & 0xffff;

	// the counters are a pixel behind
	int32_t const startx = ((int32_t)(scrollx) << 12) - ((int32_t)(incxx) << 4);

	if (!m_tile_bitmap.valid() || m_tile_bitmap.width() < bitmap.width() || m_tile_bitmap.height() < bitmap.height())
		m_tile_bitmap.allocate(bitmap.width(), bitmap.height());
	m_tile_bitmap.fill(NO_PIXEL, cliprect);

	if (m_reg[0xc] & 0x10000)
	{
		if ((m_reg[0xd] & 0x10000) == 0)
			scrolly -= 0x2000;

		m_tilemap_128->set_scrolldx(visarea.min_x, visarea.min_x);
		m_tilemap_128->set_scrolldy(visarea.min_y, visarea.min_y);

		m_tilemap_128->draw_roz(screen, m_tile_bitmap, cliprect, startx, ((int32_t)(scrolly) << 12) - ((int32_t)(incxy) << 4),
			(int32_t)(incxx) << 4, (int32_t)(incxy) << 4, (int32_t)(incyx) << 4, (int32_t)(incyy) << 4,
			false, 0, 0);
	}
	else
	{
		if ((m_reg[0xd] & 0x10000) == 0)
			scrolly -= 0x1000;

		m_tilemap_256->set_scrolldx(visarea.min_x, visarea.min_x);
		m_tilemap_256->set_scrolldy(visarea.min_y, visarea.min_y);

		m_tilemap_256->draw_roz(screen, m_tile_bitmap, cliprect, startx, ((int32_t)(scrolly) << 12) - ((int32_t)(incxy) << 4),
			(int32_t)(incxx) << 4, (int32_t)(incxy) << 4, (int32_t)(incyx) << 4, (int32_t)(incyy) << 4,
			false, 0, 0);
	}

	// every color says how it mixes with the picture behind
	uint32_t const *const clut = &m_tile_ram[m_palette_base / 4];
	pen_t const *const pens = this->pens();
	for (int y = cliprect.min_y; y <= cliprect.max_y; y++)
	{
		uint16_t const *const src = &m_tile_bitmap.pix(y);
		uint32_t *const dst = &bitmap.pix(y);
		for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
		{
			if (src[x] == NO_PIXEL)
				continue;

			rgb_t const color = pens[src[x]];
			uint32_t const attr = clut[src[x]] >> 16;
			if (!BIT(attr, 7))
			{
				dst[x] = color;
				continue;
			}

			// in eighths
			int const small = 8 >> BIT(attr, 3, 2);
			int const front = BIT(attr, 2) ? (8 - small) : small;
			int const back = BIT(attr, 6) ? (8 - small) : small;
			rgb_t const behind = dst[x];
			dst[x] = rgb_t(
					std::min((color.r() * front + behind.r() * back) >> 3, 255),
					std::min((color.g() * front + behind.g() * back) >> 3, 255),
					std::min((color.b() * front + behind.b() * back) >> 3, 255));
		}
	}
}

uint32_t k037122_device::sram_r(offs_t offset)
{
	return m_tile_ram[offset];
}

void k037122_device::sram_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	COMBINE_DATA(m_tile_ram.get() + offset);

	uint32_t const address = offset * 4;

	if (address >= m_palette_base && address < m_palette_base + 0x8000)
	{
		uint32_t const color = (address - m_palette_base) / 4;
		set_pen_color(color, pal5bit(data >> 6), pal6bit(data >> 0), pal5bit(data >> 11));
	}

	if (address >= m_tilemap_base && address < m_tilemap_base + 0x10000)
	{
		m_tilemap_128->mark_tile_dirty((address - m_tilemap_base) / 4);
		m_tilemap_256->mark_tile_dirty((address - m_tilemap_base) / 4);
	}
}


uint32_t k037122_device::char_r(offs_t offset)
{
	uint32_t const bank = m_reg[0x30 / 4] & 0x7;

	return m_char_ram[offset + (bank * (0x40000 / 4))];
}

void k037122_device::char_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	uint32_t const bank = m_reg[0x30 / 4] & 0x7;
	uint32_t const addr = offset + (bank * (0x40000/4));

	COMBINE_DATA(m_char_ram.get() + addr);
	gfx(0)->mark_dirty(addr / 32);
}

uint32_t k037122_device::reg_r(offs_t offset)
{
	switch (offset)
	{
		case 0x14/4:
			return (m_reg[offset] & 0xffff0000) | line_counter();
	}
	return m_reg[offset];
}

void k037122_device::reg_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	if (offset == 0x34/4 && ACCESSING_BITS_0_15)
	{
		uint32_t const palette_base = BIT(data, 2) ? 0x18000 : 0x00000;

		// tilemap is at 0x00000 unless CLUT is there
		uint32_t const tilemap_base = BIT(data, 2) ? 0x00000 : 0x08000;

		if (palette_base != m_palette_base)
		{
			m_palette_base = palette_base;

			// update all colors since palette moved
			for (auto p = 0; p < entries(); p++)
			{
				uint32_t const color = m_tile_ram[(m_palette_base / 4) + p];
				set_pen_color(p, pal5bit(color >> 6), pal6bit(color >> 0), pal5bit(color >> 11));
			}
		}

		if (tilemap_base != m_tilemap_base)
		{
			m_tilemap_128->mark_all_dirty();
			m_tilemap_256->mark_all_dirty();
			m_tilemap_base = tilemap_base;
		}
	}

	COMBINE_DATA(m_reg.get() + offset);

	switch (offset)
	{
		case 0x10/4:
			if (ACCESSING_BITS_0_15 && m_vblank_irq)
				set_vblank_irq(false);
			break;

		case 0x14/4:
			if (ACCESSING_BITS_16_31 && m_raster_irq)
				set_raster_irq(false);
			break;

		case 0x30/4:
			if (ACCESSING_BITS_16_31)
			{
				if (!BIT(data, 16 + 10))
				{
					if (m_raster_irq)
						set_raster_irq(false);
				}
				else if (!m_raster_timer->enabled())
					restart_raster_timer();
			}
			break;
	}
}
