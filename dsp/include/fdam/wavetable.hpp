// FDAM wavetables: a built-in bank of 8 frames, band-limited by construction.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every frame is a set of harmonic amplitudes (and phases), rendered by additive
// synthesis into kLevels mip levels: level L holds the harmonics up to
// 512 >> L, so a level never contains anything above Nyquist at the pitches it
// is used for. The oscillator picks a fractional level from its phase increment
// and blends the two neighbours, so a pitch sweep has no audible steps. Frames
// share cosine phase (except "digital"), so crossfading frames never cancels.
//
// Built once, ~650 KB, ~30 ms. Call bank() first from a non-audio thread (the
// Rack module does it in its constructor).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fdam {

class WavetableBank {
  public:
	static constexpr int kSize = 2048;
	static constexpr int kFrames = 8;
	static constexpr int kLevels = 10;
	static constexpr int kMaxHarmonic = 512;

	static const char* frameName(int f) {
		static const char* names[kFrames] = {"Sine", "Warm", "Saw", "Square", "Formant low", "Formant high", "Digital", "Metal"};
		return names[f < 0 ? 0 : (f >= kFrames ? kFrames - 1 : f)];
	}

	// Sample at `phase` [0,1) from frame `f` (int) at mip level `level` (int).
	float sample(int f, int level, float phase) const {
		const float* t = &data[(size_t(f) * kLevels + level) * kSize];
		const float x = phase * kSize;
		int i = int(x);
		const float fr = x - float(i);
		i &= kSize - 1;
		return t[i] + (t[(i + 1) & (kSize - 1)] - t[i]) * fr;
	}

	WavetableBank() : data(size_t(kFrames) * kLevels * kSize) {
		std::vector<double> cosT(kSize), sinT(kSize);
		for (int n = 0; n < kSize; n++) {
			cosT[n] = std::cos(2.0 * 3.141592653589793 * n / kSize);
			sinT[n] = std::sin(2.0 * 3.141592653589793 * n / kSize);
		}
		std::vector<double> amp(kMaxHarmonic + 1), ph(kMaxHarmonic + 1), acc(kSize);
		for (int f = 0; f < kFrames; f++) {
			spectrum(f, amp, ph);
			double norm = 0;
			for (int L = 0; L < kLevels; L++) {
				const int top = kMaxHarmonic >> L;
				std::fill(acc.begin(), acc.end(), 0.0);
				for (int k = 1; k <= top; k++) {
					if (amp[k] == 0) continue;
					const double c = std::cos(ph[k]) * amp[k], s = std::sin(ph[k]) * amp[k];
					for (int n = 0; n < kSize; n++) {
						const int idx = int((int64_t(k) * n) & (kSize - 1));
						acc[n] += c * cosT[idx] - s * sinT[idx];
					}
				}
				// One gain for all levels of a frame (from the fullest), so levels
				// differ only in their top harmonics, not in loudness.
				if (L == 0) {
					for (double v : acc) norm = std::fmax(norm, std::fabs(v));
					if (norm <= 0) norm = 1;
				}
				float* t = &data[(size_t(f) * kLevels + L) * kSize];
				for (int n = 0; n < kSize; n++) t[n] = float(acc[n] / norm);
			}
		}
	}

  private:
	std::vector<float> data;

	static void spectrum(int f, std::vector<double>& a, std::vector<double>& ph) {
		std::fill(a.begin(), a.end(), 0.0);
		std::fill(ph.begin(), ph.end(), 0.0);
		const int N = kMaxHarmonic;
		switch (f) {
			case 0:  // sine
				a[1] = 1;
				break;
			case 1:  // warm: a few soft harmonics
				for (int k = 1; k <= 8; k++) a[k] = 1.0 / (k * k);
				break;
			case 2:  // saw
				for (int k = 1; k <= N; k++) a[k] = 1.0 / k;
				break;
			case 3:  // square
				for (int k = 1; k <= N; k += 2) a[k] = 1.0 / k;
				break;
			case 4:  // low formant: a resonant bump around the 5th harmonic
				for (int k = 1; k <= 64; k++) a[k] = std::exp(-std::pow((k - 5.0) / 2.5, 2)) + 0.3 / k;
				break;
			case 5:  // high formant: around the 13th
				for (int k = 1; k <= 96; k++) a[k] = std::exp(-std::pow((k - 13.0) / 4.0, 2)) + 0.2 / k;
				break;
			case 6: {  // digital: a flat-ish spectrum with scrambled phases
				uint32_t r = 0x1234567u;
				for (int k = 1; k <= 64; k++) {
					r ^= r << 13;
					r ^= r >> 17;
					r ^= r << 5;
					a[k] = 1.0 / std::sqrt(double(k));
					ph[k] = 2.0 * 3.141592653589793 * double(r % 1000u) / 1000.0;
				}
				break;
			}
			default: {  // metal: sparse, wide-spaced partials
				const int ks[] = {1, 5, 11, 17, 23, 31, 41, 53};
				for (int i = 0; i < 8; i++) a[ks[i]] = 1.0 / std::sqrt(double(i + 1));
				break;
			}
		}
	}
};

// The shared bank, built on first use.
inline const WavetableBank& wavetables() {
	static const WavetableBank bank;
	return bank;
}

}  // namespace fdam
