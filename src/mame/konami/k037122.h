// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Acho A. Tang, R. Belmont
#ifndef MAME_KONAMI_K037122_H
#define MAME_KONAMI_K037122_H
#pragma once

#include "tilemap.h"

class k037122_device : public device_t,
						public device_video_interface,
						public device_gfx_interface,
						public device_palette_interface
{
public:
	static constexpr feature_type imperfect_features() { return feature::GRAPHICS; } // unimplemented tilemap ROZ, scroll registers

	k037122_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	auto vblank_irq_callback() { return m_vblank_irq_cb.bind(); }
	auto raster_irq_callback() { return m_raster_irq_cb.bind(); }

	void tile_draw( screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect );
	uint32_t sram_r(offs_t offset);
	void sram_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t char_r(offs_t offset);
	void char_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t reg_r(offs_t offset);
	void reg_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);

	void vsync_w(int state);

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_palette_interface impleemntations
	virtual uint32_t palette_entries() const noexcept override { return 8192; }

private:
	devcb_write_line m_vblank_irq_cb;
	devcb_write_line m_raster_irq_cb;

	// internal state
	tilemap_t* m_tilemap_128 = nullptr;
	tilemap_t* m_tilemap_256 = nullptr;

	static constexpr uint16_t NO_PIXEL = 0xffff;
	bitmap_ind16 m_tile_bitmap;

	uint32_t m_palette_base = 0;
	uint32_t m_tilemap_base = 0;

	emu_timer *m_raster_timer = nullptr;
	bool m_vblank_irq = false;
	bool m_raster_irq = false;

	std::unique_ptr<uint32_t[]>       m_tile_ram;
	std::unique_ptr<uint32_t[]>       m_char_ram;
	std::unique_ptr<uint32_t[]>       m_reg;

	TILE_GET_INFO_MEMBER(tile_info);

	TIMER_CALLBACK_MEMBER(raster_tick);
	void restart_raster_timer();
	void set_vblank_irq(bool state);
	void set_raster_irq(bool state);
	uint32_t line_counter();
};

DECLARE_DEVICE_TYPE(K037122, k037122_device)

#endif // MAME_KONAMI_K037122_H
