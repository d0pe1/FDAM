// FDAM: a small WAV reader for wavetables (no Rack dependency).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads PCM 8/16/24/32-bit and IEEE float 32/64, any channel count (mixed to
// mono), and Serum's `clm ` chunk ("<!>2048 ..."), which states the frame size.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fdam {

struct WavData {
	std::vector<float> samples;  // mono
	int clmFrameSize = 0;        // from Serum's clm chunk, 0 if absent
	std::string error;           // empty on success
};

inline WavData readWav(const std::string& path) {
	WavData w;
	// u8path: Rack hands over UTF-8, which plain fopen misreads on Windows.
	std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
	if (!f) {
		w.error = "cannot open";
		return w;
	}
	const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	auto u16 = [&](size_t i) { return uint32_t(d[i]) | uint32_t(d[i + 1]) << 8; };
	auto u32 = [&](size_t i) { return u16(i) | u16(i + 2) << 16; };
	if (d.size() < 12 || std::memcmp(&d[0], "RIFF", 4) || std::memcmp(&d[8], "WAVE", 4)) {
		w.error = "not a RIFF/WAVE file";
		return w;
	}
	int format = 0, channels = 0, bits = 0;
	size_t dataAt = 0, dataLen = 0;
	for (size_t i = 12; i + 8 <= d.size();) {
		const uint32_t sz = u32(i + 4);
		const size_t body = i + 8;
		const size_t avail = std::min<size_t>(sz, d.size() - body);
		if (!std::memcmp(&d[i], "fmt ", 4) && avail >= 16) {
			format = int(u16(body));
			channels = int(u16(body + 2));
			bits = int(u16(body + 14));
			if (format == 0xFFFE && avail >= 26) format = int(u16(body + 24));  // EXTENSIBLE: the sub-format
		}
		else if (!std::memcmp(&d[i], "data", 4)) {
			dataAt = body;
			dataLen = avail;
		}
		else if (!std::memcmp(&d[i], "clm ", 4)) {
			const std::string s(reinterpret_cast<const char*>(&d[body]), avail);
			const size_t at = s.find("<!>");
			if (at != std::string::npos) w.clmFrameSize = std::atoi(s.c_str() + at + 3);
		}
		if (body + sz > d.size()) break;  // truncated file: stop after this chunk
		i = body + sz + (sz & 1);
	}
	if (!channels || !bits || !dataAt) {
		w.error = "no fmt or data chunk";
		return w;
	}
	const int bps = bits / 8;
	if ((format != 1 && format != 3) || (format == 3 && bps != 4 && bps != 8) || (format == 1 && (bps < 1 || bps > 4))) {
		w.error = "unsupported sample format";
		return w;
	}
	const size_t frames = dataLen / size_t(bps * channels);
	w.samples.resize(frames);
	for (size_t fr = 0; fr < frames; fr++) {
		double acc = 0;
		for (int c = 0; c < channels; c++) {
			const uint8_t* p = &d[dataAt + (fr * channels + c) * bps];
			double v;
			if (format == 3 && bps == 4) {
				float x;
				std::memcpy(&x, p, 4);
				v = x;
			}
			else if (format == 3) {
				double x;
				std::memcpy(&x, p, 8);
				v = x;
			}
			else if (bps == 1) {
				v = (double(p[0]) - 128.0) / 128.0;
			}
			else {
				uint32_t x = 0;
				for (int b = 0; b < bps; b++) x |= uint32_t(p[b]) << (8 * (b + 4 - bps));  // left-align
				v = double(int32_t(x)) / 2147483648.0;
			}
			acc += v;
		}
		w.samples[fr] = float(acc / channels);
	}
	return w;
}

}  // namespace fdam
