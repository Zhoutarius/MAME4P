// license:BSD-3-Clause
// copyright-holders:MAME4P
#include "videotoolboxdec.h"

#if defined(__APPLE__)

#include <VideoToolbox/VideoToolbox.h>

#include <algorithm>
#include <cstdint>
#include <vector>


namespace util::openh264 {

namespace {

// Takes one picture at a time, as parameter sets and slices with Annex B start codes, and returns it at once. The order
// for display is the caller's business.
class videotoolbox_decoder : public ISVCDecoder
{
public:
	virtual ~videotoolbox_decoder() { Uninitialize(); }

	virtual long Initialize(SDecodingParam const *) override { return 0; }

	virtual long Uninitialize() override
	{
		release_picture();
		if (m_session)
		{
			VTDecompressionSessionWaitForAsynchronousFrames(m_session);
			VTDecompressionSessionInvalidate(m_session);
			CFRelease(m_session);
			m_session = nullptr;
		}
		if (m_format)
		{
			CFRelease(m_format);
			m_format = nullptr;
		}
		m_sps.clear();
		m_pps.clear();
		return 0;
	}

	virtual DECODING_STATE DecodeFrameNoDelay(unsigned char const *source, int length, unsigned char **planes, SBufferInfo *info) override
	{
		info->iBufferStatus = 0;
		std::vector<uint8_t> slices, sps, pps;
		split(source, length, sps, pps, slices);
		if (!set_format(sps, pps))
			return dsNoParamSets;
		if (slices.empty())
			return dsErrorFree;
		release_picture();

		CMBlockBufferRef block = nullptr;
		if (CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, slices.data(), slices.size(), kCFAllocatorNull, nullptr, 0, slices.size(), 0, &block) != noErr)
			return dsOutOfMemory;
		CMSampleBufferRef sample = nullptr;
		size_t const size = slices.size();
		OSStatus status = CMSampleBufferCreateReady(kCFAllocatorDefault, block, m_format, 1, 0, nullptr, 1, &size, &sample);
		if (status == noErr)
			status = VTDecompressionSessionDecodeFrame(m_session, sample, 0, nullptr, nullptr); // returns when the picture is there
		if (sample)
			CFRelease(sample);
		CFRelease(block);
		if (status != noErr || !m_picture)
			return dsBitstreamError;

		if (CVPixelBufferLockBaseAddress(m_picture, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
			return dsOutOfMemory;
		m_locked = true;
		if (CVPixelBufferGetPlaneCount(m_picture) != 3)
			return dsBitstreamError;
		for (size_t i = 0; i < 3; ++i)
			planes[i] = reinterpret_cast<unsigned char *>(CVPixelBufferGetBaseAddressOfPlane(m_picture, i));
		info->UsrData.sSystemBuffer.iWidth = int(CVPixelBufferGetWidthOfPlane(m_picture, 0));
		info->UsrData.sSystemBuffer.iHeight = int(CVPixelBufferGetHeightOfPlane(m_picture, 0));
		info->UsrData.sSystemBuffer.iStride[0] = int(CVPixelBufferGetBytesPerRowOfPlane(m_picture, 0));
		info->UsrData.sSystemBuffer.iStride[1] = int(CVPixelBufferGetBytesPerRowOfPlane(m_picture, 1));
		if (CVPixelBufferGetBytesPerRowOfPlane(m_picture, 2) != CVPixelBufferGetBytesPerRowOfPlane(m_picture, 1))
			return dsBitstreamError;
		info->iBufferStatus = 1;
		return dsErrorFree;
	}

	virtual DECODING_STATE FlushFrame(unsigned char **, SBufferInfo *info) override
	{
		info->iBufferStatus = 0; // nothing is held back
		return dsErrorFree;
	}

	virtual long SetOption(DECODER_OPTION, void *) override { return 0; }

	// not needed here
	virtual DECODING_STATE DecodeFrame(unsigned char const *, int, unsigned char **, int *, int &, int &) override { return dsInvalidArgument; }
	virtual DECODING_STATE DecodeFrame2(unsigned char const *, int, unsigned char **, SBufferInfo *) override { return dsInvalidArgument; }
	virtual DECODING_STATE DecodeParser(unsigned char const *, int, SParserBsInfo *) override { return dsInvalidArgument; }
	virtual DECODING_STATE DecodeFrameEx(unsigned char const *, int, unsigned char *, int, int &, int &, int &, int &) override { return dsInvalidArgument; }
	virtual long GetOption(DECODER_OPTION, void *) override { return -1; }

private:
	// parameter sets on their own, and slices with their lengths in front, as VideoToolbox wants them
	static void split(unsigned char const *source, size_t length, std::vector<uint8_t> &sps, std::vector<uint8_t> &pps, std::vector<uint8_t> &slices)
	{
		auto const start_code = [source, length] (size_t from)
		{
			for (size_t i = from; i + 3 <= length; ++i)
				if (!source[i] && !source[i + 1] && source[i + 2] == 1)
					return i;
			return length;
		};
		for (size_t position = start_code(0); position < length; )
		{
			size_t const begin = position + 3, next = start_code(begin);
			size_t end = next;
			while (end > begin && !source[end - 1])
				--end; // zeros before the next start code, or trailing ones
			if (end > begin)
			{
				unsigned const type = source[begin] & 31;
				if (type == 7)
					sps.assign(source + begin, source + end);
				else if (type == 8)
					pps.assign(source + begin, source + end);
				else
				{
					uint32_t const size = uint32_t(end - begin);
					for (int shift = 24; shift >= 0; shift -= 8)
						slices.push_back(uint8_t(size >> shift));
					slices.insert(slices.end(), source + begin, source + end);
				}
			}
			position = next;
		}
	}

	bool set_format(std::vector<uint8_t> const &sps, std::vector<uint8_t> const &pps)
	{
		if ((sps.empty() || sps == m_sps) && (pps.empty() || pps == m_pps) && m_session)
			return true;
		if (!sps.empty())
			m_sps = sps;
		if (!pps.empty())
			m_pps = pps;
		if (m_sps.empty() || m_pps.empty())
			return false;

		uint8_t const *const sets[2] = { m_sps.data(), m_pps.data() };
		size_t const sizes[2] = { m_sps.size(), m_pps.size() };
		CMVideoFormatDescriptionRef format = nullptr;
		if (CMVideoFormatDescriptionCreateFromH264ParameterSets(kCFAllocatorDefault, 2, sets, sizes, 4, &format) != noErr)
			return false;
		if (m_format)
			CFRelease(m_format);
		m_format = format;

		// the reference pictures stay in the session, so keep it if possible
		if (m_session && VTDecompressionSessionCanAcceptFormatDescription(m_session, m_format))
			return true;
		if (m_session)
		{
			VTDecompressionSessionInvalidate(m_session);
			CFRelease(m_session);
			m_session = nullptr;
		}
		int32_t const pixels = kCVPixelFormatType_420YpCbCr8Planar;
		CFNumberRef const number = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &pixels);
		void const *keys[] = { kCVPixelBufferPixelFormatTypeKey };
		void const *values[] = { number };
		CFDictionaryRef const attributes = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
		VTDecompressionOutputCallbackRecord const callback{ &videotoolbox_decoder::output, this };
		OSStatus const status = VTDecompressionSessionCreate(kCFAllocatorDefault, m_format, nullptr, attributes, &callback, &m_session);
		CFRelease(attributes);
		CFRelease(number);
		return status == noErr;
	}

	static void output(void *context, void *, OSStatus status, VTDecodeInfoFlags, CVImageBufferRef picture, CMTime, CMTime)
	{
		videotoolbox_decoder &decoder = *reinterpret_cast<videotoolbox_decoder *>(context);
		if (status == noErr && picture)
		{
			decoder.release_picture();
			decoder.m_picture = CVPixelBufferRetain(picture);
		}
	}

	void release_picture()
	{
		if (m_picture)
		{
			if (m_locked)
				CVPixelBufferUnlockBaseAddress(m_picture, kCVPixelBufferLock_ReadOnly);
			CVPixelBufferRelease(m_picture);
		}
		m_picture = nullptr;
		m_locked = false;
	}

	std::vector<uint8_t> m_sps, m_pps;
	CMVideoFormatDescriptionRef m_format = nullptr;
	VTDecompressionSessionRef m_session = nullptr;
	CVPixelBufferRef m_picture = nullptr;
	bool m_locked = false;
};

class videotoolbox_decoder_api : public decoder_api
{
public:
	virtual long create_decoder(ISVCDecoder **decoder) override
	{
		*decoder = new videotoolbox_decoder;
		return 0;
	}

	virtual void destroy_decoder(ISVCDecoder *decoder) override { delete decoder; }
};

} // anonymous namespace


decoder_api::ptr make_videotoolbox_decoder_api()
{
	return std::make_unique<videotoolbox_decoder_api>();
}

} // namespace util::openh264

#endif // defined(__APPLE__)
