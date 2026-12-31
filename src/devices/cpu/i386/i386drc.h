// license:BSD-3-Clause
// copyright-holders:MAME4P
/***************************************************************************

    i386drc.h

    Recompiler for the i386 family on Apple silicon, see i386drc.cpp.

***************************************************************************/
#ifndef MAME_CPU_I386_I386DRC_H
#define MAME_CPU_I386_I386DRC_H

#pragma once

#include "i386.h"

#include <memory>


class i386_drc
{
public:
	explicit i386_drc(i386_device &cpu);
	~i386_drc();

	static constexpr bool supported()
	{
#if defined(__APPLE__) && defined(__aarch64__)
		return true;
#else
		return false;
#endif
	}

	// replaces the main loop of the interpreter: runs until the cycles are used up
	void run();

	// the translation of linear addresses has changed
	void mapping_changed();

	// throw all recompiled code away
	void code_flush();

	// the processor has written to a page with recompiled code
	void code_written(offs_t physical, unsigned size);

	// to be called before the interpreter uses the x87 registers
	void fpu_to_interpreter();

private:
	struct impl;
	class generator;

	std::unique_ptr<impl> m_impl;
};

#endif // MAME_CPU_I386_I386DRC_H
