// license:BSD-3-Clause
// copyright-holders:Angelo Salese
/**************************************************************************************************

Midway Quicksilver II/Graphite skeleton driver

Quicksilver II status:
- Hydro Thunder and Offroad Thunder are playable. Their I/O boards are simulated, see midqslvr_io.cpp.
- Both programs have a CodeView symbol table (NB11) with the names of all functions, at the end of the .EXE.

TODO (Quicksilver II):
- The processor is a Celeron (model 6), here it has the ID of the first Pentium II;
- Hydro Thunder doesn't have its network card yet;
- Save states: the memory of the 440BX is missing in them, and the mapping of the PCI devices after loading;
- Not a bug: Offroad Thunder swaps its pictures without waiting for the monitor (grBufferSwap(0), 30 times per second), so
  they can be torn;
- Not a bug: Hydro Thunder draws its pictures without the first line and the last column (clip window 0-511, 0-399). They
  are always black, on the real machine too;
- The hard disks of hydrthnd and offrthnd are BAD_DUMPs only because of the geometry in the images, -chs 392,255,63 and
  784,255,63. All files are intact. See set_native_geometry.

TODO (Graphite):
- In pcipc/shutms11 arctthnd keeps repeating arpl calls, is the dump ok?
- In pcipc/shutms11 ultarctc Windows 2000 bootstrap BSoDs with a
INACCESSIBLE_BOOT_DEVICE;
- ultarctcup cdrom has several tools inside for debugging the custom HW;
- It's unclear about how the ultarctcup update really works by reading the
  notes below: it picks up an Arctic Thunder disk and updates it?
  On incompatible HW? Investigate once we get there.

===================================================================================================

Hardware configurations:

Hydro Thunder:   Quicksilver II system and Diego I/O board
Offroad Thunder: Quicksilver II system and Magicbus I/O board
Arctic Thunder:  Graphite system and Substitute I/O board

All of the games communicate with their I/O boards serially.

Quicksilver II hardware:
- Main CPU: Intel Celeron (Pentium II) 333/366MHz
- Motherboard: Intel SE440BX-2 "4S4EB2X0.86A.0017.P10"
- RAM: 64MB PC100-222-620 non-ecc
- Sound: Integrated YMF740C (DS-1L) (XG PCI version)
- Networking: SMC EZ Card 10 / SMC1208T (probably 10ec:8029 1113:1208)
- Video Card: Quantum Obsidian 3DFX Voodoo 2 (CPLD protected)
- Storage: Hard Drive
- OS: TNT Embedded Kernel

Chipsets (440BX AGPset):
- 82443BX Northbridge
- 82371EB PIIX4 PCI-ISA Southbridge

Note: This was once claimed to run on Windows 95 or 98 but has been proven (mostly) false. The TNT Kernel was a "DOS Extender"
that allows core Windows NT functions to work on MS DOS. It's also possible it runs on a custom made OS as both games do not display
anything DOS related.

Graphite hardware:
- Main CPU: Intel Pentium III 733MHz
- Motherboard: BCM GT694VP
- RAM: 128MB PC100/133
- Sound: Integrated AC'97 Controller on VT82C686A Southbridge
    + ES1373/CT5880 Audio Chip
    or CMI8738/8768 driver with PCIR 13f6:0111, as per XP-2K-ME folder (?)
- Networking: SMC EZ Card 10 / SMC1208T (probably 10ec:8029 1113:1208)
- Video Card: 3DFX Voodoo 3
- Storage: Hard Drive (copy protected)
- OS: Windows 2000 Professional

Chipsets (VIA Pro133A):
- VT82C694X Northbridge
- VT82C686A Southbridge

Note: Entirely different motherboard/chipset hardware (most likely needs its own driver). This game's storage device has a
copy protection scheme that "locks" the storage device to the motherboard's serial number. If a drive doesn't match the
motherboard's serial number, the game launcher will give an error.

I/O boards:

MIDWAY GAMES INC
5770-15983-04
DIEGO

|--------------------------------------------------------------|
|       JP13     JP14       JP15        J1         JP2         |
|                                                              |
|                                      JP1         JP5   JP6   |
|                                                  JP4         |
|                                                  JP3         |
|                                                           U1 |
| JP11                              U2   U3                    |
|                                                              |
|     U12                             JP12                     |
|JP9                                                           |
|      U5  U6               U10                             JP8|
|                                  U8             S1           |
|                           Y2                                 |
|      U7        Q2                                   U4       |
|                                                              |
|      JP15                  J2           J3                   |
|      P1        JP10                                 JP7      |
|--------------------------------------------------------------|

Notes:
    J1: Video connector from/to video card
    J2/J3: USB ports (not used)
    JP1: Alternate video connector from/to video card
    JP2: Video output signal to monitor
    JP3: 3 pin jumper: Blue video level, *Open: high, 1-2: low, 2-3: high
    JP4: 3 pin jumper: Green video level, *Open: high, 1-2: low, 2-3: high
    JP5: 3 pin jumper: Red video level, *Open: high, 1-2: low, 2-3: high
    JP6: 3 pin jumper: Video sync polarity, *Open: pos, 1-2: neg, 2-3: pos
    JP7: 13 pin connector for switches and analog controls/potentiometers
    JP8: 14 pin connector for coin, service, volume and test inputs
    JP9: 20 pin ribbon cable connector to wheel driver board
    JP10: 9 pin connector for coin meter
    JP11: 2 pin connector for watchdog reset
    JP12: connector for development use, not used
    JP13-14: connectors, not used
    JP15: Alternate serial port
    JP16: Power connector
    P1: DB9 serial port to computer
    Q2: ULN2064B Darlington Transistor
    S1: Dip Switches (8).
         S1-3: *Off: Game Mode, On: Test Mode
         S1-4: *Off: 25" Cabinet, On: 39" Cabinet
         S1-8: Off: Watchdog Disabled, *On: Watchdog Enabled
    U1: Texas Instruments LS85A Logic Gate
    U2-3: EL244CS Amplifier
    U4: LTC1098 8-bit Serial A/D converter
    U5: PC16550DV UART Interface IC
    U6: Motorola MC74HC273A Octal D Flip-Flop (LS273 based)
    U7: DS14185WM RS-232 Interface IC
    U8: CY7C63513-PVC 8-bit RISC Microcontroller @12MHz (6MHz OSC)
    U10: Atmel 24C01A Serial EEPROM
    U12: MAX707CSA Supervisory Circuit
    Y2: Crystal/XTAL 6.000 MHz


MIDWAY GAMES INC
5770-16226-01
MAGICBUS

|--------------------------------------------------------------------------------------------|
|  J2           JP21      JP22      JP12                        JP9       J1                 |
|                                                    JP24                           JP6      |
|         P1                                                            JP5     JP3 JP2 JP1  |
|       JP23   U19                                                                           |
|                       U22                                                         JP4      |
|JP10                           Q4                                U2        U3        U1     |
|                U17                                                                         |
|     Y1   U18                                                                               |
|                                                              U5                            |
|                 U20                                                                        |
|JP11   U21                                                                                  |
|                                                                                            |
|                                                          U6          S2        S1          |
|                JP20                                                                        |
|                                                                                            |
|JP16      U12                      U16        U15                                           |
|                                                                                            |
|                                                                                      U11   |
|      JP17         JP19           JP18              JP13             JP14           JP15    |
|--------------------------------------------------------------------------------------------|

Notes:
    J1: Video connector from/to video card
    J2: USB port (not used)
    JP1: 3 pin jumper: Blue video level, *Open: high, 1-2: low, 2-3: high
    JP2: 3 pin jumper: Green video level, *Open: high, 1-2: low, 2-3: high
    JP3: 3 pin jumper: Red video level, *Open: high, 1-2: low, 2-3: high
    JP4: 3 pin jumper: Video sync polarity, Open: pos, *1-2: neg, 2-3: pos
    JP5: Alternate video connector from/to video card
    JP6: Video output signal to monitor
    JP9: Power connector
    JP10: 20 pin ribbon cable connector to wheel driver board
    JP11: 20 pin ribbon cable connector, not used
    JP12-14: connectors, not used
    JP15: 14 pin connector for analog controls/potentiometers
    JP16: 15 pin connector for gameplay inputs
    JP17: connector, not used
    JP18: 14 pin connector for coin, service, volume and test inputs
    JP19: connector, not used
    JP20: connector for development use, not used
    JP21: 2 pin connector for watchdog reset
    JP22: 9 pin connector for coin meter
    JP23: Alternate serial port
    JP24: connector, not used
    P1: DB9 serial port to computer
    Q4: ULN2064B Darlington Transistor
    S1: Dip Switches (8)
         S1-7: *Off: UART, On: USB
         S1-8: *Off: Watchdog Enabled, On: Watchdog Disabled
    S2: Dip Switches (8), all set to "off"
    U1: LS85A Logic Gate
    U2-3: EL244CS Amplifier
    U5: MAX707CSA Supervisory Circuit
    U6: Motorola MC74HC273A Octal D Flip-Flop (LS273 based)
    U11: ADC0834 Serial I/O Converter
    U12-15: HC541 Octal Buffer
    U17: Atmel 24C01A Serial EEPROM
    U18: CY7C63513-PVC 8-bit RISC Microcontroller @12MHz (6MHz OSC)
    U19: DS14185WM RS-232 Interface IC
    U20: PC16550DV UART Interface IC
    U21: Oscillator 3.6864 MHz
    U22: HC04 Hex Inverter
    Y1: Crystal/XTAL 6.000 MHz

MIDWAY GAMES INC.
SUBSTITUTE MAGICBUS
5770-16367-02

|--------------------------------------------------------------------------------------------|
|  J2     P1  JP21    JP22       JP12                           JP9       J1                 |
|       JP23                                         JP24                           JP6      |
|        U21         U24          U22                                   JP5     JP3 JP2 JP1  |
|                                                                                            |
|                                                     U23                           JP4      |
|JP10                                                                                        |
|                U11   U7        U8                                                          |
|                                                                                            |
|                                                                                            |
|                                 U6                                                         |
|JP11           Y2    U20                                                                    |
|                                                                                            |
|          U25                                    U4                                         |
|                                                                      S2        S1          |
|JP16      U15   U16   U17    U19   U18    U5     U13    U12    U14                          |
|                                                                                            |
|                                                                                            |
|                                                                                            |
|      JP17         JP19           JP18              JP13             JP14           JP15    |
|--------------------------------------------------------------------------------------------|

Notes:
    J1/JP5: Video connector from/to video card, not used
    J2: USB port, not used
    JP1-4: Video signal jumpers, not used
    JP6: Video output signal to monitor, not used
    JP9: Power connector
    JP10: 20 pin ribbon cable connector to wheel driver board
    JP11: 20 pin ribbon cable connector, not used
    JP12-14: connectors, not used
    JP15: 14 pin connector for analog controls/potentiometers
    JP16: 15 pin connector, attack button
    JP17: connector, not used
    JP18: 14 pin connector for coin, service, volume and test inputs
    JP19: 8 pin connector, start button
    JP20: connector for development use, not used
    JP21: 2 pin connector for watchdog reset
    JP22: 9 pin connector for coin meter
    JP23: Alternate serial port
    JP24: connector, not used
    P1: DB9 serial port to computer
    S1: Dip Switches (8)
    S1: Dip Switches (8)
         S1-7: *Off: UART, On: USB
         S1-8: *Off: Watchdog Enabled, On: Watchdog Disabled
    S2: Dip Switches (8)
    U4-5: MC74HC273A Octal D Flip-Flop (LS273 based)
    U6: 74HC04D Hex inverter
    U7: MAX707CSA Supervisory Circuit
    U8: MAX765CSA Switching Voltage Regulator
    U11: Atmel 24C01A Serial EEPROM
    U12-19: HC541 Octal Buffer
    U20: 87C552 8-bit Microcontroller (Intel MCS-51 based with a 10-bit A/D converter) @ 16MHz
    U21: DS14185WM RS-232 Interface IC
    U22-24: ULN2064B Darlington Transistor
    U25: 74HC367D Hex Buffer/Line Driver
    Y2: Crystal/XTAL 16.000 MHz

**************************************************************************************************/


#include "emu.h"

#include "midqslvr_io.h"
#include "midway_shifter.h"

#include "bus/ata/hdd.h"
#include "bus/isa/isa_cards.h"
#include "bus/pci/pci_slot.h"
#include "bus/pci/virge_pci.h"
#include "bus/pci/ymf740c.h"
//#include "bus/rs232/hlemouse.h"
//#include "bus/rs232/null_modem.h"
//#include "bus/rs232/rs232.h"
//#include "bus/rs232/sun_kbd.h"
//#include "bus/rs232/terminal.h"
#include "cpu/i386/i386.h"
#include "cpu/mcs51/i80c51.h"
#include "machine/fdc37c93x.h"
#include "machine/i82443bx_host.h"
#include "machine/i82371eb_isa.h"
#include "machine/i82371eb_ide.h"
#include "machine/i82371eb_acpi.h"
#include "machine/i82371eb_usb.h"
#include "machine/idectrl.h"
#include "machine/intelfsh.h"
#include "machine/max1617.h"
#include "machine/pci.h"
#include "machine/pci-smbus.h"
#include "sound/spkrdev.h"
#include "sound/ymopl.h"
#include "video/voodoo_pci.h"

#include "speaker.h"

#include "corefloat.h"

// -verbose shows the POST codes of the BIOS (PhoenixBIOS 4.0 Release 6.0)
#define LOG_POST (1U << 1)
#define VERBOSE (LOG_POST)
#define LOG_OUTPUT_FUNC osd_printf_verbose
#include "logmacro.h"

#include <algorithm>


namespace {

#define PCI_J4D2_ID "pci:0d.0"
#define PCI_J4D1_ID "pci:0e.0"
#define PCI_J4C1_ID "pci:0f.0"
#define PCI_J4B1_ID "pci:10.0"
// J4E1
#define PCI_AGP_ID "pci:01.0:00.0"

class midway_quicksilver2_state : public driver_device
{
public:
	midway_quicksilver2_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_host(*this, "pci:00.0")
		, m_voodoo2(*this, PCI_AGP_ID)
		, m_disk(*this, "pci:07.1:ide1:0:hdd")
		, m_disk_speed(*this, "DISK")
		, m_lamps(*this, "lamp%u", 0U)
		, m_leds(*this, "led%u", 0U)
		, m_wheel(*this, "wheel")
		, m_digits(*this, "digit%u", 0U)
		, m_tachometer(*this, "tacho%u", 0U)
	{
	}

	void hydrthnd(machine_config &config) ATTR_COLD;
	void offrthnd(machine_config &config) ATTR_COLD;

	void init_midqslvr() ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(disk_speed_changed) { machine_reset(); }

protected:
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<pentium2_device> m_maincpu;
	required_device<i82443bx_host_device> m_host;
	// optional for debugging ...
	optional_device<voodoo_2_pci_device> m_voodoo2;
	optional_device<ide_hdd_device> m_disk;
	optional_ioport m_disk_speed;   // Hydro Thunder

	output_finder<8> m_lamps;
	output_finder<4> m_leds;
	output_finder<> m_wheel;
	output_finder<3> m_digits;      // Offroad Thunder
	output_finder<13> m_tachometer; // Offroad Thunder

	void midqslvr(machine_config &config) ATTR_COLD;
	void midqslvr_map(address_map &map) ATTR_COLD;

	static void superio_config(device_t *device);
	static void remove_keyboard(machine_config &config, device_t &device);
	static void audio_config(machine_config &config, device_t &device);
	static void disk_1998(ide_hdd_device &disk);
	static void disk_fast(ide_hdd_device &disk);

	void coin_meter_w(u8 data);
	void watchdog_w(int state);

	u32 offrthnd_wait(u64 tsc, u32 ebp);
};

class midway_graphite_state : public driver_device
{
public:
	midway_graphite_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
	{ }

	void graphite(machine_config &config);

private:
	required_device<pentium3_device> m_maincpu;

	void graphite_map(address_map &map) ATTR_COLD;
};



// The memory module: 64 MB PC100-222-620, unbuffered, no ECC. The BIOS reads its SPD EEPROM and stops with
// code 28 if it doesn't describe SDRAM.
static const u8 spd_pc100_64mb[128] =
{
	0x80, 0x08, 0x04, 0x0c, 0x09, 0x01, 0x40, 0x00, // SDRAM, 12 row and 9 column addresses, one side, 64 bits
	0x01, 0xa0, 0x60, 0x00, 0x80, 0x08, 0x00, 0x01, // LVTTL, 10 ns, access 6 ns, refresh 15.6 us, x8 chips
	0x8f, 0x04, 0x06, 0x01, 0x01, 0x00, 0x0e, 0xa0, // bursts of 1 to 8 and page, 4 banks, CL 2 and 3
	0x60, 0x00, 0x00, 0x14, 0x14, 0x14, 0x32, 0x10, // tRP, tRRD, tRCD 20 ns, tRAS 50 ns, 64 MB
	0x20, 0x10, 0x20, 0x10, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x05, // SPD revision 1.2, checksum
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64, 0xaf, // 100 MHz, clocks 0 and 2, CL 2 and 3
};

// The settings of the BIOS, as it writes them itself if the CMOS memory is empty. Without them, the first start stops
// with "System CMOS checksum bad" and waits for F1. The clock (bytes 0 to 9) is set by MAME.
static const u8 cmos_defaults[128] =
{
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x26, 0x02, 0x50, 0x80, 0x00, 0x00,
	0x40, 0x1e, 0xf0, 0x40, 0x03, 0x80, 0x02, 0x00, 0xfc, 0x01, 0x00, 0x00, 0x32, 0x08, 0x08, 0x08,
	0xc8, 0xbb, 0xe0, 0x36, 0x50, 0x00, 0x00, 0xda, 0xb6, 0x06, 0xf8, 0x3c, 0xc3, 0x78, 0x0a, 0x48,
	0x00, 0xfc, 0x20, 0xc0, 0xc2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0xe0,
	0x7a, 0xe1, 0x07, 0x00, 0x00, 0x00, 0xd0, 0xb3, 0x00, 0x00, 0x00, 0x06, 0x09, 0x04, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x22, 0x1a, 0xeb, 0x23, 0x1a, 0xeb, 0x43, 0x19, 0xeb, 0x0b, 0xf8, 0x4b,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0a, 0x84, 0xc1, 0x00, 0x00, 0x00,
	0x00, 0x0c, 0x80, 0x19, 0x27, 0x40, 0x09, 0x00, 0x64, 0x00, 0xc6, 0x01, 0x00, 0x00, 0x00, 0x00,
};

void midway_quicksilver2_state::init_midqslvr()
{
	std::copy(std::begin(cmos_defaults), std::end(cmos_defaults), memregion("pci:07.0:rtc")->base());
}

void midway_quicksilver2_state::midqslvr_map(address_map &map)
{
	map.unmap_value_high();
}

void midway_quicksilver2_state::coin_meter_w(u8 data)
{
	machine().bookkeeping().coin_counter_w(data - 1, 1);
	machine().bookkeeping().coin_counter_w(data - 1, 0);
}

// The I/O board is connected to the reset pins of the motherboard.
void midway_quicksilver2_state::watchdog_w(int state)
{
	if (state)
		machine().schedule_soft_reset();
}

// Offroad Thunder draws 30 pictures per second. When one is finished, the game spends the rest of its time, about a third
// of it, in a loop that compares the clock of the processor with the start of the picture (_timer_CheckHiResTimer).
u32 midway_quicksilver2_state::offrthnd_wait(u64 tsc, u32 ebp)
{
	auto const read =
			[this] (offs_t address) -> u32
			{
				address_space *space;
				return m_maincpu->translate(AS_PROGRAM, device_memory_interface::TR_READ, address, space) ? space->read_dword(address) : 0;
			};

	// Is it this loop? Both return addresses are on the stack: in _timer_CheckHiResTimer and in _gameloop_Start (v1.4.6).
	if (read(ebp + 0x04) != 0x001a1cfe || read(ebp + 0x24) != 0x0018d05e)
		return 0;

	u64 const start = (u64(read(0x003c3d10)) << 32) | read(0x003c3d14);
	float const picture = u2f(read(0x0020625c));   // 1/30 s
	float const cycle = u2f(read(0x002861d8));     // as the game has measured it
	if (!(cycle > 0) || tsc < start)
		return 0;

	// leave the last turns of the loop to the game
	double const remaining = double(picture) / cycle - double(tsc - start) - 1000;
	return (remaining > 0) ? u32(std::min(remaining, 1e8)) : 0;
}

static void isa_internal_devices(device_slot_interface &device)
{
	device.option_add("fdc37m707", FDC37M707);
	device.option_add("fdc37m707_kbd", FDC37M707); // with keyboard and mouse
}

void midway_quicksilver2_state::superio_config(device_t *device)
{
	fdc37m707_device &fdc = *downcast<fdc37m707_device *>(device);
	fdc.set_sysopt_pin(0);
	fdc.gp20_reset().set_inputline(":maincpu", INPUT_LINE_RESET);
	fdc.gp25_gatea20().set(":pci:07.0", FUNC(i82371eb_isa_device::a20gate_w));
	fdc.irq1().set(":pci:07.0", FUNC(i82371eb_isa_device::pc_irq1_w));
	fdc.irq8().set(":pci:07.0", FUNC(i82371eb_isa_device::pc_irq8n_w));

	midway_serial_io_device &ioboard = *device->subdevice<midway_serial_io_device>(":ioboard");
	fdc.txd1().set(ioboard, FUNC(midway_serial_io_device::rxd_w));
	ioboard.txd_handler().set(fdc, FUNC(fdc37c93x_device::rxd1_w));
#if 0
	fdc.txd2().set(":serport1", FUNC(rs232_port_device::write_txd));
	fdc.ndtr2().set(":serport1", FUNC(rs232_port_device::write_dtr));
	fdc.nrts2().set(":serport1", FUNC(rs232_port_device::write_rts));
#endif
}

void midway_quicksilver2_state::audio_config(machine_config &config, device_t &device)
{
	ymf740c_device &audio = downcast<ymf740c_device &>(device);
	config.device_remove(device.subtag("speaker").c_str());
	audio.reset_routes();
	// The seat gets half as much as the speakers. That's a matter of taste: at the same level the engines drown everything
	// else, without them half of the engine sounds are missing. "Seat Rumble" in the test menu changes it.
	audio.add_route(0, ":speaker", 1.0);
	audio.add_route(1, ":seat", 0.5);
	device.subdevice<ymf262_device>("opl3")->reset_routes();
}

// Nothing is connected to the motherboard for them in the cabinets. The setup of the BIOS needs a keyboard:
// -board4 fdc37m707_kbd -pci:1 virge
void midway_quicksilver2_state::remove_keyboard(machine_config &config, device_t &device)
{
	device.subdevice<kbdc8042_device>("pc_kbdc")->set_not_connected();
	config.device_remove(device.subtag("at_keyboard").c_str());
}

// The disks of these games aren't known. This is one of 1998: 5400 revolutions per minute, 10 MB per second, a buffer of
// 512 KB, and multiword DMA in mode 2. With it, "Get Ready" in Hydro Thunder takes as long as on two real machines (videos
// cec_Epxcgag, XTnLEz1nD4o, eNxJXBrBJKw, trs-uTRO3S0 and Rb64BFGafHY on YouTube):
//     Arctic Circle    6.7 s (there 6.7)      Ship Graveyard   7.6 s (7.8)
//     Greek Isles      6.2 s (6.1)            Thunder Park     5.1 s (5.3)
//     The Far East     6.3 s (6.5)            Nile Adventure   7.5 s (8.5)
void midway_quicksilver2_state::disk_1998(ide_hdd_device &disk)
{
	disk.set_mechanics({ 20'480, 1'024, 5'400, attotime::from_msec(2), attotime::from_msec(15) });
	disk.set_dma_transfer_time(attotime::from_nsec(30'500));
}

// One without moving parts, as fast as multiword DMA in mode 2 allows. With twice that, as in Ultra DMA mode 2, unpacking the
// disk image can't always keep up, and the sound breaks off.
void midway_quicksilver2_state::disk_fast(ide_hdd_device &disk)
{
	disk.set_mechanics({ 32'768, 1'024, 0, attotime::zero, attotime::zero });
	disk.set_dma_transfer_time(attotime::from_nsec(30'500));
}

void midway_quicksilver2_state::machine_reset()
{
	if (m_disk && m_disk_speed)
	{
		if (m_disk_speed->read())
			disk_fast(*m_disk);
		else
			disk_1998(*m_disk);
	}
}

void midway_quicksilver2_state::midqslvr(machine_config &config)
{
	PENTIUM2(config, m_maincpu, 66'666'666 * 5); // Celeron 333. Hydro Thunder refuses anything below 320 MHz.
	m_maincpu->set_addrmap(AS_PROGRAM, &midway_quicksilver2_state::midqslvr_map);
	m_maincpu->set_recompiler(true);
	//m_maincpu->set_addrmap(AS_IO, &midway_quicksilver2_state::midqslvr_io);
	m_maincpu->set_irq_acknowledge_callback("pci:07.0:pic8259_master", FUNC(pic8259_device::inta_cb));
	m_maincpu->smiact().set("pci:00.0", FUNC(i82443bx_host_device::smi_act_w));

	PCI_ROOT(config, "pci");
	I82443BX_HOST(config, m_host, "maincpu", 64*1024*1024);
	m_host->set_bus_66mhz(true); // Celeron
	I82443BX_BRIDGE(config, "pci:01.0", 0 ); //"pci:01.0:00.0");
	//I82443BX_AGP   (config, "pci:01.0:00.0");

	i82371eb_isa_device &isa(I82371EB_ISA(config, "pci:07.0", m_maincpu, true));
	isa.boot_state_hook().set([this](u8 data) { LOGMASKED(LOG_POST, "%s: POST %02x\n", machine().time().as_string(4), data); });
	isa.apmc().set("pci:07.3", FUNC(i82371eb_acpi_device::apmc_w));
	isa.a20m().set_inputline("maincpu", INPUT_LINE_A20);
	isa.set_flash_tag("flash");
	SHARP_LH28F004S(config, "flash");

	i82371eb_ide_device &ide(I82371EB_IDE(config, "pci:07.1", m_maincpu));
	ide.irq_pri().set("pci:07.0", FUNC(i82371eb_isa_device::pc_irq14_w));
	ide.irq_sec().set("pci:07.0", FUNC(i82371eb_isa_device::pc_irq15_w));
	// Two of the disk images have the geometry of a PC BIOS, with 255 heads. The boot sector of Hydro Thunder needs 128,
	// which is what this BIOS makes of a disk of this size.
	subdevice<ata_slot_device>("pci:07.1:ide1:0")->set_option_machine_config("hdd",
			[] (device_t *device)
			{
				ide_hdd_device &disk(downcast<ide_hdd_device &>(*device));
				disk.set_native_geometry(true);
				disk_1998(disk);
			});
	subdevice<ata_slot_device>("pci:07.1:ide2:0")->set_default_option(nullptr); // no CD-ROM drive
	subdevice<bus_master_ide_controller_device>("pci:07.1:ide1")->memory_written().set(m_maincpu, FUNC(pentium2_device::memory_written));

	I82371EB_USB (config, "pci:07.2");
	I82371EB_ACPI(config, "pci:07.3");
	acpi_piix4_device &acpi(ACPI_PIIX4(config, "pci:07.3:acpi"));
	acpi.smi().set_inputline(m_maincpu, INPUT_LINE_SMI);
	acpi.gpi().set_ioport("J8A1");
	smbus_device &smbus(SMBUS(config, "pci:07.3:smbus", 0));
	smbus.set_spd(0, spd_pc100_64mb);
	smbus.set_target(0x4e, "thermal");
	// The BIOS waits for an answer without a time limit. Its type is a guess from the address and the protocol.
	MAX1617(config, "thermal");

	// FIXME: determine ISA bus clock
	isa16_slot_device &superio(ISA16_SLOT(config, "board4", 0, "pci:07.0:isabus", isa_internal_devices, "fdc37m707", false));
	superio.set_option_machine_config("fdc37m707", [&config] (device_t *device) { superio_config(device); remove_keyboard(config, *device); });
	superio.set_option_machine_config("fdc37m707_kbd", superio_config);
	ISA16_SLOT(config, "isa1",   0, "pci:07.0:isabus", pc_isa16_cards, nullptr, false);
	ISA16_SLOT(config, "isa2",   0, "pci:07.0:isabus", pc_isa16_cards, nullptr, false);

	// Audio on the motherboard: "pci:0c.0", INTA goes to PIRQC (from the table in the BIOS)
	pci_slot_device &audio(PCI_SLOT(config, "pci:dsxg", pci_cards, 12, 2, 0xff, 0xff, 0xff, "ymf740c"));
	audio.set_fixed(true);
	audio.set_option_machine_config("ymf740c", [&config] (device_t *device) { audio_config(config, *device); });

	// The amplifier, the same in both cabinets, has one channel for the speakers at the top, on the left output, and one
	// for the woofer in the seat, on the right output. The sound test of Hydro Thunder calls them TOP and SEAT, the one of
	// Offroad Thunder FRONT and SEAT.
	SPEAKER(config, "speaker").front_center();
	SPEAKER(config, "seat").backrest();

	// The beeper is inside of the closed cabinet.
	subdevice<speaker_sound_device>("pci:07.0:speaker")->reset_routes().add_route(ALL_OUTPUTS, "pci:07.0:mono", 0.05);

	// Expansion slots, mapping SVGA for debugging
	// TODO: all untested, check clock
	// TODO: confirm Voodoo going in AGP slot
#if 1
	VOODOO_2_PCI(config, m_voodoo2, 0, m_maincpu, "screen"); // "pci:0d.0" J4D2
	m_voodoo2->set_fbmem(2);
	m_voodoo2->set_tmumem(4, 4);
	m_voodoo2->set_status_cycles(1000);

	// 512x400, from a table that both games have (_CoinopVidTiming512x400_Voodoo2)
	static constexpr u32 DOT_CLOCK = 16'550'000;
	subdevice<voodoo_2_device>(PCI_AGP_ID ":voodoo")->set_dot_clock(XTAL(DOT_CLOCK));
	screen_device &screen(SCREEN(config, "screen", SCREEN_TYPE_RASTER));
	screen.set_raw(DOT_CLOCK, 665, 113, 113 + 512, 433, 27, 27 + 400);
	screen.set_screen_update(PCI_AGP_ID, FUNC(voodoo_2_pci_device::screen_update));
#endif
	// "pci:0d.0" J4D2
	// "pci:0e.0" J4D1
	// The cabinets have no other video card. For the messages of the BIOS: -pci:1 virge
	PCI_SLOT(config, "pci:1", pci_cards, 14, 1, 2, 3, 0, nullptr);
}

void midway_quicksilver2_state::hydrthnd(machine_config &config)
{
	midqslvr(config);

	// The game sends about 28 NOPs per picture. The pictures are the same without waiting for them.
	subdevice<voodoo_2_device>(PCI_AGP_ID ":voodoo")->set_nop_wait(false);

	midway_diego_device &diego(MIDWAY_DIEGO(config, "ioboard"));
	diego.adc<0>().set_ioport("THROTTLE");
	diego.adc<1>().set_ioport("WHEEL");
	diego.switches().set_ioport("SWITCHES");
	diego.dips<0>().set_ioport("S1");
	diego.wheel().set([this] (u8 data) { m_wheel = data; });
	// 0 = Boost, 1 = Pilot View, 2 = Low View, 3 = High View, 6 = lower part of the header, 7 = upper part
	diego.lamps().set([this] (u8 data) { for (int i = 0; i < 8; i++) m_lamps[i] = BIT(data, i); });
	// on the board, a light running to and fro
	diego.leds().set([this] (u8 data) { for (int i = 0; i < 4; i++) m_leds[i] = BIT(data, i); });
	diego.coin_meter().set(FUNC(midway_quicksilver2_state::coin_meter_w));
	diego.watchdog().set(FUNC(midway_quicksilver2_state::watchdog_w));
}

void midway_quicksilver2_state::offrthnd(machine_config &config)
{
	midqslvr(config);

	m_maincpu->set_tsc_wait(FUNC(midway_quicksilver2_state::offrthnd_wait));

	// A real machine shows "Prepare to Race" for 8.1 seconds (video HSO4K0eessA on YouTube). Here, the processor alone needs
	// longer than that, because it does only one instruction per clock: the game searches the names of all its files in a
	// long directory, one after the other. The fast disk comes closest, with 9.6 seconds. It would be 15 with the other one.
	subdevice<ata_slot_device>("pci:07.1:ide1:0")->set_option_machine_config("hdd",
			[] (device_t *device)
			{
				ide_hdd_device &disk(downcast<ide_hdd_device &>(*device));
				disk.set_native_geometry(true);
				disk_fast(disk);
			});

	// SMC EZ Card 10 (SMC1208T), for linked cabinets. With "Linked Play" on, the game wants it even if it's alone. Which
	// slot it is in isn't known. In this one, it shares its interrupt only with the unused USB controller.
	PCI_SLOT(config, "pci:net", pci_cards, 16, 3, 0, 1, 2, "rtl8029as");

	MIDWAY_SHIFTER(config, "shifter").set_gears(3);

	midway_magicbus_device &magicbus(MIDWAY_MAGICBUS(config, "ioboard"));
	magicbus.adc<0>().set_ioport("WHEEL");
	magicbus.adc<1>().set_ioport("GAS");
	magicbus.adc<2>().set_ioport("BRAKE");
	magicbus.switches<0>().set_ioport("DOOR");
	magicbus.switches<1>().set_ioport("PANEL");
	magicbus.dips<0>().set_ioport("S1");
	magicbus.dips<1>().set_ioport("S2");
	magicbus.dac<0>().set([this] (u8 data) { m_wheel = data; });
	// 0 = Start, 1 = Chopper Cam, 2 = Crash Cam, 3 = Slam Cam, 5 = Nitro, 6 = upper lamp of the leader, 7 = lower lamp
	magicbus.lamps<1>().set([this] (u8 data) { for (int i = 0; i < 8; i++) m_lamps[i] = BIT(data, i); });
	// on the board, a light running to and fro
	magicbus.leds<0>().set([this] (u8 data) { for (int i = 0; i < 4; i++) m_leds[i] = BIT(data, i); });
	// the dashboard: an arc of 13 LEDs for the engine speed (6 green, 4 orange, 3 red) and the speed in three digits
	magicbus.leds<1>().set([this] (u8 data) { for (int i = 0; i < 8; i++) m_tachometer[i] = BIT(~data, i); });
	magicbus.leds<3>().set([this] (u8 data) { for (int i = 0; i < 5; i++) m_tachometer[8 + i] = BIT(~data, i); });
	magicbus.leds<4>().set([this] (u8 data) { m_digits[2] = u8(~data); });
	magicbus.leds<5>().set([this] (u8 data) { m_digits[1] = u8(~data); });
	magicbus.leds<6>().set([this] (u8 data) { m_digits[0] = u8(~data); });
	magicbus.coin_meter().set(FUNC(midway_quicksilver2_state::coin_meter_w));
	magicbus.watchdog().set(FUNC(midway_quicksilver2_state::watchdog_w));
}

static INPUT_PORTS_START( midqslvr )
	// Jumper on the motherboard, wired to GPI20 and GPI21 of the southbridge. "Configure" starts the BIOS setup
	// with the maintenance menu, "Recovery" wants a floppy disk with a BIOS.
	PORT_START("J8A1")
	PORT_CONFNAME( 0x00300000, 0x00200000, "BIOS Configuration Jumper" )
	PORT_CONFSETTING(          0x00200000, "Normal" )
	PORT_CONFSETTING(          0x00100000, "Configure" )
	PORT_CONFSETTING(          0x00300000, "Recovery" )

	PORT_START("COINS")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN1 ) PORT_WRITE_LINE_DEVICE_MEMBER("ioboard", FUNC(midway_serial_io_device::coin_w<0>))
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_COIN2 ) PORT_WRITE_LINE_DEVICE_MEMBER("ioboard", FUNC(midway_serial_io_device::coin_w<1>))
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_COIN3 ) PORT_WRITE_LINE_DEVICE_MEMBER("ioboard", FUNC(midway_serial_io_device::coin_w<2>))
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_COIN4 ) PORT_WRITE_LINE_DEVICE_MEMBER("ioboard", FUNC(midway_serial_io_device::coin_w<3>))
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BILL1 ) PORT_WRITE_LINE_DEVICE_MEMBER("ioboard", FUNC(midway_serial_io_device::coin_w<4>))
INPUT_PORTS_END

static INPUT_PORTS_START( hydrthnd )
	PORT_INCLUDE( midqslvr )

	PORT_START("DISK")
	PORT_CONFNAME( 0x01, 0x00, "Hard Disk" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(midway_quicksilver2_state::disk_speed_changed), 0)
	PORT_CONFSETTING(    0x00, "Original Speed" )
	PORT_CONFSETTING(    0x01, "Fast" )

	PORT_START("WHEEL")
	PORT_BIT( 0xff, 0x80, IPT_PADDLE ) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_NAME("Steering Wheel")

	PORT_START("THROTTLE")
	PORT_BIT( 0xff, 0x80, IPT_AD_STICK_Y ) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_REVERSE PORT_NAME("Throttle")

	PORT_START("SWITCHES")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("Boost / Start")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME("High View")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_NAME("Low View")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_NAME("Pilot View")
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_SERVICE1 )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_VOLUME_DOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_VOLUME_UP )
	PORT_SERVICE_NO_TOGGLE( 0x80, IP_ACTIVE_LOW )

	// on = 0
	PORT_START("S1")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "S1:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "S1:2" )
	PORT_DIPNAME( 0x04, 0x04, "Start in Test Menu" ) PORT_DIPLOCATION("S1:3")
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x18, 0x18, DEF_STR( Cabinet ) ) PORT_DIPLOCATION("S1:4,5")
	PORT_DIPSETTING(    0x18, "25 inch" )
	PORT_DIPSETTING(    0x10, "39 inch" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "S1:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "S1:7" )
	PORT_DIPNAME( 0x80, 0x00, "Watchdog" ) PORT_DIPLOCATION("S1:8")
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
INPUT_PORTS_END

static INPUT_PORTS_START( offrthnd )
	PORT_INCLUDE( midqslvr )

	// three gears, neutral in the middle
	PORT_INCLUDE( midway_shifter )
	PORT_MODIFY("CONF")
	PORT_CONFNAME( 0x07, 0x05, "Shifter Type" )
	PORT_CONFSETTING(    0x01, "Buttons (sticky)" )
	PORT_CONFSETTING(    0x03, "Buttons (toggling)" )
	PORT_CONFSETTING(    0x05, "Sequential" )
	PORT_CONFSETTING(    0x00, "H-Pattern" )

	// The potentiometers don't turn all the way. The factory calibration is 25 to 230 for the wheel and 100 to 175 for the
	// pedals, the cabinet that the disk image comes from had 13 to 243, 95 to 173 (gas) and 86 to 182 (brake).
	PORT_START("WHEEL")
	PORT_BIT( 0xff, 128, IPT_PADDLE ) PORT_MINMAX(13, 243) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_NAME("Steering Wheel")

	PORT_START("GAS")
	PORT_BIT( 0xff, 80, IPT_PEDAL ) PORT_MINMAX(80, 185) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Gas Pedal")

	PORT_START("BRAKE")
	PORT_BIT( 0xff, 80, IPT_PEDAL2 ) PORT_MINMAX(80, 185) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Brake Pedal")

	PORT_START("DOOR")
	PORT_BIT( 0x0f, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_SERVICE1 )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_VOLUME_DOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_VOLUME_UP )
	PORT_SERVICE_NO_TOGGLE( 0x80, IP_ACTIVE_LOW )

	// The names of the views are from the manual. The game calls the second one Chase Cam in its test menu.
	PORT_START("PANEL")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON7 ) PORT_NAME("Slam Cam")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON8 ) PORT_NAME("Crash Cam")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON9 ) PORT_NAME("Chopper Cam")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_NAME("Nitro") // buttons 1 and 2 share their keys with the pedals
	PORT_BIT( 0xe0, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_CUSTOM_DEVICE_MEMBER("shifter", FUNC(midway_shifter_device::gears_r))

	PORT_START("GEARS")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON4 ) PORT_NAME("1st Gear") PORT_CONDITION("CONF", 0x04, EQUALS, 0x00) PORT_CHANGED_MEMBER("shifter", FUNC(midway_shifter_device::gear_button), 1)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_NAME("2nd Gear") PORT_CONDITION("CONF", 0x04, EQUALS, 0x00) PORT_CHANGED_MEMBER("shifter", FUNC(midway_shifter_device::gear_button), 2)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON6 ) PORT_NAME("3rd Gear") PORT_CONDITION("CONF", 0x04, EQUALS, 0x00) PORT_CHANGED_MEMBER("shifter", FUNC(midway_shifter_device::gear_button), 3)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON10 ) PORT_NAME("Neutral Gear") PORT_CONDITION("CONF", 0x07, EQUALS, 0x01) PORT_CHANGED_MEMBER("shifter", FUNC(midway_shifter_device::gear_button), 0)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_NAME("Shift Down") PORT_CONDITION("CONF", 0x04, EQUALS, 0x04) PORT_CHANGED_MEMBER("shifter", FUNC(midway_shifter_device::shift_button), 0)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_BUTTON6 ) PORT_NAME("Shift Up") PORT_CONDITION("CONF", 0x04, EQUALS, 0x04) PORT_CHANGED_MEMBER("shifter", FUNC(midway_shifter_device::shift_button), 1)

	// on = 0. The manual says that only 7 and 8 are used, but the game reads 3, and then stays in its test menu.
	PORT_START("S1")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "S1:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "S1:2" )
	PORT_DIPNAME( 0x04, 0x04, "Start in Test Menu" ) PORT_DIPLOCATION("S1:3")
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "S1:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "S1:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "S1:6" )
	PORT_DIPUNUSED_DIPLOC(  0x40, 0x40, "S1:7" ) // USB instead of the serial line, "not supported"
	PORT_DIPNAME( 0x80, 0x80, "Watchdog" ) PORT_DIPLOCATION("S1:8")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x80, DEF_STR( On ) )

	PORT_START("S2")
	PORT_DIPUNUSED_DIPLOC(  0x01, 0x01, "S2:1" )
	PORT_DIPUNUSED_DIPLOC(  0x02, 0x02, "S2:2" )
	PORT_DIPUNUSED_DIPLOC(  0x04, 0x04, "S2:3" )
	PORT_DIPUNUSED_DIPLOC(  0x08, 0x08, "S2:4" )
	PORT_DIPUNUSED_DIPLOC(  0x10, 0x10, "S2:5" )
	PORT_DIPUNUSED_DIPLOC(  0x20, 0x20, "S2:6" )
	PORT_DIPUNUSED_DIPLOC(  0x40, 0x40, "S2:7" )
	PORT_DIPUNUSED_DIPLOC(  0x80, 0x80, "S2:8" )
INPUT_PORTS_END


// Graphite runs on incompatible HW, consider splitting if things starts to get hairy ...

void midway_graphite_state::graphite_map(address_map &map)
{
	map(0x00000000, 0x0009ffff).ram();
//  map(0x000a0000, 0x000bffff).ram();
	map(0x000e0000, 0x000fffff).rom().region("bios", 0x20000);
	map(0xfffc0000, 0xffffffff).rom().region("bios", 0);
}

void midway_graphite_state::graphite(machine_config &config)
{
	PENTIUM3(config, m_maincpu, 100'000'000); // downclocked for debugging
	m_maincpu->set_addrmap(AS_PROGRAM, &midway_graphite_state::graphite_map);

	PCI_ROOT(config, "pci");
	// ...
}


ROM_START( hydrthnd )
	ROM_REGION(0x80000, "flash", 0)
	ROM_LOAD( "lh28f004sct.u8b1", 0x000000, 0x080000, CRC(ab04a343) SHA1(ba77933400fe470f45ab187bc0d315922caadb12) )

	ROM_REGION(0x100, "pci:07.0:rtc", ROMREGION_ERASE00) // see init_midqslvr

	ROM_REGION( 0x2000, "iocpu", 0 )   /* Diego board CY7C63513 MCU code */
	ROM_LOAD( "diego.u8", 0x0000, 0x2000, NO_DUMP ) // 8KB internal EPROM

	DISK_REGION( "pci:07.1:ide1:0:hdd" )
	DISK_IMAGE( "hydro", 0,  BAD_DUMP SHA1(d481d178782943c066b41764628a419cd55f676d) )
ROM_END

ROM_START( hydrthnd101b )
	ROM_REGION(0x80000, "flash", 0)
	ROM_LOAD( "lh28f004sct.u8b1", 0x000000, 0x080000, CRC(ab04a343) SHA1(ba77933400fe470f45ab187bc0d315922caadb12) )

	ROM_REGION(0x100, "pci:07.0:rtc", ROMREGION_ERASE00) // see init_midqslvr

	ROM_REGION( 0x2000, "iocpu", 0 )   /* Diego board CY7C63513 MCU code */
	ROM_LOAD( "diego.u8", 0x0000, 0x2000, NO_DUMP ) // 8KB internal EPROM

	DISK_REGION( "pci:07.1:ide1:0:hdd" )
	DISK_IMAGE( "hydro_101b", 0,  SHA1(182a7966c40676031c92dbfbd1b8e594a505a930) )
ROM_END

ROM_START( hydrthnd100d )
	ROM_REGION(0x80000, "flash", 0)
	ROM_LOAD( "lh28f004sct.u8b1", 0x000000, 0x080000, CRC(ab04a343) SHA1(ba77933400fe470f45ab187bc0d315922caadb12) )

	ROM_REGION(0x100, "pci:07.0:rtc", ROMREGION_ERASE00) // see init_midqslvr

	ROM_REGION( 0x2000, "iocpu", 0 )   /* Diego board CY7C63513 MCU code */
	ROM_LOAD( "diego.u8", 0x0000, 0x2000, NO_DUMP ) // 8KB internal EPROM

	DISK_REGION( "pci:07.1:ide1:0:hdd" )
	DISK_IMAGE( "hydro_100d", 0,  SHA1(5462f7197b3c510b791093e938a614e706aaed4a) )
ROM_END

ROM_START( offrthnd )
	ROM_REGION(0x80000, "flash", 0)
	ROM_LOAD( "lh28f004sct.u8b1", 0x000000, 0x080000, CRC(ab04a343) SHA1(ba77933400fe470f45ab187bc0d315922caadb12) )

	ROM_REGION(0x100, "pci:07.0:rtc", ROMREGION_ERASE00) // see init_midqslvr

	ROM_REGION( 0x2000, "iocpu", 0 )   /* Magicbus board CY7C63513 MCU code */
	ROM_LOAD( "magicbus.u18", 0x0000, 0x2000, NO_DUMP ) // 8KB internal EPROM

	DISK_REGION( "pci:07.1:ide1:0:hdd" )
	DISK_IMAGE( "offrthnd", 0, BAD_DUMP SHA1(d88f1c5b75361a1e310565a8a5a09c674a4a1a22) )
ROM_END

ROM_START( arctthnd )
	ROM_REGION32_LE(0x40000, "bios", ROMREGION_ERASEFF)
	ROM_LOAD( "m29f002bt.u6", 0x000000, 0x040000, CRC(012c9290) SHA1(cdee6f19d5e5ea5bb1dd6a5ec397ac70b3452790) )

	ROM_REGION( 0x2000, "iocpu", 0 )   /* Substitute board 87C552 MCU code */
	ROM_LOAD( "87c552.bin", 0x0000, 0x2000, NO_DUMP ) // 8KB internal EPROM

	DISK_REGION( "pci:07.1:ide1:0:hdd" )
	DISK_IMAGE( "arctthnd", 0,  SHA1(f4373e57c3f453ac09c735b5d8d99ff811416a23) )
ROM_END

ROM_START( ultarctc )
	ROM_REGION32_LE(0x40000, "bios", ROMREGION_ERASEFF)
	ROM_LOAD( "m29f002bt.u6", 0x000000, 0x040000, CRC(012c9290) SHA1(cdee6f19d5e5ea5bb1dd6a5ec397ac70b3452790) )

	ROM_REGION( 0x2000, "iocpu", 0 )   /* Substitute board 87C552 MCU code */
	ROM_LOAD( "87c552.bin", 0x0000, 0x2000, NO_DUMP ) // 8KB internal EPROM

	DISK_REGION( "pci:07.1:ide1:0:hdd" )
	DISK_IMAGE( "uarctict", 0, SHA1(8557a1d7ae8dc41c879350cb1c228f4c27a0dd09) )
ROM_END

/* This is an update CD. This CD along with a dongle was released as a kit to update a normal Arctic Thunder to Ultimate.
Ultimate Arctic Thunder requires a dongle to work. If the dongle isn't detected both during and after installation,
the game will revert back to normal Arctic Thunder. */
ROM_START( ultarctcup )
	ROM_REGION32_LE(0x40000, "bios", ROMREGION_ERASEFF)
	ROM_LOAD( "m29f002bt.u6", 0x000000, 0x040000, CRC(012c9290) SHA1(cdee6f19d5e5ea5bb1dd6a5ec397ac70b3452790) )

	ROM_REGION( 0x2000, "iocpu", 0 )   /* Substitute board 87C552 MCU code */
	ROM_LOAD( "87c552.bin", 0x0000, 0x2000, NO_DUMP ) // 8KB internal EPROM

	DISK_REGION( "pci:07.1:ide1:0:hdd" )
	DISK_IMAGE( "uarctict", 0, SHA1(8557a1d7ae8dc41c879350cb1c228f4c27a0dd09) )

	// TODO: eventually needs mountable option
	DISK_REGION( "cd" )
	DISK_IMAGE_READONLY( "040503_1309", 0, SHA1(453adb81e204b0580ad02c2d98f68525757ec2a1) )
// sourced from these
//    ROM_LOAD( "040503_1309.CUE", 0x0000, 0x000004d, CRC(4a9e2de5) SHA1(04d3d90ad4b235c0ac4606557e16a1410d018fa9) )
//    ROM_LOAD( "040503_1309.BIN", 0x0000, 0x6bd9960, CRC(48a63422) SHA1(9d1cacf07526c5bddf4205c667a9010802f74859) )

ROM_END

} // Anonymous namespace


// there are almost certainly multiple versions of these; updates were offered on floppy disk.  The version numbers for the existing CHDs are unknown.
GAME(1999, hydrthnd,    0,        hydrthnd, hydrthnd, midway_quicksilver2_state, init_midqslvr, ROT0, "Midway Games", "Hydro Thunder", 0)
GAME(1999, hydrthnd101b,hydrthnd, hydrthnd, hydrthnd, midway_quicksilver2_state, init_midqslvr, ROT0, "Midway Games", "Hydro Thunder (v1.01b)", MACHINE_NOT_WORKING)
GAME(1999, hydrthnd100d,hydrthnd, hydrthnd, hydrthnd, midway_quicksilver2_state, init_midqslvr, ROT0, "Midway Games", "Hydro Thunder (v1.00d)", MACHINE_NOT_WORKING)

GAME(2000, offrthnd,    0,        offrthnd, offrthnd, midway_quicksilver2_state, init_midqslvr, ROT0, "Midway Games", "Offroad Thunder", 0)

GAME(2001, arctthnd,    0,        graphite, 0, midway_graphite_state, empty_init, ROT0, "Midway Games", "Arctic Thunder (v1.002)", MACHINE_NO_SOUND | MACHINE_NOT_WORKING)

GAME(2001, ultarctc,    0,        graphite, 0, midway_graphite_state, empty_init, ROT0, "Midway Games", "Ultimate Arctic Thunder", MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(2004, ultarctcup,  ultarctc, graphite, 0, midway_graphite_state, empty_init, ROT0, "Midway Games", "Ultimate Arctic Thunder Update CD ver 1.950 (5/3/04)", MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
