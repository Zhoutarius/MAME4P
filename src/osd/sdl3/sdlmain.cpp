// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, R. Belmont
//============================================================
//
//  sdlmain.cpp - main file for SDLMAME.
//
//  SDLMAME by Olivier Galibert and R. Belmont
//
//============================================================

// OSD headers
#include "osdsdl.h"
#include "modules/lib/osdlib.h"
#include "modules/diagnostics/diagnostics_module.h"

// MAME headers
#include "emu.h"
#include "emuopts.h"
#include "main.h"
#include "video.h"

#include "corestr.h"

#include "osdepend.h"
#include "strconv.h"

#include <SDL3/SDL.h>

// only for oslog callback
#include <functional>

#ifdef SDLMAME_UNIX
#if (!defined(SDLMAME_MACOSX)) && (!defined(SDLMAME_EMSCRIPTEN)) && (!defined(SDLMAME_ANDROID))
#ifndef SDLMAME_HAIKU
#include <fontconfig/fontconfig.h>
#endif
#endif
#ifdef SDLMAME_MACOSX
#define __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES 0
#include <Carbon/Carbon.h>
#include <objc/message.h>
#include <objc/runtime.h>
#endif
#endif

// standard includes
#if !defined(SDLMAME_WIN32)
#include <unistd.h>
#endif
#ifdef SDLMAME_MACOSX
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#endif


//============================================================
//  Global variables
//============================================================

#if defined(SDLMAME_UNIX) || defined(SDLMAME_WIN32)
int sdl_entered_debugger;
#endif


#ifdef SDLMAME_MACOSX
//============================================================
//  enter_application_folder
//
//  Started from the Finder or the Dock, a program begins in the
//  root folder, where MAME finds nothing and can't write. The
//  application then works in the folder that has its settings,
//  with links to the files that come inside the application. The
//  links are made anew every time, as the application can move.
//  From a command line, everything stays relative to the current
//  folder as usual.
//============================================================

static void enter_application_folder()
{
	namespace fs = std::filesystem;
	std::error_code err;

	if (fs::current_path(err) != "/" || err)
		return;

	CFBundleRef const bundle = CFBundleGetMainBundle();
	CFURLRef const url = bundle ? CFBundleCopyResourcesDirectoryURL(bundle) : nullptr;
	if (!url)
		return;
	UInt8 buffer[4096];
	bool const found = CFURLGetFileSystemRepresentation(url, true, buffer, sizeof(buffer));
	CFRelease(url);
	char const *const home = std::getenv("HOME");
	if (!found || !home || !*home)
		return;

	fs::path const resources(reinterpret_cast<char const *>(buffer));
	if (!fs::is_directory(resources / "plugins", err)) // not the packaged application
		return;

	fs::path const folder = fs::path(home) / "Library" / "Application Support" / emulator_info::get_appname_lower();
	fs::create_directories(folder / "roms", err);
	fs::current_path(folder, err);
	if (err)
		return;

	// only ever replaces links, never the user's own files
	auto const link =
			[] (fs::path const &target, fs::path const &name)
			{
				std::error_code e;
				if (fs::is_symlink(fs::symlink_status(name, e)))
					fs::remove(name, e);
				if (!fs::exists(fs::symlink_status(name, e)))
					fs::create_symlink(target, name, e);
			};

	for (char const *name : { "bgfx", "hash", "language", "plugins", "keymaps" })
		link(resources / name, name);

	// people add their own files to these, so they are real folders with single links
	for (char const *name : { "artwork", "ctrlr", "samples" })
	{
		fs::create_directories(name, err);
		for (fs::directory_iterator it(resources / name, err), end; !err && it != end; it.increment(err))
			link(it->path(), fs::path(name) / it->path().filename());
	}
}
#endif


//============================================================
//  main
//============================================================

// we do some special sauce on Win32...

#if defined(SDLMAME_WIN32)
/* gee */
//extern "C" DECLSPEC void SDLCALL SDL_SetModuleHandle(void *hInst);
#endif

int main(int argc, char** argv)
{
	std::vector<std::string> args = osd_get_command_line(argc, argv);
	int res = 0;

	// disable I/O buffering
	setvbuf(stdout, (char *) nullptr, _IONBF, 0);
	setvbuf(stderr, (char *) nullptr, _IONBF, 0);

#ifdef SDLMAME_MACOSX
	enter_application_folder();
#endif

	// Initialize crash diagnostics
	diagnostics_module::get_instance()->init_crash_diagnostics();

#if defined(SDLMAME_ANDROID)
	// Enable standard application logging
	SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_VERBOSE);
#endif

#if defined(SDLMAME_MACOSX) && SDL_VERSION_ATLEAST(3, 4, 0)
	// disable the popup accents menu on macOS
	SDL_SetHint(SDL_HINT_MAC_PRESS_AND_HOLD, "false");
#endif

#ifdef SDLMAME_MACOSX
	// 15 seconds after the start, macOS saves the state of the program's windows, to open them again after a restart of the
	// computer. MAME doesn't use that (SDL has it ignored), but it holds up the main thread for 25 to 100 ms.
	{
		void const *key = CFSTR("ApplePersistence");
		void const *value = kCFBooleanFalse;
		CFDictionaryRef const defaults = CFDictionaryCreate(kCFAllocatorDefault, &key, &value, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
		id const user_defaults = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(objc_getClass("NSUserDefaults"), sel_registerName("standardUserDefaults"));
		reinterpret_cast<void (*)(id, SEL, CFDictionaryRef)>(objc_msgSend)(user_defaults, sel_registerName("registerDefaults:"), defaults);
		CFRelease(defaults);
	}
#endif

	// FIXME: this should be done differently

#ifdef SDLMAME_UNIX
	sdl_entered_debugger = 0;
#if (!defined(SDLMAME_MACOSX)) && (!defined(SDLMAME_HAIKU)) && (!defined(SDLMAME_EMSCRIPTEN)) && (!defined(SDLMAME_ANDROID))
	FcInit();
#endif
#endif

	{
		sdl_options options;
		sdl_osd_interface osd(options);
		osd.register_options();
		res = emulator_info::start_frontend(options, osd, args);
	}

#ifdef SDLMAME_UNIX
#if (!defined(SDLMAME_MACOSX)) && (!defined(SDLMAME_HAIKU)) && (!defined(SDLMAME_EMSCRIPTEN)) && (!defined(SDLMAME_ANDROID))
	if (!sdl_entered_debugger)
	{
		FcFini();
	}
#endif
#endif

	exit(res);
}
