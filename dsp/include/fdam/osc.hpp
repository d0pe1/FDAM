// FDAM oscillator: triangle / square with polyBLEP/BLAMP, through-zero phase, hard sync.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Discontinuities are corrected with a two-sample polynomial kernel. Output is
// delayed by one sample so the correction can reach the sample *before* an
// event: an event at fraction p (0 < p <= 1) of the interval between the
// previous and the current sample gets
//   step of height h:  prev += h (1-p)^2 / 2,   cur -= h p^2 / 2
//   slope change m:    prev += m (1-p)^3 / 6,   cur += m p^3 / 6
// (m in output units per sample). Phase may run backwards (through-zero FM).
#pragma once
#include <cmath>

namespace fdam {

struct Osc {
	float phase = 0.f;  // [0, 1)
	bool square = false;
	// Set by process(): whether the phase wrapped forward this sample, and where.
	bool wrapped = false;
	float wrapAt = 0.f;  // p of the wrap, (0, 1]

	// One sample. `inc` = frequency / sample rate (negative runs backwards).
	// `syncAt` in (0, 1] resets the phase to 0 at that point; <= 0 means no sync.
	// Returns the band-limited sample one step late, in about [-1, 1].
	float process(float inc, float syncAt = -1.f) {
		if (inc > 0.45f) inc = 0.45f;
		if (inc < -0.45f) inc = -0.45f;
		wrapped = false;
		cur = 0.f;
		if (syncAt > 0.f && syncAt <= 1.f) {
			run(inc * syncAt, 0.f, syncAt, inc);
			// Reset to 0: a jump in value, and in slope for the triangle.
			float h = value(0.f) - value(phase);
			float m = (slope(0.f) - slope(phase)) * inc;
			event(syncAt, h, m);
			phase = 0.f;
			run(inc * (1.f - syncAt), syncAt, 1.f - syncAt, inc);
		}
		else {
			run(inc, 0.f, 1.f, inc);
		}
		float out = prev;
		prev = value(phase) + cur;
		return out;
	}

	static float tri(float ph) { return 4.f * std::fabs(ph - 0.5f) - 1.f; }

  private:
	float prev = 0.f;  // the delayed sample, already corrected
	float cur = 0.f;   // corrections for the current sample

	float value(float ph) const { return square ? (ph < 0.5f ? 1.f : -1.f) : tri(ph); }
	// d value / d phase (0 for the square away from its edges).
	float slope(float ph) const { return square ? 0.f : (ph < 0.5f ? -4.f : 4.f); }

	void event(float p, float h, float m) {
		float q = 1.f - p;
		prev += h * q * q * 0.5f + m * q * q * q * (1.f / 6.f);
		cur += -h * p * p * 0.5f + m * p * p * p * (1.f / 6.f);
	}

	// Advance the phase by `dphi`, which spans the part [t0, t0 + len] of the
	// sample interval, correcting every crossing of 0.5 and of the wrap point.
	void run(float dphi, float t0, float len, float inc) {
		if (dphi == 0.f) return;
		const double start = phase, end = double(phase) + dphi;
		const bool fwd = dphi > 0.f;
		// Boundaries are the multiples of 0.5 strictly passed: start < b <= end
		// going forward, end <= b < start going backward.
		long k = fwd ? long(std::floor(start * 2.0)) + 1 : long(std::ceil(start * 2.0)) - 1;
		const long kEnd = fwd ? long(std::floor(end * 2.0)) : long(std::ceil(end * 2.0));
		for (; fwd ? k <= kEnd : k >= kEnd; k += fwd ? 1 : -1) {
			const double b = 0.5 * double(k);
			float p = t0 + len * float((b - start) / dphi);
			if (p <= 0.f) p = 1e-6f;
			if (p > 1.f) p = 1.f;
			const bool half = (k & 1) != 0;  // at x.5, not at a wrap
			// Square: falls at 0.5 and rises at the wrap (forward); triangle:
			// slope +8 per phase at 0.5 and -8 at the wrap (forward). Backward
			// travel flips both signs.
			float h = 0.f, m = 0.f;
			if (square)
				h = half ? -2.f : 2.f;
			else
				m = (half ? 8.f : -8.f) * inc;
			if (!fwd) h = -h;
			// m already carries inc's sign, and backward crossings see the
			// regions in reverse order, which flips the slope change once more.
			if (!fwd) m = -m;
			event(p, h, m);
			if (fwd && !half && !wrapped) {
				wrapped = true;
				wrapAt = p;
			}
		}
		double ph = end - std::floor(end);
		if (ph >= 1.0) ph = 0.0;
		phase = float(ph);
	}
};

}  // namespace fdam
