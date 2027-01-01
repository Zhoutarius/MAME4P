// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/***************************************************************************

    mame.cpp

    Specific (per target) constants

****************************************************************************/

#include "emu.h"
#include "main.h"

// This fork carries its own names, so that it can live next to a stock MAME: the executable and
// ini are mame4p (scripts/src/main.lua), and the per-user directory is ~/.mame4p.
#define APPNAME                 "MAME4P"
#define APPNAME_LOWER           "mame4p"
#define CONFIGNAME              "mame4p"
#define RELEASE                 "Release 1.1"
#define COPYRIGHT               "Copyright MAMEdev and Contributors\nhttps://mamedev.org"
#define FORK_CREDITS            "Unofficial fork, with parts of VecBeamMAME, Coinmates and GroovyMAME"
#define COPYRIGHT_INFO          "Copyright MAMEdev and contributors; unofficial fork"

const char * emulator_info::get_appname() { return APPNAME;}
const char * emulator_info::get_appname_lower() { return APPNAME_LOWER;}
const char * emulator_info::get_release() { return RELEASE;}
const char * emulator_info::get_fork_credits() { return FORK_CREDITS;}
const char * emulator_info::get_configname() { return CONFIGNAME;}
const char * emulator_info::get_copyright() { return COPYRIGHT;}
const char * emulator_info::get_copyright_info() { return COPYRIGHT_INFO;}
