// FDAM oscillator: a continuous SHAPE morph with polyBLEP/BLAMP, through-zero
// phase, hard sync.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SHAPE 0..4: 0 sine, 1 triangle, 2 saw, 3 square, 3..4 the pulse narrows from
// 50 % to 10 %. Between the marks the neighbours crossfade. Every wave starts
// at its peak (cos, triangle, falling saw, square high) so blends never cancel.
//
// Discontinuities are corrected with a two-sample polynomial kernel. Output is
// delayed by one sample so the correction can reach the sample *before* an
// event: an event at fraction p (0 < p <= 1) of the interval between the
// previous and the current sample gets
//   step of height h:  prev += h (1-p)^2 / 2,   cur -= h p^2 / 2
//   slope change m:    prev += m (1-p)^3 / 6,   cur += m p^3 / 6
// (m in output units per sample). Corrections add up, so each discontinuity of
// each component wave is handled on its own: the triangle's corners at 0.5 and
// the wrap, the saw's jump at the wrap, the pulse's edges at its width and the
// wrap. Phase may run backwards (through-zero FM).
#pragma once
#include <cmath>

namespace fdam {

struct Osc {
	float phase = 0.f;  // [0, 1)
	float shape = 1.f;  // 0..4, see above
	// Set by process(): whether the phase wrapped forward this sample, and where.
	bool wrapped = false;
	float wrapAt = 0.f;  // p of the wrap, (0, 1]

	// One sample. `inc` = frequency / sample rate (negative runs backwards).
	// `syncAt` in (0, 1] resets the phase to 0 at that point; <= 0 means no sync.
	// Returns the band-limited sample one step late, in about [-1, 1].
	float process(float inc, float syncAt = -1.f) {
		if (inc > 0.45f) inc = 0.45f;
		if (inc < -0.45f) inc = -0.45f;
		mix();
		wrapped = false;
		cur = 0.f;
		if (syncAt > 0.f && syncAt <= 1.f) {
			run(inc * syncAt, 0.f, syncAt, inc);
			// Reset to 0: a jump in value and in slope.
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
	// Component weights and pulse width for the current shape.
	float wSin = 0.f, wTri = 1.f, wSaw = 0.f, wSq = 0.f, pw = 0.5f;

	void mix() {
		float s = shape < 0.f ? 0.f : (shape > 4.f ? 4.f : shape);
		wSin = wTri = wSaw = wSq = 0.f;
		pw = 0.5f;
		if (s < 1.f) {
			wSin = 1.f - s;
			wTri = s;
		}
		else if (s < 2.f) {
			wTri = 2.f - s;
			wSaw = s - 1.f;
		}
		else if (s < 3.f) {
			wSaw = 3.f - s;
			wSq = s - 2.f;
		}
		else {
			wSq = 1.f;
			pw = 0.5f - 0.4f * (s - 3.f);
		}
	}

	float value(float ph) const {
		float v = 0.f;
		if (wSin != 0.f) v += wSin * std::cos(6.2831853f * ph);
		if (wTri != 0.f) v += wTri * tri(ph);
		if (wSaw != 0.f) v += wSaw * (1.f - 2.f * ph);
		// The pulse without its DC: a narrow pulse must not push the filter.
		if (wSq != 0.f) v += wSq * ((ph < pw ? 1.f : -1.f) - (2.f * pw - 1.f));
		return v;
	}
	// d value / d phase.
	float slope(float ph) const {
		float d = 0.f;
		if (wSin != 0.f) d -= wSin * 6.2831853f * std::sin(6.2831853f * ph);
		if (wTri != 0.f) d += wTri * (ph < 0.5f ? -4.f : 4.f);
		if (wSaw != 0.f) d -= wSaw * 2.f;
		return d;
	}

	void event(float p, float h, float m) {
		float q = 1.f - p;
		prev += h * q * q * 0.5f + m * q * q * q * (1.f / 6.f);
		cur += -h * p * p * 0.5f + m * p * p * p * (1.f / 6.f);
	}

	// Calls f(p) for every crossing of phase position b (+ n) while the phase
	// moves by `dphi` from `start`, p being the crossing's place in the sample.
	template <typename F>
	static void crossings(double start, float dphi, double b, float t0, float len, F f) {
		const double end = start + dphi;
		const bool fwd = dphi > 0.f;
		// Forward: start < b + n <= end. Backward: end <= b + n < start.
		long n = fwd ? long(std::floor(start - b)) + 1 : long(std::ceil(start - b)) - 1;
		const long nEnd = fwd ? long(std::floor(end - b)) : long(std::ceil(end - b));
		for (; fwd ? n <= nEnd : n >= nEnd; n += fwd ? 1 : -1) {
			float p = t0 + len * float((b + double(n) - start) / dphi);
			if (p <= 0.f) p = 1e-6f;
			if (p > 1.f) p = 1.f;
			f(p);
		}
	}

	// Advance the phase by `dphi`, which spans the part [t0, t0 + len] of the
	// sample interval, correcting every discontinuity crossed on the way.
	void run(float dphi, float t0, float len, float inc) {
		if (dphi == 0.f) return;
		const double start = phase;
		const bool fwd = dphi > 0.f;
		const float dir = fwd ? 1.f : -1.f;
		// Wrap (phase 1 -> 0 going forward): saw +2, pulse +2, triangle corner
		// (slope -8 per phase). Backward travel reverses the jumps; the slope
		// change keeps its sign relation to inc (see the triangle note below).
		crossings(start, dphi, 1.0, t0, len, [&](float p) {
			const float h = dir * 2.f * (wSaw + wSq);
			const float m = -dir * 8.f * wTri * inc;
			event(p, h, m);
			if (fwd && !wrapped) {
				wrapped = true;
				wrapAt = p;
			}
		});
		// Triangle corner at 0.5: slope +8 per phase going forward.
		if (wTri != 0.f)
			crossings(start, dphi, 0.5, t0, len, [&](float p) { event(p, 0.f, dir * 8.f * wTri * inc); });
		// Pulse falling edge at its width.
		if (wSq != 0.f)
			crossings(start, dphi, double(pw), t0, len, [&](float p) { event(p, -dir * 2.f * wSq, 0.f); });
		const double end = start + dphi;
		double ph = end - std::floor(end);
		if (ph >= 1.0) ph = 0.0;
		phase = float(ph);
	}
};

}  // namespace fdam
