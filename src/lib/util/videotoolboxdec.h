// license:BSD-3-Clause
// copyright-holders:MAME4P
/*
H.264 decoder of macOS (VideoToolbox) behind the interface of OpenH264's decoder

It is part of the system, so that films play without installing anything.
*/
#ifndef MAME_UTIL_VIDEOTOOLBOXDEC_H
#define MAME_UTIL_VIDEOTOOLBOXDEC_H

#pragma once

#if defined(__APPLE__)

#include "openh264dec.h"


namespace util::openh264 {

decoder_api::ptr make_videotoolbox_decoder_api();

} // namespace util::openh264

#endif // defined(__APPLE__)

#endif // MAME_UTIL_VIDEOTOOLBOXDEC_H
