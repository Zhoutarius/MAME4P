// license:BSD-3-Clause
// copyright-holders:Steve Ellenoff,R. Belmont,Ryan Holtz
/*****************************************************************************
 *
 *   arm11.cpp
 *   Portable CPU Emulator for 26/32-bit ARM v1/v2/v3/v4/v5 (including v5TE and v5TDMI)
 *   There is stub v6 support, which will be expanded in the future.
 *
 *   Emulation by R. Belmont, Ryan Holtz, and Steve Ellenoff
 *   Thumb, DSP, 26-bit, and MMU support and many bugfixes by R. Belmont and Ryan Holtz.
 *
 *  This work is based on:
 *  #1) 'Atmel Corporation ARM7TDMI (Thumb) Datasheet - January 1999'
 *  #2) Arm 2/3/6 emulator By Bryan McPhail (bmcphail@tendril.co.uk) and Phil Stroffolino (MAME CORE 0.76)
 *  #3) The ARM Architecture Reference Manual v3, v4, and v5
 *
 *****************************************************************************/

/******************************************************************************
 *  Notes:

    ** This is a plain vanilla implementation of an ARM7 cpu which incorporates my ARM7 core.
       It can be used as is, or used to demonstrate how to utilize the arm7 core to create a cpu
       that uses the core, since there are numerous different mcu packages that incorporate an arm7 core.

       See the notes in the arm7core.inc file itself regarding issues/limitations of the arm7 core.
    **

TODO:
- Cleanups

*****************************************************************************/

#include "emu.h"
#include "arm11.h"

#include "arm11core.h"   //include arm7 core
#include "arm11fe.h"
#include "arm11help.h"

#include "debug/debugcon.h"
#include "debugger.h"
#include "emuopts.h"

#include <algorithm>
#include <cassert>

#define LOG_MMU             (1U << 1)
#define LOG_DSP             (1U << 2)
#define LOG_COPRO_READS     (1U << 3)
#define LOG_COPRO_WRITES    (1U << 4)
#define LOG_COPRO_UNKNOWN   (1U << 5)
#define LOG_COPRO_RESERVED  (1U << 6)
#define LOG_TLB             (1U << 7)
#define LOG_TLB_MISS        (1U << 8)
#define LOG_PREFETCH        (1U << 9)
#define LOG_MODE            (1U << 10)

#define VERBOSE             (0) // (LOG_COPRO_READS | LOG_COPRO_WRITES | LOG_COPRO_UNKNOWN | LOG_COPRO_RESERVED)
#include "logmacro.h"

namespace {

// the recompiler's code cache: the code of a large OS with its hash tables; only what is touched is resident
constexpr size_t DRC_CACHE_SIZE = 128 * 1024 * 1024;

} // anonymous namespace


DEFINE_DEVICE_TYPE(ARM11,        arm11_cpu_device,        "arm11",        "ARM11")
DEFINE_DEVICE_TYPE(ARM1176JZF_S, arm1176jzf_s_cpu_device, "arm1176jzf_s", "ARM1176JZF-S")

armv6_cpu_device::armv6_cpu_device(
		const machine_config &mconfig,
		device_type type,
		const char *tag, device_t *owner,
		uint32_t clock,
		uint8_t archRev,
		uint32_t archFlags,
		endianness_t endianness,
		address_map_constructor internal_map)
	: cpu_device(mconfig, type, tag, owner, clock)
	, device_vtlb_interface(mconfig, *this, AS_PROGRAM)
	, m_program_config("program", endianness, 32, (archFlags & ARCHFLAG_ONLY26) ? 26 : 32, 0, (archFlags & ARCHFLAG_ONLY26) ? 26 : 32, 12, internal_map)
	, m_core(nullptr)
	, m_r(nullptr)
	, m_insn_prefetch_depth(3)
	, m_insn_prefetch_count(0)
	, m_insn_prefetch_index(0)
	, m_prefetch_word0_shift(endianness == ENDIANNESS_LITTLE ? 0 : 16)
	, m_prefetch_word1_shift(endianness == ENDIANNESS_LITTLE ? 16 : 0)
	, m_tlb_log(0)
	, m_actual_log(0)
	, m_pendingIrq(false)
	, m_pendingFiq(false)
	, m_pendingAbtD(false)
	, m_pendingAddrExc(false)
	, m_pendingAbtP(false)
	, m_pendingUnd(false)
	, m_pendingSwi(false)
	, m_pending_interrupt(false)
	, m_endian(endianness)
	, m_control(0)
	, m_tlbBase(0)
	, m_tlb_base_mask(0)
	, m_faultAddress(0)
	, m_fcsePID(0)
	, m_pid_offset(0)
	, m_domainAccessControl(0)
	, m_archRev(archRev)
	, m_archFlags(archFlags)
	, m_vectorbase(0)
	, m_fetch_shadow_start(1)
	, m_fetch_shadow_end(0)
	, m_pc(0)
	, m_isdrc(false)
	, m_drcuml(*this, DRC_CACHE_SIZE)
	, m_drcoptions(DRC_COMPATIBLE_OPTIONS)
	, m_drc_generate(0)
	, m_drc_opt(0)
	, m_drc_tlb(nullptr)
	, m_drc_tlb_size(DRC_TLB_SIZE)
	, m_drc_tlb_base(nullptr)
	, m_drc_control_next(~offs_t(0))
	, m_drc_control_words{ 0, 0 }
	, m_drc_prefetched(false)
	, m_drc_cache_dirty(true)
	, m_drc_fastram_stale(true)
	, m_fastram_select(0)
	, m_drc_hotspot_select(0)
	, m_entry(nullptr)
	, m_entry_exact(nullptr)
	, m_nocode(nullptr)
	, m_nocode_verify(nullptr)
	, m_nocode_window(nullptr)
	, m_nocode_verify_window(nullptr)
	, m_nocode_miss(nullptr)
	, m_nocode_exact(nullptr)
	, m_nocode_literal(nullptr)
	, m_out_of_cycles(nullptr)
	, m_out_of_cycles_window(nullptr)
	, m_resync(nullptr)
	, m_resync_window(nullptr)
	, m_resync_next(nullptr)
	, m_resync_next_window(nullptr)
	, m_slice_exact(nullptr)
	, m_shift_reg{ }
	, m_read8{ }
	, m_read16{ }
	, m_read32{ }
	, m_write8{ }
	, m_write16{ }
	, m_write32{ }
	, m_access_miss{ }
{
	m_faultStatus[0] = 0;
	m_faultStatus[1] = 0;
	std::fill_n(&m_decoded_access_control[0], 16, 0);

	// pages the MMU walk has translated, with the permissions of both privilege levels; replaced round-robin
	set_vtlb_dynamic_entries(1024);
	set_vtlb_saved(false);     // a cache of the page table walks

	uint32_t arch = ARM9_COPRO_ID_ARCH_V4;
	if (m_archFlags & ARCHFLAG_T)
	{
		arch = ARM9_COPRO_ID_ARCH_V4T;
	}

	m_copro_id = ARM9_COPRO_ID_MFR_ARM | arch | ARM9_COPRO_ID_PART_GENERICARM7;

	std::fill_n(&m_insn_prefetch_buffer[0], 3, 0);
	std::fill_n(&m_insn_prefetch_address[0], 3, 0);
	std::fill_n(&m_insn_prefetch_valid[0], 3, false);
}

armv6_cpu_device::~armv6_cpu_device()
{
}

arm11_cpu_device::arm11_cpu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: arm11_cpu_device(mconfig, ARM11, tag, owner, clock, 6, ARCHFLAG_T | ARCHFLAG_E | ARCHFLAG_K, ENDIANNESS_LITTLE)
{
}


arm11_cpu_device::arm11_cpu_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint8_t archRev, uint32_t archFlags, endianness_t endianness)
	: armv6_cpu_device(mconfig, type, tag, owner, clock, archRev, archFlags, endianness)
{
	uint32_t arch = ARM9_COPRO_ID_ARCH_V6;

	m_copro_id = ARM9_COPRO_ID_MFR_ARM | arch | (0xB00 << 4);
}

arm1176jzf_s_cpu_device::arm1176jzf_s_cpu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: arm11_cpu_device(mconfig, ARM1176JZF_S, tag, owner, clock, 6, ARCHFLAG_T | ARCHFLAG_E | ARCHFLAG_K, ENDIANNESS_LITTLE)
{
	m_copro_id = ARM9_COPRO_ID_MFR_ARM
			   | ARM9_COPRO_ID_SPEC_REV0
			   | ARM9_COPRO_ID_ARCH_CPUID
			   | ARM9_COPRO_ID_PART_ARM1176JZF_S
			   | ARM9_COPRO_ID_STEP_ARM1176JZF_S_R0P7;
}

device_memory_interface::space_config_vector armv6_cpu_device::memory_space_config() const
{
	return space_config_vector {
		std::make_pair(AS_PROGRAM, &m_program_config)
	};
}

void armv6_cpu_device::update_reg_ptr()
{
	// register bank index for the recompiler: USR 0, FIQ 1, IRQ 2, SVC 3, ABT 4, UND 5, SYS 6
	static constexpr uint8_t BANK[16] = { 0, 1, 2, 3, 0, 0, 0, 4, 0, 0, 0, 5, 0, 0, 0, 6 };

	m_reg_group = sRegisterTable[GET_MODE];
	m_core->mode = (BANK[GET_MODE] << 2) | (T_IS_SET(GET_CPSR) ? 2 : 0) | (MODE32 ? 0 : 1);
}

uint32_t armv6_cpu_device::vector_base() const
{
	return m_vectorbase | ((COPRO_CTRL & COPRO_CTRL_INTVEC_ADJUST) ? 0xffff0000 : 0);
}

void armv6_cpu_device::set_fetch_shadow(offs_t start, offs_t end)
{
	m_fetch_shadow_start = start;
	m_fetch_shadow_end = end;
	m_drc_cache_dirty = true;       // the recompiler compiles the words in
}

void armv6_cpu_device::set_cpsr(uint32_t val)
{
	uint32_t const old_cpsr = GET_CPSR;
	uint8_t old_mode = old_cpsr & MODE_FLAG;
	bool call_hook = false;

	if (m_archFlags & ARCHFLAG_ONLY26)
	{
		val &= ~(uint32_t(0x10) | T_MASK);   // the 32-bit modes and Thumb do not exist
	}

	static constexpr uint16_t VALID_MODES =
			(1 << eARM7_MODE_USER) | (1 << eARM7_MODE_FIQ) | (1 << eARM7_MODE_IRQ) | (1 << eARM7_MODE_SVC) |
			(1 << eARM7_MODE_ABT) | (1 << eARM7_MODE_UND) | (1 << eARM7_MODE_SYS);
	if (!BIT(VALID_MODES, val & MODE_FLAG))
	{
		LOGMASKED(LOG_MODE, "%08x: attempt to set invalid CPSR mode %02x (CPSR %08x), ignored\n", m_r[eR15], val & 0x1f, m_r[eCPSR]);
		val = (val & ~uint32_t(0x1f)) | (m_r[eCPSR] & 0x1f);
	}
	if (m_archFlags & ARCHFLAG_MODE26)
	{
		if ((val & 0x10) != (m_r[eCPSR] & 0x10))
		{
			if (val & 0x10)
			{
				// 26 -> 32
				val = (val & 0x0FFFFF3F) | (m_r[eR15] & 0xF0000000) /* N Z C V */ | ((m_r[eR15] & 0x0C000000) >> (26 - 6)) /* I F */;
				m_r[eR15] = m_r[eR15] & 0x03FFFFFC;
			}
			else
			{
				// 32 -> 26
				m_r[eR15] = (m_r[eR15] & 0x03FFFFFC) /* PC */ | (val & 0xF0000000) /* N Z C V */ | ((val & 0x000000C0) << (26 - 6)) /* I F */ | (val & 0x00000003) /* M1 M0 */;
			}
			call_hook = true;
		}
		else
		{
			if (!(val & 0x10))
			{
				// mirror bits in pc, the mode bits too
				m_r[eR15] = (m_r[eR15] & 0x03FFFFFC) | (val & 0xF0000000) /* N Z C V */ | ((val & 0x000000C0) << (26 - 6)) /* I F */ | (val & 0x00000003) /* M1 M0 */;
			}
		}
	}
	else
	{
		val |= 0x10; // force valid mode
	}
	if ((val & T_MASK) != (m_r[eCPSR] & T_MASK))
		call_hook = true;
	m_r[eCPSR] = val;
	if ((val ^ old_cpsr) & 0x200)
		drc_tlb_flush();    // E: the data TLB serves little-endian data only
	if ((GET_CPSR & MODE_FLAG) != old_mode)
	{
		if ((GET_CPSR & MODE_FLAG) == eARM7_MODE_USER || old_mode == eARM7_MODE_USER)
			call_hook = true;
	}
	if ((val ^ old_cpsr) & (MODE_FLAG | T_MASK | SR_MODE32))
		update_reg_ptr();
	if (call_hook)
		debugger_privilege_hook();
}


/**************************************************************************
 * ARM TLB IMPLEMENTATION
 **************************************************************************/

enum
{
	TLB_COARSE = 0,
	TLB_FINE
};

enum
{
	FAULT_NONE = 0,
	FAULT_DOMAIN,
	FAULT_PERMISSION
};


// COARSE, desc_level1, vaddr
uint32_t armv6_cpu_device::get_lvl2_desc_from_page_table( uint32_t granularity, uint32_t first_desc, uint32_t vaddr )
{
	uint32_t desc_lvl2 = vaddr;

	switch( granularity )
	{
		case TLB_COARSE:
			desc_lvl2 = (first_desc & COPRO_TLB_CFLD_ADDR_MASK) | ((vaddr & COPRO_TLB_VADDR_CSLTI_MASK) >> COPRO_TLB_VADDR_CSLTI_MASK_SHIFT);
			if (m_tlb_log)
				LOGMASKED(LOG_TLB, "%s: get_lvl2_desc_from_page_table: coarse descriptor, lvl2 address is %08x\n", machine().describe_context(), desc_lvl2);
			break;
		case TLB_FINE:
			desc_lvl2 = (first_desc & COPRO_TLB_FPTB_ADDR_MASK) | ((vaddr & COPRO_TLB_VADDR_FSLTI_MASK) >> COPRO_TLB_VADDR_FSLTI_MASK_SHIFT);
			if (m_tlb_log)
				LOGMASKED(LOG_TLB, "%s: get_lvl2_desc_from_page_table: fine descriptor, lvl2 address is %08x\n", machine().describe_context(), desc_lvl2);
			break;
		default:
			// We shouldn't be here
			LOGMASKED(LOG_MMU, "ARM7: Attempting to get second-level TLB descriptor of invalid granularity (%d)\n", granularity);
			break;
	}

	return m_program->read_dword( desc_lvl2 );
}


int armv6_cpu_device::detect_fault(int desc_lvl1, int ap, int flags)
{
	switch (m_decoded_access_control[(desc_lvl1 >> 5) & 0xf])
	{
		case 0 : // "No access - Any access generates a domain fault"
		{
			return FAULT_DOMAIN;
		}
		case 1 : // "Client - Accesses are checked against the access permission bits in the section or page descriptor"
		{
			if ((ap & 3) == 3)
			{
				return FAULT_NONE;
			}
			else if (ap & 2)
			{
				if (((m_r[eCPSR] & MODE_FLAG) == eARM7_MODE_USER) && (flags & ARM7_TLB_WRITE))
				{
					return FAULT_PERMISSION;
				}
			}
			else if (ap & 1)
			{
				if ((m_r[eCPSR] & MODE_FLAG) == eARM7_MODE_USER)
				{
					return FAULT_PERMISSION;
				}
			}
			else
			{
				int s = (m_control & COPRO_CTRL_SYSTEM) ? 1 : 0;
				int r = (m_control & COPRO_CTRL_ROM) ? 1 : 0;
				if (s == 0)
				{
					if (r == 0) // "Any access generates a permission fault"
					{
						return FAULT_PERMISSION;
					}
					else // "Any write generates a permission fault"
					{
						if (flags & ARM7_TLB_WRITE)
						{
							return FAULT_PERMISSION;
						}
					}
				}
				else
				{
					if (r == 0) // "Only Supervisor read permitted"
					{
						if (((m_r[eCPSR] & MODE_FLAG) == eARM7_MODE_USER) || (flags & ARM7_TLB_WRITE))
						{
							return FAULT_PERMISSION;
						}
					}
					else // "Reserved" -> assume same behaviour as S=0/R=0 case
					{
						return FAULT_PERMISSION;
					}
				}
			}
		}
		break;
		case 2 : // "Reserved - Reserved. Currently behaves like the no access mode"
		{
			return FAULT_DOMAIN;
		}
		case 3 : // "Manager - Accesses are not checked against the access permission bits so a permission fault cannot be generated"
		{
			return FAULT_NONE;
		}
	}
	return FAULT_NONE;
}

uint32_t armv6_cpu_device::get_fault_from_permissions(const uint8_t access, const uint8_t domain, const uint8_t type, int flags, bool user)
{
	const uint8_t domain_bits = m_decoded_access_control[domain];
	switch (domain_bits)
	{
		case COPRO_DOMAIN_NO_ACCESS:
			if (type == COPRO_TLB_TYPE_SECTION)
				return (domain << 4) | COPRO_FAULT_DOMAIN_SECTION;
			return (domain << 4) | COPRO_FAULT_DOMAIN_PAGE;
		case COPRO_DOMAIN_CLIENT:
		{
			switch (access)
			{
				case 0: // Check System/ROM bit
				{
					const uint32_t sr = (COPRO_CTRL >> COPRO_CTRL_SYSTEM_SHIFT) & 3;
					switch (sr)
					{
						case 0: // No Access
							if (type == COPRO_TLB_TYPE_SECTION)
								return (domain << 4) | COPRO_FAULT_PERM_SECTION;
							return (domain << 4) | COPRO_FAULT_PERM_PAGE;
						case 1: // No User Access, Read-Only System Access
							if (user || (flags & ARM7_TLB_WRITE))
							{
								if (type == COPRO_TLB_TYPE_SECTION)
									return (domain << 4) | COPRO_FAULT_PERM_SECTION;
								return (domain << 4) | COPRO_FAULT_PERM_PAGE;
							}
							return COPRO_FAULT_NONE;
						case 2: // Read-Only Access
							if (flags & ARM7_TLB_WRITE)
							{
								if (type == COPRO_TLB_TYPE_SECTION)
									return (domain << 4) | COPRO_FAULT_PERM_SECTION;
								return (domain << 4) | COPRO_FAULT_PERM_PAGE;
							}
							return COPRO_FAULT_NONE;
						case 3: // Unpredictable Access
							LOGMASKED(LOG_MMU, "%s: get_fault_from_permissions: Unpredictable access permissions (AP bits are 0, SR bits are 3).", machine().describe_context());
							return COPRO_FAULT_NONE;
					}
					return COPRO_FAULT_NONE;
				}
				case 1: // No User Access
					if (!user)
						return COPRO_FAULT_NONE;
					if (type == COPRO_TLB_TYPE_SECTION)
						return (domain << 4) | COPRO_FAULT_PERM_SECTION;
					return (domain << 4) | COPRO_FAULT_PERM_PAGE;
				case 2: // Read-Only User Access
					if (!user || (flags & ARM7_TLB_READ))
						return COPRO_FAULT_NONE;
					if (type == COPRO_TLB_TYPE_SECTION)
						return (domain << 4) | COPRO_FAULT_PERM_SECTION;
					return (domain << 4) | COPRO_FAULT_PERM_PAGE;
				case 3: // Full Access
					return COPRO_FAULT_NONE;
			}
			return COPRO_FAULT_NONE;
		}
		case COPRO_DOMAIN_RESV:
			LOGMASKED(LOG_MMU, "%s: get_fault_from_permissions: Domain type marked as Reserved.\n", machine().describe_context());
			return COPRO_FAULT_NONE;
		default:
			return COPRO_FAULT_NONE;
	}
}

bool armv6_cpu_device::page_table_finish_translation(offs_t &vaddr, const uint8_t type, const uint32_t lvl1, const uint32_t lvl2, const int flags, const uint32_t lvl1a, const uint32_t lvl2a)
{
	const uint8_t domain = (uint8_t)(lvl1 >> 5) & 0xF;
	uint8_t access = 0;         // AP bits for the subpage being accessed
	uint8_t access_all = 0;     // every AP field in the descriptor
	switch (type)
	{
		case COPRO_TLB_TYPE_SECTION:
			access = (uint8_t)((lvl2 >> 10) & 3);
			access_all = access;
			break;
		case COPRO_TLB_TYPE_LARGE:
		{
			const uint8_t subpage_shift = 4 + (uint8_t)((vaddr >> 13) & 6);
			access = (uint8_t)((lvl2 >> subpage_shift) & 3);
			access_all = (uint8_t)((lvl2 >> 4) & 0xff);
			break;
		}

		case COPRO_TLB_TYPE_SMALL:
		{
			const uint8_t subpage_shift = 4 + (uint8_t)((vaddr >> 9) & 6);
			access = (uint8_t)((lvl2 >> subpage_shift) & 3);
			access_all = (uint8_t)((lvl2 >> 4) & 0xff);
			break;
		}

		case COPRO_TLB_TYPE_TINY:
			access = (uint8_t)((lvl2 >> 4) & 3);
			access_all = access;
			break;
	}

	const uint32_t access_result = get_fault_from_permissions(access, domain, type, flags, GET_MODE == eARM7_MODE_USER);
	if (access_result != 0)
	{
		if (flags & ARM7_TLB_ABORT_P)
		{
			LOGMASKED(LOG_MMU, "ARM7: Page walk, Potential prefetch abort, vaddr = %08x, lvl1A = %08x, lvl1D = %08x, lvl2A = %08x, lvl2D = %08x\n", vaddr, lvl1a, lvl1, lvl2a, lvl2);
		}
		else if (flags & ARM7_TLB_ABORT_D)
		{
			LOGMASKED(LOG_MMU, "ARM7: Page walk, Data abort, vaddr = %08x, lvl1A = %08x, lvl1D = %08x, lvl2A = %08x, lvl2D = %08x\n", vaddr, lvl1a, lvl1, lvl2a, lvl2);
			LOGMASKED(LOG_MMU, "access: %d, domain: %d, type: %d\n", access, domain, type);
			m_faultStatus[0] = access_result;
			m_faultAddress = vaddr;
			m_pendingAbtD = true;
			update_irq_state();
		}
		return false;
	}

	static const uint32_t s_page_masks[4] = { COPRO_TLB_SECTION_PAGE_MASK, COPRO_TLB_LARGE_PAGE_MASK, COPRO_TLB_SMALL_PAGE_MASK, COPRO_TLB_TINY_PAGE_MASK };
	const uint32_t base_addr = lvl2 & s_page_masks[type];
	const uint32_t paddr = base_addr | (vaddr & ~s_page_masks[type]);

	// Cache the page in the translation table when its permissions hold for the whole 4 KB: sections, and large or
	// small pages whose four subpage AP fields agree.  Tiny pages and pages with differing subpages are walked
	// on every access.
	if (flags && ((type == COPRO_TLB_TYPE_SECTION) || ((type != COPRO_TLB_TYPE_TINY) && (access_all == (access_all & 3) * 0x55))))
	{
		// an entry that maps the page elsewhere is replaced: the data TLB may hold it too
		const vtlb_entry old = vtlb_table()[vaddr >> 12];
		if ((old & FLAG_VALID) && ((old ^ paddr) & ~offs_t(0xfff)))
		{
			drc_tlb_flush_mva(vaddr);
		}
		vtlb_dynload(vaddr >> 12, paddr, page_permissions(access, domain, type));
	}

	vaddr = paddr;
	return true;
}

// the translation table bits an access needs at the current privilege level; a fetch needs the read bit too, which
// the walk's entries carry and the recompiler's fetch-only entries (func_fetch_refill()) don't
device_vtlb_interface::vtlb_entry armv6_cpu_device::vtlb_permission(int flags) const
{
	const vtlb_entry bits = (flags & ARM7_TLB_WRITE) ? WRITE_ALLOWED : ((flags & ARM7_TLB_ABORT_P) ? (FETCH_ALLOWED | READ_ALLOWED) : READ_ALLOWED);
	return (GET_MODE == eARM7_MODE_USER) ? (bits << TR_USER) : bits;
}

// the permission bits of a page for both privilege levels, from its AP field, its domain and the S and R bits;
// the table is flushed when the domain access control or the S and R bits change
device_vtlb_interface::vtlb_entry armv6_cpu_device::page_permissions(uint8_t access, uint8_t domain, uint8_t type)
{
	vtlb_entry result = 0;
	if (get_fault_from_permissions(access, domain, type, ARM7_TLB_ABORT_D | ARM7_TLB_READ, false) == COPRO_FAULT_NONE)
	{
		result |= READ_ALLOWED | FETCH_ALLOWED;
	}
	if (get_fault_from_permissions(access, domain, type, ARM7_TLB_ABORT_D | ARM7_TLB_WRITE, false) == COPRO_FAULT_NONE)
	{
		result |= WRITE_ALLOWED;
	}
	if (get_fault_from_permissions(access, domain, type, ARM7_TLB_ABORT_D | ARM7_TLB_READ, true) == COPRO_FAULT_NONE)
	{
		result |= USER_READ_ALLOWED | USER_FETCH_ALLOWED;
	}
	if (get_fault_from_permissions(access, domain, type, ARM7_TLB_ABORT_D | ARM7_TLB_WRITE, true) == COPRO_FAULT_NONE)
	{
		result |= USER_WRITE_ALLOWED;
	}
	return result;
}

// a single-entry TLB invalidate drops the whole mapping the address belongs to; the table does not record whether
// that was a 4 KB page, a 64 KB page or a 1 MB section, so the entire section around the address goes
void armv6_cpu_device::vtlb_flush_mva(offs_t mva)
{
	offs_t const section = mva & 0xfff00000;
	for (uint32_t index = 0; index < 0x100; index++)
	{
		offs_t const page = section | (index << 12);
		vtlb_flush_address(page);
		drc_tlb_flush_mva(page);
	}
}

// the translation table, and the recompiler's data TLB that caches it
void armv6_cpu_device::flush_translations()
{
	vtlb_flush_dynamic();
	drc_tlb_flush();
}

bool armv6_cpu_device::page_table_translate(offs_t &vaddr, const int flags)
{
	const uint32_t lvl1_addr = m_tlb_base_mask | ((vaddr & COPRO_TLB_VADDR_FLTI_MASK) >> COPRO_TLB_VADDR_FLTI_MASK_SHIFT);
	const uint32_t lvl1_desc = m_program->read_dword(lvl1_addr);

	LOGMASKED(LOG_MMU, "ARM7: Translating page table entry for %08x, lvl1_addr %08x, lvl1_desc %08x\n", vaddr, lvl1_addr, lvl1_desc);

	switch (lvl1_desc & 3)
	{
		case 0: // Unmapped
			LOGMASKED(LOG_MMU, "ARM7: Translating page table entry for %08x, Unmapped, lvl1a %08x, lvl1d %08x\n", vaddr, lvl1_addr, lvl1_desc);
			if (flags & ARM7_TLB_ABORT_D)
			{
				LOGMASKED(LOG_MMU, "ARM7: Page Table Translation failed (D), PC %08x, lvl1 unmapped, vaddr = %08x, lvl1A = %08x, lvl1D = %08x\n", m_r[eR15], vaddr, lvl1_addr, lvl1_desc);
				m_faultStatus[0] = COPRO_FAULT_TRANSLATE_SECTION;
				m_faultAddress = vaddr;
				m_pendingAbtD = true;
				update_irq_state();
			}
			else if (flags & ARM7_TLB_ABORT_P)
			{
				LOGMASKED(LOG_MMU, "ARM7: Page Table Translation failed (P), PC %08x, lvl1 unmapped, vaddr = %08x, lvl1A = %08x, lvl1D = %08x\n", m_r[eR15], vaddr, lvl1_addr, lvl1_desc);
			}
			return false;

		case 1: // Coarse Table
		{
			const uint32_t lvl2_addr = (lvl1_desc & COPRO_TLB_CFLD_ADDR_MASK) | ((vaddr & COPRO_TLB_VADDR_CSLTI_MASK) >> COPRO_TLB_VADDR_CSLTI_MASK_SHIFT);
			const uint32_t lvl2_desc = m_program->read_dword(lvl2_addr);

			LOGMASKED(LOG_MMU, "ARM7: Translating page table entry for %08x, Coarse, lvl1a %08x, lvl1d %08x, lvl2a %08x, lvl2d %08x\n", vaddr, lvl1_addr, lvl1_desc, lvl2_addr, lvl2_desc);

			switch (lvl2_desc & 3)
			{
				case 0: // Unmapped
					if (flags & ARM7_TLB_ABORT_D)
					{
						LOGMASKED(LOG_MMU, "ARM7: Page Table Translation failed (D), coarse lvl2 unmapped, PC %08x, vaddr = %08x, lvl1A = %08x, lvl1D = %08x, lvl2A = %08x, lvl2D = %08x\n", m_r[eR15], vaddr, lvl1_addr, lvl1_desc, lvl2_addr, lvl2_desc);
						m_faultStatus[0] = ((lvl1_desc >> 1) & 0xF0) | COPRO_FAULT_TRANSLATE_PAGE;
						m_faultAddress = vaddr;
						m_pendingAbtD = true;
						update_irq_state();
					}
					else if (flags & ARM7_TLB_ABORT_P)
					{
						LOGMASKED(LOG_MMU, "ARM7: Page Table Translation failed (P), coarse lvl2 unmapped, PC %08x, vaddr = %08x, lvl1A = %08x, lvl1D = %08x, lvl2A = %08x, lvl2D = %08x\n", m_r[eR15], vaddr, lvl1_addr, lvl1_desc, lvl2_addr, lvl2_desc);
					}
					return false;

				case 1: // Large Page
					return page_table_finish_translation(vaddr, COPRO_TLB_TYPE_LARGE, lvl1_desc, lvl2_desc, flags, lvl1_addr, lvl2_addr);

				case 2: // Small Page
					return page_table_finish_translation(vaddr, COPRO_TLB_TYPE_SMALL, lvl1_desc, lvl2_desc, flags, lvl1_addr, lvl2_addr);

				case 3: // Tiny Page (invalid)
					LOGMASKED(LOG_MMU, "ARM7: Page Table Translation failed, tiny page present in coarse lvl2 table, PC %08x, vaddr = %08x, lvl1A = %08x, lvl1D = %08x, lvl2A = %08x, lvl2D = %08x\n", m_r[eR15], vaddr, lvl1_addr, lvl1_desc, lvl2_addr, lvl2_desc);
					return false;
			}
			return false;
		}

		case 2: // Section Descriptor
			LOGMASKED(LOG_MMU, "ARM7: Translating page table entry for %08x, Section, lvl1a %08x, lvl1d %08x\n", vaddr, lvl1_addr, lvl1_desc);
			return page_table_finish_translation(vaddr, COPRO_TLB_TYPE_SECTION, lvl1_desc, lvl1_desc, flags, lvl1_addr, lvl1_addr);

		case 3: // Fine Table
		{
			const uint32_t lvl2_addr = (lvl1_desc & COPRO_TLB_FPTB_ADDR_MASK) | ((vaddr & COPRO_TLB_VADDR_FSLTI_MASK) >> COPRO_TLB_VADDR_FSLTI_MASK_SHIFT);
			const uint32_t lvl2_desc = m_program->read_dword(lvl2_addr);

			LOGMASKED(LOG_MMU, "ARM7: Translating page table entry for %08x, Fine, lvl1a %08x, lvl1d %08x, lvl2a %08x, lvl2d %08x\n", vaddr, lvl1_addr, lvl1_desc, lvl2_addr, lvl2_desc);

			switch (lvl2_desc & 3)
			{
				case 0: // Unmapped
					if (flags & ARM7_TLB_ABORT_D)
					{
						LOGMASKED(LOG_MMU, "ARM7: Page Table Translation failed (D), fine lvl2 unmapped, PC %08x, vaddr = %08x, lvl1A = %08x, lvl1D = %08x, lvl2A = %08x, lvl2D = %08x\n", m_r[eR15], vaddr, lvl1_addr, lvl1_desc, lvl2_addr, lvl2_desc);
						m_faultStatus[0] = ((lvl1_desc >> 1) & 0xF0) | COPRO_FAULT_TRANSLATE_PAGE;
						m_faultAddress = vaddr;
						m_pendingAbtD = true;
						update_irq_state();
					}
					else if (flags & ARM7_TLB_ABORT_P)
					{
						LOGMASKED(LOG_MMU, "ARM7: Page Table Translation failed (P), fine lvl2 unmapped, PC %08x, vaddr = %08x, lvl1A = %08x, lvl1D = %08x, lvl2A = %08x, lvl2D = %08x\n", m_r[eR15], vaddr, lvl1_addr, lvl1_desc, lvl2_addr, lvl2_desc);
					}
					return false;

				case 1: // Large Page
					return page_table_finish_translation(vaddr, COPRO_TLB_TYPE_LARGE, lvl1_desc, lvl2_desc, flags, lvl1_addr, lvl2_addr);

				case 2: // Small Page
					return page_table_finish_translation(vaddr, COPRO_TLB_TYPE_SMALL, lvl1_desc, lvl2_desc, flags, lvl1_addr, lvl2_addr);

				case 3: // Tiny Page
					return page_table_finish_translation(vaddr, COPRO_TLB_TYPE_TINY, lvl1_desc, lvl2_desc, flags, lvl1_addr, lvl2_addr);
			}
			return false;
		}
	}

	return false;
}

bool armv6_cpu_device::translate_vaddr_to_paddr(offs_t &vaddr, const int flags)
{
	if (m_tlb_log)
		LOGMASKED(LOG_TLB, "%s: translate_vaddr_to_paddr: vaddr %08x, flags %08x\n", machine().describe_context(), vaddr, flags);

	if (vaddr < 0x2000000)
	{
		vaddr += m_pid_offset;
		if (m_tlb_log)
			LOGMASKED(LOG_TLB, "%s: translate_vaddr_to_paddr: vaddr < 32M, adding PID (%08x) = %08x\n", machine().describe_context(), m_pid_offset, vaddr);
	}

	// the translation table holds the pages the walk has seen, with both privilege levels' permissions
	const vtlb_entry entry = vtlb_table()[vaddr >> 12];
	const vtlb_entry needed = vtlb_permission(flags);
	if ((entry & needed) == needed)
	{
		vaddr = (entry & ~offs_t(0xfff)) | (vaddr & 0xfff);
		return true;
	}

	if (m_tlb_log)
		LOGMASKED(LOG_MMU, "No TLB entry for %08x yet, running page_table_translate\n", vaddr);
	return page_table_translate(vaddr, flags);
}

void armv6_cpu_device::translate_insn_command(const std::vector<std::string_view> &params)
{
	translate_command(params, TR_FETCH);
}

void armv6_cpu_device::translate_data_command(const std::vector<std::string_view> &params)
{
	translate_command(params, TR_READ);
}

void armv6_cpu_device::translate_command(const std::vector<std::string_view> &params, int intention)
{
	uint64_t vaddr;

	if (!machine().debugger().console().validate_number_parameter(params[0], vaddr)) return;

	vaddr &= 0xffffffff;

	offs_t paddr = (offs_t)vaddr;
	address_space *space = nullptr;
	bool can_translate = memory_translate(AS_PROGRAM, intention, paddr, space);
	if (can_translate)
		machine().debugger().console().printf("%s vaddr %08x => phys %08x\n", intention == TR_FETCH ? "instruction" : "data", (uint32_t)vaddr, paddr);
	else
		machine().debugger().console().printf("%s vaddr %08x => unmapped\n", intention == TR_FETCH ? "instruction" : "data");
}

bool armv6_cpu_device::memory_translate(int spacenum, int intention, offs_t &address, address_space *&target_space)
{
	target_space = &space(spacenum);
	/* only applies to the program address space and only does something if the MMU's enabled */
	if (spacenum == AS_PROGRAM && (m_control & COPRO_CTRL_MMU_EN))
	{
		const int flags = (intention == TR_FETCH) ? (ARM7_TLB_ABORT_P | ARM7_TLB_READ) : (intention == TR_WRITE) ? (ARM7_TLB_ABORT_D | ARM7_TLB_WRITE) : (ARM7_TLB_ABORT_D | ARM7_TLB_READ);
		if (address < 0x2000000)
			address += m_pid_offset;

		const vtlb_entry entry = vtlb_table()[address >> 12];
		const vtlb_entry needed = vtlb_permission(flags);
		if ((entry & needed) == needed)
		{
			address = (entry & ~offs_t(0xfff)) | (address & 0xfff);
			return true;
		}

		// the walk without the abort bits has no side effects (but may fill the translation table)
		return page_table_translate(address, flags & (ARM7_TLB_READ | ARM7_TLB_WRITE));
	}
	return true;
}


/* include the arm7 core */
#include "arm11core.hxx"

/***************************************************************************
 * CPU SPECIFIC IMPLEMENTATIONS
 **************************************************************************/

void armv6_cpu_device::postload()
{
	update_reg_ptr();
	m_drc_cache_dirty = true;   // compiled code holds the TCM bounds and the memory layout it was compiled against
}

void armv6_cpu_device::device_start()
{
	// the register file and the recompiler's variables live in the recompiler cache's near area
	drc_initialize();
	m_core = m_drcuml.cache_alloc_near<core_state>();
	m_r = m_core->r;

	m_program = &space(AS_PROGRAM);

	if(m_program->endianness() == ENDIANNESS_LITTLE) {
		m_program->cache(m_cachele);
		m_pr32 = [this](offs_t address) -> u32 { return m_cachele.read_dword(address); };
		m_prptr = [this](offs_t address) -> const void * { return m_cachele.read_ptr(address); };
	} else {
		m_program->cache(m_cachebe);
		m_pr32 = [this](offs_t address) -> u32 { return m_cachebe.read_dword(address); };
		m_prptr = [this](offs_t address) -> const void * { return m_cachebe.read_ptr(address); };
	}

	save_item(NAME(m_insn_prefetch_depth));
	save_item(NAME(m_insn_prefetch_count));
	save_item(NAME(m_insn_prefetch_index));
	save_item(NAME(m_insn_prefetch_buffer));
	save_item(NAME(m_insn_prefetch_address));
	save_item(NAME(m_insn_prefetch_valid));
	save_item(NAME(m_tlb_log));
	save_item(NAME(m_actual_log));
	save_item(NAME(m_core->r));
	save_item(NAME(m_drc_prefetched));
	save_item(NAME(m_core->fetch_shadow));
	save_item(NAME(m_fetch_shadow_start));
	save_item(NAME(m_fetch_shadow_end));
	save_item(NAME(m_pendingIrq));
	save_item(NAME(m_pendingFiq));
	save_item(NAME(m_pendingAbtD));
	save_item(NAME(m_pendingAddrExc));
	save_item(NAME(m_pendingAbtP));
	save_item(NAME(m_pendingUnd));
	save_item(NAME(m_pendingSwi));
	save_item(NAME(m_pending_interrupt));
	save_item(NAME(m_exclusive_address));
	save_item(NAME(m_exclusive_size));
	save_item(NAME(m_exclusive_valid));
	save_item(NAME(m_waiting_caller));
	save_item(NAME(m_waiting_last));
	save_item(NAME(m_waiting_count));
	save_item(NAME(m_control));
	save_item(NAME(m_tlbBase));
	save_item(NAME(m_tlb_base_mask));
	save_item(NAME(m_faultStatus));
	save_item(NAME(m_faultAddress));
	save_item(NAME(m_fcsePID));
	save_item(NAME(m_pid_offset));
	save_item(NAME(m_domainAccessControl));
	save_item(NAME(m_decoded_access_control));
	machine().save().register_postload(save_prepost_delegate(FUNC(armv6_cpu_device::postload), this));

	set_icountptr(m_core->icount);

	m_isdrc = allow_drc();
	if (m_isdrc)
	{
		drc_start();
	}

	state_add( ARM7_PC,    "PC", m_pc).callexport().formatstr("%08X");
	state_add(STATE_GENPC, "GENPC", m_pc).callexport().noshow();
	state_add(STATE_GENPCBASE, "CURPC", m_pc).callexport().noshow();
	/* registers shared by all operating modes */
	state_add( ARM7_R0,    "R0",   m_r[ 0]).formatstr("%08X");
	state_add( ARM7_R1,    "R1",   m_r[ 1]).formatstr("%08X");
	state_add( ARM7_R2,    "R2",   m_r[ 2]).formatstr("%08X");
	state_add( ARM7_R3,    "R3",   m_r[ 3]).formatstr("%08X");
	state_add( ARM7_R4,    "R4",   m_r[ 4]).formatstr("%08X");
	state_add( ARM7_R5,    "R5",   m_r[ 5]).formatstr("%08X");
	state_add( ARM7_R6,    "R6",   m_r[ 6]).formatstr("%08X");
	state_add( ARM7_R7,    "R7",   m_r[ 7]).formatstr("%08X");
	state_add( ARM7_R8,    "R8",   m_r[ 8]).formatstr("%08X");
	state_add( ARM7_R9,    "R9",   m_r[ 9]).formatstr("%08X");
	state_add( ARM7_R10,   "R10",  m_r[10]).formatstr("%08X");
	state_add( ARM7_R11,   "R11",  m_r[11]).formatstr("%08X");
	state_add( ARM7_R12,   "R12",  m_r[12]).formatstr("%08X");
	state_add( ARM7_R13,   "R13",  m_r[13]).formatstr("%08X");
	state_add( ARM7_R14,   "R14",  m_r[14]).formatstr("%08X");
	state_add( ARM7_R15,   "R15",  m_r[15]).formatstr("%08X");
	/* Current Status Program Register */
	state_add( ARM7_CPSR,  "CPSR", m_r[eCPSR]).callimport().formatstr("%08X");
	/* FIRQ Mode Shadowed Registers */
	state_add( ARM7_FR8,   "FR8",  m_r[eR8_FIQ]  ).formatstr("%08X");
	state_add( ARM7_FR9,   "FR9",  m_r[eR9_FIQ]  ).formatstr("%08X");
	state_add( ARM7_FR10,  "FR10", m_r[eR10_FIQ] ).formatstr("%08X");
	state_add( ARM7_FR11,  "FR11", m_r[eR11_FIQ] ).formatstr("%08X");
	state_add( ARM7_FR12,  "FR12", m_r[eR12_FIQ] ).formatstr("%08X");
	state_add( ARM7_FR13,  "FR13", m_r[eR13_FIQ] ).formatstr("%08X");
	state_add( ARM7_FR14,  "FR14", m_r[eR14_FIQ] ).formatstr("%08X");
	state_add( ARM7_FSPSR, "FR16", m_r[eSPSR_FIQ]).formatstr("%08X");
	/* IRQ Mode Shadowed Registers */
	state_add( ARM7_IR13,  "IR13", m_r[eR13_IRQ] ).formatstr("%08X");
	state_add( ARM7_IR14,  "IR14", m_r[eR14_IRQ] ).formatstr("%08X");
	state_add( ARM7_ISPSR, "IR16", m_r[eSPSR_IRQ]).formatstr("%08X");
	/* Supervisor Mode Shadowed Registers */
	state_add( ARM7_SR13,  "SR13", m_r[eR13_SVC] ).formatstr("%08X");
	state_add( ARM7_SR14,  "SR14", m_r[eR14_SVC] ).formatstr("%08X");
	state_add( ARM7_SSPSR, "SR16", m_r[eSPSR_SVC]).formatstr("%08X");
	/* Abort Mode Shadowed Registers */
	state_add( ARM7_AR13,  "AR13", m_r[eR13_ABT] ).formatstr("%08X");
	state_add( ARM7_AR14,  "AR14", m_r[eR14_ABT] ).formatstr("%08X");
	state_add( ARM7_ASPSR, "AR16", m_r[eSPSR_ABT]).formatstr("%08X");
	/* Undefined Mode Shadowed Registers */
	state_add( ARM7_UR13,  "UR13", m_r[eR13_UND] ).formatstr("%08X");
	state_add( ARM7_UR14,  "UR14", m_r[eR14_UND] ).formatstr("%08X");
	state_add( ARM7_USPSR, "UR16", m_r[eSPSR_UND]).formatstr("%08X");
	state_add( ARM7_LOGTLB, "LOGTLB", m_actual_log).formatstr("%01X");

	state_add(STATE_GENFLAGS, "GENFLAGS", m_r[eCPSR]).formatstr("%13s").noshow();

	if (debugger_enabled())
	{
		using namespace std::placeholders;
		machine().debugger().console().register_command("translate_insn", CMDFLAG_NONE, 1, 1, std::bind(&armv6_cpu_device::translate_insn_command, this, _1));
		machine().debugger().console().register_command("translate_data", CMDFLAG_NONE, 1, 1, std::bind(&armv6_cpu_device::translate_data_command, this, _1));
	}
}

void armv6_cpu_device::state_import(const device_state_entry &entry)
{
	switch (entry.index())
	{
		case ARM7_CPSR:
			update_reg_ptr();       // the bank pointer and the recompiler mode follow a CPSR written from outside
			break;
	}
}

void armv6_cpu_device::state_export(const device_state_entry &entry)
{
	switch (entry.index())
	{
		case ARM7_PC:
		case STATE_GENPC:
		case STATE_GENPCBASE:
			m_pc = GET_PC;
			break;
	}
}


void armv6_cpu_device::state_string_export(const device_state_entry &entry, std::string &str) const
{
	switch (entry.index())
	{
		case STATE_GENFLAGS:
			str = string_format("%c%c%c%c%c%c%c%c %s",
				(ARM7REG(eCPSR) & N_MASK) ? 'N' : '-',
				(ARM7REG(eCPSR) & Z_MASK) ? 'Z' : '-',
				(ARM7REG(eCPSR) & C_MASK) ? 'C' : '-',
				(ARM7REG(eCPSR) & V_MASK) ? 'V' : '-',
				(ARM7REG(eCPSR) & Q_MASK) ? 'Q' : '-',
				(ARM7REG(eCPSR) & I_MASK) ? 'I' : '-',
				(ARM7REG(eCPSR) & F_MASK) ? 'F' : '-',
				(ARM7REG(eCPSR) & T_MASK) ? 'T' : '-',
				GetModeText(ARM7REG(eCPSR)));
		break;
	}
}

void armv6_cpu_device::device_reset()
{
	const uint32_t old_pc = m_r[eR15];
	const uint32_t old_cpsr = m_r[eCPSR];

	m_pendingIrq = false;
	m_pendingFiq = false;
	m_pendingAbtD = false;
	m_pendingAddrExc = false;
	m_pendingAbtP = false;
	m_pendingUnd = false;
	m_pendingSwi = false;
	m_pending_interrupt = false;
	m_exclusive_valid = false;
	m_control = m_reset_control;
	m_tlbBase = 0;
	m_tlb_base_mask = 0;
	m_faultStatus[0] = 0;
	m_faultStatus[1] = 0;
	m_faultAddress = 0;
	m_fcsePID = 0;
	m_pid_offset = 0;
	m_domainAccessControl = 0;
	std::fill_n(&m_decoded_access_control[0], 16, 0);

	// start up in SVC mode with interrupts disabled.
	if ((m_archFlags & ARCHFLAG_MODE26) && !(m_control & COPRO_CTRL_PROG32))
	{
		// PROG32 low is the 26-bit configuration: SVC26, with the PSR in R15.  That is the only state of the 26-bit-only
		// parts and the reset state of every ARM6/ARM7/StrongARM that supports 26-bit mode.
		m_r[eCPSR] = I_MASK | F_MASK | eARM7_MODE_SVC;
		update_reg_ptr();
		m_r[eR15] = (vector_base() & 0x03FFFFFC) | 0x0C000000 /* I F */ | eARM7_MODE_SVC;
	}
	else
	{
		m_r[eCPSR] = I_MASK | F_MASK | 0x10;
		SwitchMode(eARM7_MODE_SVC);
		m_r[eR15] = vector_base();
	}
	m_r[eR14_SVC] = old_pc;
	m_r[eSPSR_SVC] = old_cpsr;

	m_drc_cache_dirty = true;
	m_drc_prefetched = false;
}


void armv6_cpu_device::update_insn_prefetch(uint32_t curr_pc)
{
	curr_pc &= ~3;
	if (m_insn_prefetch_address[m_insn_prefetch_index] != curr_pc)
	{
		LOGMASKED(LOG_PREFETCH, "Prefetch addr %08x doesn't match curr_pc %08x, flushing prefetch buffer\n", m_insn_prefetch_address[m_insn_prefetch_index], curr_pc);
		m_insn_prefetch_count = 0;
		m_insn_prefetch_index = 0;
	}

	if (m_insn_prefetch_count == m_insn_prefetch_depth)
	{
		LOGMASKED(LOG_PREFETCH, "We have prefetched up to the max depth, bailing\n");
		return;
	}

	const uint32_t to_fetch = m_insn_prefetch_depth - m_insn_prefetch_count;
	const uint32_t start_index = (m_insn_prefetch_depth + (m_insn_prefetch_index - to_fetch)) % m_insn_prefetch_depth;
	//printf("need to prefetch %d instructions starting at index %d\n", to_fetch, start_index);

	LOGMASKED(LOG_PREFETCH, "Need to fetch %d entries starting from index %d\n", to_fetch, start_index);
	uint32_t pc = curr_pc + m_insn_prefetch_count * 4;
	for (uint32_t i = 0; i < to_fetch; i++)
	{
		uint32_t index = (i + start_index) % m_insn_prefetch_depth;
		LOGMASKED(LOG_PREFETCH, "About to get prefetch index %d from addr %08x\n", index, pc);
		m_insn_prefetch_valid[index] = true;
		offs_t physical_pc = pc;
		if ((m_control & COPRO_CTRL_MMU_EN) && !translate_vaddr_to_paddr(physical_pc, ARM7_TLB_ABORT_P | ARM7_TLB_READ))
		{
			LOGMASKED(LOG_PREFETCH, "Unable to fetch, bailing\n");
			m_insn_prefetch_valid[index] = false;
			break;
		}
		uint32_t op = insn_fetch_word(physical_pc);
		LOGMASKED(LOG_PREFETCH, "Got op %08x\n", op);
		//printf("ipb[%d] <- %08x(%08x)\n", index, op, pc);
		m_insn_prefetch_buffer[index] = op;
		m_insn_prefetch_address[index] = pc;
		m_insn_prefetch_count++;
		pc += 4;
	}
}

bool armv6_cpu_device::insn_fetch_thumb(uint32_t pc, uint32_t &out_insn)
{
	if (pc & 2)
	{
		out_insn = (uint16_t)(m_insn_prefetch_buffer[m_insn_prefetch_index] >> m_prefetch_word1_shift);
		bool valid = m_insn_prefetch_valid[m_insn_prefetch_index];
		m_insn_prefetch_index = (m_insn_prefetch_index + 1) % m_insn_prefetch_depth;
		m_insn_prefetch_count--;
		return valid;
	}
	out_insn = (uint16_t)(m_insn_prefetch_buffer[m_insn_prefetch_index] >> m_prefetch_word0_shift);
	return m_insn_prefetch_valid[m_insn_prefetch_index];
}

bool armv6_cpu_device::insn_fetch_arm(uint32_t pc, uint32_t &out_insn)
{
	//printf("ipb[%d] = %08x\n", m_insn_prefetch_index, m_insn_prefetch_buffer[m_insn_prefetch_index]);
	out_insn = m_insn_prefetch_buffer[m_insn_prefetch_index];
	bool valid = m_insn_prefetch_valid[m_insn_prefetch_index];
	LOGMASKED(LOG_PREFETCH, "Fetched op %08x for PC %08x with %s entry from %08x\n", out_insn, pc, valid ? "valid" : "invalid", m_insn_prefetch_address[m_insn_prefetch_index]);
	m_insn_prefetch_index = (m_insn_prefetch_index + 1) % m_insn_prefetch_depth;
	m_insn_prefetch_count--;
	return valid;
}

// one ARM instruction: the condition check, then the handler; the handler advances R15 and adjusts m_core->icount
// relative to the 3 cycles the caller charges (the recompiler's fallback path runs instructions through here too)
void armv6_cpu_device::execute_arm_insn(uint32_t insn)
{
	auto const UNEXECUTED = [this] { m_r[eR15] += 4; m_core->icount += 2; }; // Any unexecuted instruction only takes 1 cycle (page 193)

	int op_offset = 0;
	/* process condition codes for this instruction */
	if ((insn >> INSN_COND_SHIFT) != COND_AL)
	{
		switch (insn >> INSN_COND_SHIFT)
		{
			case COND_EQ:
				if (Z_IS_CLEAR(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_NE:
				if (Z_IS_SET(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_CS:
				if (C_IS_CLEAR(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_CC:
				if (C_IS_SET(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_MI:
				if (N_IS_CLEAR(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_PL:
				if (N_IS_SET(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_VS:
				if (V_IS_CLEAR(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_VC:
				if (V_IS_SET(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_HI:
				if (C_IS_CLEAR(m_r[eCPSR]) || Z_IS_SET(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_LS:
				if (C_IS_SET(m_r[eCPSR]) && Z_IS_CLEAR(m_r[eCPSR]))
					{ UNEXECUTED(); return; }
				break;
			case COND_GE:
				if (!(m_r[eCPSR] & N_MASK) != !(m_r[eCPSR] & V_MASK)) /* Use x ^ (x >> ...) method */
					{ UNEXECUTED(); return; }
				break;
			case COND_LT:
				if (!(m_r[eCPSR] & N_MASK) == !(m_r[eCPSR] & V_MASK))
					{ UNEXECUTED(); return; }
				break;
			case COND_GT:
				if (Z_IS_SET(m_r[eCPSR]) || (!(m_r[eCPSR] & N_MASK) != !(m_r[eCPSR] & V_MASK)))
					{ UNEXECUTED(); return; }
				break;
			case COND_LE:
				if (Z_IS_CLEAR(m_r[eCPSR]) && (!(m_r[eCPSR] & N_MASK) == !(m_r[eCPSR] & V_MASK)))
					{ UNEXECUTED(); return; }
				break;
			case COND_NV:
				if (m_archRev < 5)
				  { UNEXECUTED(); return; }
				else
					op_offset = 0x10;
				break;
		}
	}
	/*******************************************************************/
	/* If we got here - condition satisfied, so decode the instruction */
	/*******************************************************************/
	(this->*ops_handler[((insn & 0xF000000) >> 24) + op_offset])(insn);
}

void armv6_cpu_device::execute_thumb_insn(uint32_t pc, uint32_t insn)
{
	(this->*thumb_handler[(insn & 0xffc0) >> 6])(pc, insn);
}

void armv6_cpu_device::execute_run()
{
	if (m_isdrc)
	{
		execute_run_drc();
	}
	else
	{
		execute_run_interpreter();
	}
}

void armv6_cpu_device::execute_run_interpreter()
{
	m_tlb_log = m_actual_log;

	uint32_t insn;

	do
	{
		uint32_t pc = GET_PC;

		// the 26-bit modes: R15's PSR bits are a view of the CPSR, whatever a handler last wrote there (MUL, SWP, a
		// byte or halfword load with R15 as the destination write the whole register)
		if (!MODE32)
		{
			m_r[eR15] = (m_r[eR15] & 0x03FFFFFC) | (GET_CPSR & 0xF0000003) | ((GET_CPSR & (I_MASK | F_MASK)) << 20);
		}

		update_insn_prefetch(pc);
		if (pc >= m_fetch_shadow_start && pc <= m_fetch_shadow_end && m_insn_prefetch_count == m_insn_prefetch_depth)
		{
			const uint32_t ahead = (m_insn_prefetch_index + 2) % m_insn_prefetch_depth;
			if (m_insn_prefetch_valid[ahead])
			{
				m_core->fetch_shadow = m_insn_prefetch_buffer[ahead];
			}
		}

		m_tlb_log = 0;
		debugger_instruction_hook(pc);
		m_tlb_log = m_actual_log;

		/* handle Thumb instructions if active */
		if (T_IS_SET(m_r[eCPSR]))
		{
			pc = m_r[eR15];

			// "In Thumb state, bit [0] is undefined and must be ignored. Bits [31:1] contain the PC."
			offs_t const raddr = pc & ~uint32_t(1);

			if (!insn_fetch_thumb(raddr, insn))
			{
				prefetch_abort(raddr);
				m_pendingAbtP = true;
				update_irq_state();
			}
			else
			{
				execute_thumb_insn(pc, insn);
			}
		}
		else
		{
			/* load 32 bit instruction */

			// "In ARM state, bits [1:0] of r15 are undefined and must be ignored. Bits [31:2] contain the PC."
			offs_t const raddr = pc & ~uint32_t(3);

			if (!insn_fetch_arm(raddr, insn))
			{
				prefetch_abort(raddr);
				m_pendingAbtP = true;
				update_irq_state();
			}
			else
			{
				execute_arm_insn(insn);
			}
		}

		arm7_check_irq_state();

		/* All instructions remove 3 cycles.. Others taking less / more will have adjusted this # prior to here */
		m_core->icount -= 3;
	} while (m_core->icount > 0);

	m_tlb_log = 0;
}


void armv6_cpu_device::execute_set_input(int irqline, int state)
{
	switch (irqline)
	{
	case ARM7_IRQ_LINE: // IRQ
		m_pendingIrq = state != 0;
		break;

	case ARM7_FIRQ_LINE: // FIQ
		m_pendingFiq = state != 0;
		break;

	case ARM7_ABORT_EXCEPTION:
		m_pendingAbtD = state != 0;
		break;
	case ARM7_ABORT_PREFETCH_EXCEPTION:
		m_pendingAbtP = state != 0;
		break;

	case ARM7_UNDEFINE_EXCEPTION:
		m_pendingUnd = state != 0;
		break;
	}

	update_irq_state();
	arm7_check_irq_state();
}


void armv6_cpu_device::set_irq(int state)
{
	assert((machine().scheduler().currently_executing() == static_cast<device_execute_interface *>(this)) || !machine().scheduler().currently_executing());
	m_pendingIrq = state != 0;
	if (state) signal_interrupt_trigger();
	update_irq_state();
	arm7_check_irq_state();
}


void armv6_cpu_device::set_fiq(int state)
{
	assert((machine().scheduler().currently_executing() == static_cast<device_execute_interface *>(this)) || !machine().scheduler().currently_executing());
	m_pendingFiq = state != 0;
	if (state) signal_interrupt_trigger();
	update_irq_state();
	arm7_check_irq_state();
}


std::unique_ptr<util::disasm_interface> armv6_cpu_device::create_disassembler()
{
	return std::make_unique<arm11_disassembler>(this);
}

bool armv6_cpu_device::get_t_flag() const
{
	return T_IS_SET(m_r[eCPSR]);
}

u8 armv6_cpu_device::get_arch_rev() const
{
	return m_archRev;
}


/* ARM system coprocessor support */

void armv6_cpu_device::arm7_do_callback(uint32_t insn)
{
	m_pendingUnd = true;
	update_irq_state();
}


uint32_t armv6_cpu_device::arm7_rt_r_callback(offs_t offset)
{
	uint32_t opcode = offset;
	uint8_t cReg = ( opcode & INSN_COPRO_CREG ) >> INSN_COPRO_CREG_SHIFT;
	uint8_t op2 =  ( opcode & INSN_COPRO_OP2 )  >> INSN_COPRO_OP2_SHIFT;
	uint8_t cpnum = (opcode & INSN_COPRO_CPNUM) >> INSN_COPRO_CPNUM_SHIFT;
	uint32_t data = 0;

	if (m_archFlags & ARCHFLAG_NOCOPRO)
	{
		LOGMASKED(LOG_COPRO_UNKNOWN, "%08x: MRC p%d on a part without coprocessors\n", R15, cpnum);
		m_pendingUnd = true;
		update_irq_state();
		return 0;
	}

	// we only handle system copro here
	if (cpnum != 15)
	{
		if (m_archFlags & ARCHFLAG_XSCALE)
		{
			// handle XScale specific CP14
			if (cpnum == 14)
			{
				switch( cReg )
				{
					case 1: // clock counter
						data = (uint32_t)total_cycles();
						break;

					default:
						break;
				}
			}
			else
			{
				fatalerror("XScale: Unhandled coprocessor %d (archFlags %x)\n", cpnum, m_archFlags);
			}

			return data;
		}
		else
		{
			LOGMASKED(LOG_COPRO_UNKNOWN, "ARM7: Unhandled coprocessor %d (archFlags %x)\n", cpnum, m_archFlags);
			m_pendingUnd = true;
			update_irq_state();
			return 0;
		}
	}

	switch( cReg )
	{
		case 4:
		case 8:
		case 9:
		case 10:
		case 11:
		case 12:
			// RESERVED
			LOGMASKED(LOG_COPRO_RESERVED, "arm7_rt_r_callback CR%d, RESERVED\n", cReg);
			break;
		case 7:             // Cache Operations
			// ARM926 test and clean (c7, c10, 3) and test, clean and invalidate (c7, c14, 3)
			// set Z when no dirty lines remain; there is no cache model so that is always
			if (op2 == 3 && ((opcode & 0xf) == 10 || (opcode & 0xf) == 14))
			{
				data = Z_MASK;
			}
			else
			{
				LOGMASKED(LOG_COPRO_RESERVED, "arm7_rt_r_callback CR%d, RESERVED\n", cReg);
			}
			break;
		case 0:             // ID
			switch(op2)
			{
			case 0:
				data = m_copro_id;
				break;
			case 1: // cache type
				data = 0x0f0d2112;  // HACK: value expected by ARMWrestler (probably Nintendo DS ARM9's value)
				//data = (6 << 25) | (1 << 24) | (0x172 << 12) | (0x172 << 0); // ARM920T (S3C24xx)
				break;
			case 2: // TCM type
				data = 0;
				break;
			case 3: // TLB type
				data = 0;
				break;
			case 4: // MPU type
				data = 0;
				break;
			}
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, ID %02x (%02x) -> %08x (PC=%08x)\n",op2,m_archRev,data,GET_PC);
			break;
		case 1:             // Control
			data = COPRO_CTRL;
			if (!(m_archFlags & ARCHFLAG_MODE26))
				data |= 0x70;   // PROG32/DATA32/LATE_ABORT only exist with the 26-bit modes, otherwise always read back as "1" (bit 3 too in XScale)
			break;
		case 2:             // Translation Table Base
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, TLB Base, PC = %08x\n", m_r[eR15]);
			data = COPRO_TLB_BASE;
			break;
		case 3:             // Domain Access Control
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, Domain Access Control, PC = %08x\n", m_r[eR15]);
			data = COPRO_DOMAIN_ACCESS_CONTROL;
			break;
		case 5:             // Fault Status
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, Fault Status, PC = %08x, op2 %d, FSR0 = %08x, FSR1 = %08x\n", m_r[eR15], op2, COPRO_FAULT_STATUS_D, COPRO_FAULT_STATUS_P);
			// ARMv3 has a single FSR and ignores CRm/opcode2 (Newton OS reads it as c5, c5);
			if ((m_archRev >= 4) && (op2 == 1))
			{
				data = COPRO_FAULT_STATUS_P;
			}
			else
			{
				data = COPRO_FAULT_STATUS_D;
			}
			break;
		case 6:             // Fault Address
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, Fault Address, PC = %08x, FAR = %08x\n", m_r[eR15], COPRO_FAULT_ADDRESS);
			data = COPRO_FAULT_ADDRESS;
			break;
		case 13:            // Read Process ID (PID)
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, Read PID, PC = %08x\n", m_r[eR15]);
			data = COPRO_FCSE_PID;
			break;
		case 14:            // Read Breakpoint
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, Read Breakpoint\n");
			break;
		case 15:            // Test, Clock, Idle
			LOGMASKED(LOG_COPRO_READS, "arm7_rt_r_callback, Test / Clock / Idle \n");
			break;
	}

	return data;
}

void armv6_cpu_device::arm7_rt_w_callback(offs_t offset, uint32_t data)
{
	uint32_t opcode = offset;
	uint8_t cReg = ( opcode & INSN_COPRO_CREG ) >> INSN_COPRO_CREG_SHIFT;
	uint8_t op2 =  ( opcode & INSN_COPRO_OP2 )  >> INSN_COPRO_OP2_SHIFT;
	uint8_t op3 =    opcode & INSN_COPRO_OP3;
	uint8_t cpnum = (opcode & INSN_COPRO_CPNUM) >> INSN_COPRO_CPNUM_SHIFT;

	if (m_archFlags & ARCHFLAG_NOCOPRO)
	{
		LOGMASKED(LOG_COPRO_UNKNOWN, "%08x: MCR p%d on a part without coprocessors\n", R15, cpnum);
		m_pendingUnd = true;
		update_irq_state();
		return;
	}

	// handle XScale specific CP14 - just eat writes for now
	if (cpnum != 15)
	{
		if (cpnum == 14)
		{
			LOGMASKED(LOG_COPRO_UNKNOWN, "arm7_rt_w_callback: write %x to XScale CP14 reg %d\n", data, cReg);
			return;
		}
		else
		{
			LOGMASKED(LOG_COPRO_UNKNOWN, "ARM7: Unhandled coprocessor %d\n", cpnum);
			m_pendingUnd = true;
			update_irq_state();
			return;
		}
	}

	switch (cReg)
	{
		case 0:
		case 4:
		case 10:
		case 11:
		case 12:
			// RESERVED
			LOGMASKED(LOG_COPRO_RESERVED, "arm7_rt_w_callback CR%d, RESERVED = %08x\n", cReg, data);
			break;
		case 1:             // Control
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Control = %08x (%d) (%d)\n", data, op2, op3);
			LOGMASKED(LOG_COPRO_WRITES, "    MMU:%d, Address Fault:%d, Data Cache:%d, Write Buffer:%d\n",
					data & COPRO_CTRL_MMU_EN, ( data & COPRO_CTRL_ADDRFAULT_EN ) >> COPRO_CTRL_ADDRFAULT_EN_SHIFT,
					( data & COPRO_CTRL_DCACHE_EN ) >> COPRO_CTRL_DCACHE_EN_SHIFT,
					( data & COPRO_CTRL_WRITEBUF_EN ) >> COPRO_CTRL_WRITEBUF_EN_SHIFT);
			LOGMASKED(LOG_COPRO_WRITES, "    Endianness:%d, System:%d, ROM:%d, Instruction Cache:%d\n",
					( data & COPRO_CTRL_ENDIAN ) >> COPRO_CTRL_ENDIAN_SHIFT,
					( data & COPRO_CTRL_SYSTEM ) >> COPRO_CTRL_SYSTEM_SHIFT,
					( data & COPRO_CTRL_ROM ) >> COPRO_CTRL_ROM_SHIFT,
					( data & COPRO_CTRL_ICACHE_EN ) >> COPRO_CTRL_ICACHE_EN_SHIFT);
			LOGMASKED(LOG_COPRO_WRITES, "    Int Vector Adjust:%d\n", ( data & COPRO_CTRL_INTVEC_ADJUST ) >> COPRO_CTRL_INTVEC_ADJUST_SHIFT);
#if ARM7_MMU_ENABLE_HACK
			if (((data & COPRO_CTRL_MMU_EN) != 0) && ((COPRO_CTRL & COPRO_CTRL_MMU_EN) == 0))
			{
				m_mmu_enable_addr = R15;
			}
			if (((data & COPRO_CTRL_MMU_EN) == 0) && ((COPRO_CTRL & COPRO_CTRL_MMU_EN) != 0))
			{
				if (!translate_vaddr_to_paddr( R15, 0))
				{
					fatalerror("ARM7_MMU_ENABLE_HACK translate failed\n");
				}
			}
#endif
			if ((data ^ COPRO_CTRL) & (COPRO_CTRL_SYSTEM | COPRO_CTRL_ROM))
			{
				flush_translations();   // the cached page permissions depend on the S and R bits
			}
			drc_control_written(data & COPRO_CTRL_MASK);   // generated code has some of the bits compiled in
			COPRO_CTRL = data & COPRO_CTRL_MASK;
			break;
		case 2:             // Translation Table Base
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback TLB Base = %08x (%d) (%d), PC = %08x\n", data, op2, op3, m_r[eR15]);
			COPRO_TLB_BASE = data;
			m_tlb_base_mask = data & COPRO_TLB_BASE_MASK;
			break;
		case 3:             // Domain Access Control
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Domain Access Control = %08x (%d) (%d), PC = %08x\n", data, op2, op3, m_r[eR15]);
			COPRO_DOMAIN_ACCESS_CONTROL = data;
			for (int i = 0; i < 32; i += 2)
			{
				m_decoded_access_control[i >> 1] = (COPRO_DOMAIN_ACCESS_CONTROL >> i) & 3;
			}
			flush_translations();   // the cached page permissions depend on the domain types
			break;
		case 5:             // Fault Status (ARMv4 and later), TLB flush (ARMv3)
			if (m_archRev < 4)
			{
				LOGMASKED(LOG_COPRO_WRITES, "%s: arm7_rt_w_callback ARMv3 TLB Flush, PC = %08x\n", machine().describe_context(), m_r[eR15]);
				flush_translations();
				break;
			}
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Fault Status = %08x (%d) (%d), PC = %08x\n", data, op2, op3, m_r[eR15]);
			if ((m_archRev >= 4) && (op2 == 1))
			{
				COPRO_FAULT_STATUS_P = data;
			}
			else
			{
				COPRO_FAULT_STATUS_D = data;
			}
			break;
		case 6:             // Fault Address (ARMv4 and later), TLB purge (ARMv3)
			if (m_archRev < 4)
			{
				LOGMASKED(LOG_COPRO_WRITES, "%s: arm7_rt_w_callback ARMv3 TLB Purge %08x, PC = %08x\n", machine().describe_context(), data, m_r[eR15]);
				vtlb_flush_mva(data);
				break;
			}
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Fault Address = %08x (%d) (%d), PC = %08x\n", data, op2, op3, m_r[eR15]);
			COPRO_FAULT_ADDRESS = data;
			break;
		case 7:             // Cache Operations
//            LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Cache Ops = %08x (%d) (%d)\n", data, op2, op3);
			break;
		case 8:             // TLB Operations
			LOGMASKED(LOG_COPRO_WRITES, "%s: arm7_rt_w_callback TLB Ops = %08x (%d) (%d), PC = %08x\n", machine().describe_context(), data, op2, op3, m_r[eR15]);
			// the translation table is unified, so the I, D and I+D forms are the same operation
			switch (op2)
			{
				case 0:
					switch (op3)
					{
						case 5:     // Flush I
						case 6:     // Flush D
						case 7:     // Flush I+D
							flush_translations();
							break;
						default:
							LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Unsupported TLB Op\n");
							break;
					}
					break;
				case 1:
					switch (op3)
					{
						case 5:     // Flush I single entry
						case 6:     // Flush D single entry
						case 7:     // Flush unified single entry
							vtlb_flush_mva(data);
							break;
						default:
							LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Unsupported TLB Op\n");
							break;
					}
					break;
			}
			break;
		case 9:             // Read Buffer Operations
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Read Buffer Ops = %08x (%d) (%d), PC = %08x\n", data, op2, op3, m_r[eR15]);
			break;
		case 13:            // Write Process ID (PID)
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Write PID = %08x (%d) (%d), PC = %08x\n", data, op2, op3, m_r[eR15]);
			COPRO_FCSE_PID = data;
			m_pid_offset = (((COPRO_FCSE_PID >> 25) & 0x7F)) * 0x2000000;
			drc_tlb_flush();    // the data TLB is keyed by the address before the relocation
			break;
		case 14:            // Write Breakpoint
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Write Breakpoint = %08x (%d) (%d)\n", data, op2, op3);
			break;
		case 15:            // Test, Clock, Idle
			LOGMASKED(LOG_COPRO_WRITES, "arm7_rt_w_callback Test / Clock / Idle = %08x (%d) (%d)\n", data, op2, op3);
			break;
	}
}

void armv6_cpu_device::arm7_dt_r_callback(uint32_t insn, uint32_t *prn)
{
	uint8_t cpn = (insn >> 8) & 0xF;
	if ((m_archFlags & ARCHFLAG_XSCALE) && (cpn == 0))
	{
		LOGMASKED(LOG_DSP, "arm7_dt_r_callback: DSP Coprocessor 0 (CP0) not yet emulated (PC %08x)\n", GET_PC);
	}
	else
	{
		m_pendingUnd = true;
		update_irq_state();
	}
}


void armv6_cpu_device::arm7_dt_w_callback(uint32_t insn, uint32_t *prn)
{
	uint8_t cpn = (insn >> 8) & 0xF;
	if ((m_archFlags & ARCHFLAG_XSCALE) && (cpn == 0))
	{
		LOGMASKED(LOG_DSP, "arm7_dt_w_callback: DSP Coprocessor 0 (CP0) not yet emulated (PC %08x)\n", GET_PC);
	}
	else
	{
		m_pendingUnd = true;
		update_irq_state();
	}
}

#include "arm1176.hxx"

/***************************************************************************
 * Default Memory Handlers
 ***************************************************************************/

// 26-bit data space.  With CP15 DATA32 clear - the reset state of the ARMv3/v4 parts that have the 26-bit modes - data
// addresses are 26 bits wide and an address with bits 31:26 set takes the address exception: vector 0x14, SVC mode,
// R14 = aborted instruction + 8, the instruction completes as for a data abort (ARM2/ARM3 datasheets, ARM610 datasheet
// "Address exception").  26-bit code routinely leaves PSR bits in a register it then uses as an address, so this is
// what such code sees on the real parts; the old cpu/arm core silently masked the address instead, which
// set_address_exception(false) restores for anything found to depend on it.
bool armv6_cpu_device::check_data_address(offs_t &addr)
{
	if ((m_archFlags & ARCHFLAG_MODE26) && !(COPRO_CTRL & COPRO_CTRL_DATA32) && (addr & 0xFC000000))
	{
		if (m_address_exception)
		{
			LOGMASKED(LOG_MMU, "%08x: address exception, data address %08x\n", R15, addr);
			m_pendingAbtD = true;
			m_pendingAddrExc = true;
			update_irq_state();
			return false;
		}
		addr &= 0x03FFFFFF;
	}
	return true;
}

void armv6_cpu_device::arm7_cpu_write32(offs_t addr, uint32_t data)
{
	if (!check_data_address(addr))
	{
		return;
	}

	if( COPRO_CTRL & COPRO_CTRL_MMU_EN )
	{
		if (!translate_vaddr_to_paddr( addr, ARM7_TLB_ABORT_D | ARM7_TLB_WRITE ))
		{
			return;
		}
	}

	addr &= ~3;
	m_program->write_dword(addr, data);
}


void armv6_cpu_device::arm7_cpu_write16(offs_t addr, uint16_t data)
{
	if (!check_data_address(addr))
	{
		return;
	}

	if( COPRO_CTRL & COPRO_CTRL_MMU_EN )
	{
		if (!translate_vaddr_to_paddr( addr, ARM7_TLB_ABORT_D | ARM7_TLB_WRITE ))
		{
			return;
		}
	}

	addr &= ~1;
	m_program->write_word(addr, data);
}

void armv6_cpu_device::arm7_cpu_write8(offs_t addr, uint8_t data)
{
	if (!check_data_address(addr))
	{
		return;
	}

	if( COPRO_CTRL & COPRO_CTRL_MMU_EN )
	{
		if (!translate_vaddr_to_paddr( addr, ARM7_TLB_ABORT_D | ARM7_TLB_WRITE ))
		{
			return;
		}
	}

	m_program->write_byte(addr, data);
}

uint32_t armv6_cpu_device::arm7_cpu_read32(offs_t addr)
{
	if (!check_data_address(addr))
	{
		return 0;
	}

	uint32_t result;

	if( COPRO_CTRL & COPRO_CTRL_MMU_EN )
	{
		if (!translate_vaddr_to_paddr( addr, ARM7_TLB_ABORT_D | ARM7_TLB_READ ))
		{
			return 0;
		}
	}

	if (addr & 3)
	{
		result = std::rotr(m_program->read_dword(addr & ~3), 8 * (addr & 3));
	}
	else
	{
		result = m_program->read_dword(addr);
	}

	return result;
}

uint32_t armv6_cpu_device::arm7_cpu_read16(offs_t addr)
{
	if (!check_data_address(addr))
	{
		return 0;
	}

	uint32_t result;

	if( COPRO_CTRL & COPRO_CTRL_MMU_EN )
	{
		if (!translate_vaddr_to_paddr( addr, ARM7_TLB_ABORT_D | ARM7_TLB_READ ))
		{
			return 0;
		}
	}

	result = m_program->read_word(addr & ~1);

	if (addr & 1)
	{
		result = ((result >> 8) & 0xff) | ((result & 0xff) << 24);
	}

	return result;
}

uint8_t armv6_cpu_device::arm7_cpu_read8(offs_t addr)
{
	if (!check_data_address(addr))
	{
		return 0;
	}

	if( COPRO_CTRL & COPRO_CTRL_MMU_EN )
	{
		if (!translate_vaddr_to_paddr( addr, ARM7_TLB_ABORT_D | ARM7_TLB_READ ))
		{
			return 0;
		}
	}

	// Handle through normal 8 bit handler (for 32 bit cpu)
	return m_program->read_byte(addr);
}
