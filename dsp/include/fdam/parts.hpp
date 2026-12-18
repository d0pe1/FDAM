// FDAM building blocks: white noise, the decay envelope, the ladder filter.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>

namespace fdam {

constexpr float kPi = 3.14159265358979f;

struct Noise {
	uint32_t s = 0x9e3779b9u;
	float next() {
		s ^= s << 13;
		s ^= s >> 17;
		s ^= s << 5;
		return float(int32_t(s)) * (1.f / 2147483648.f);
	}
};

// Decay time for a 0..1 knob position: 10 ms .. 10 s, exponential (the
// published VCF EG range; the VCO and VCA EG ranges are not published, U3).
inline float decaySeconds(float knob) {
	if (knob < 0.f) knob = 0.f;
	if (knob > 1.f) knob = 1.f;
	return 0.01f * std::pow(1000.f, knob);
}

// Shape of the decay. x runs 1 -> 0 over the decay time. curve -1 is a sharp
// exponential-like drop, 0 linear, +1 holds and then collapses late.
inline float decayShape(float x, float curve) {
	if (curve < 0.f) return std::pow(x, 1.f - 6.f * curve);
	if (curve > 0.f) return 1.f - std::pow(1.f - x, 1.f + 6.f * curve);
	return x;
}

// Attack-decay envelope, retriggerable. A trigger starts the attack from the
// current level (no click), up to `peak` (the latched velocity), then decays.
struct DecayEnv {
	float out = 0.f;  // 0 .. 1 (x peak)
	void trigger(float peak) {
		this->peak = peak;
		start = out;
		stage = 1;
		pos = 0.f;
	}
	float process(float dt, float attackS, float decayS, float curve) {
		if (stage == 1) {
			pos += dt / attackS;
			if (pos >= 1.f) {
				stage = 2;
				pos = 0.f;
				out = peak;
			}
			else {
				out = start + (peak - start) * pos;
			}
		}
		if (stage == 2) {
			pos += dt / decayS;
			if (pos >= 1.f) {
				stage = 0;
				out = 0.f;
			}
			else {
				out = peak * decayShape(1.f - pos, curve);
			}
		}
		return out;
	}
	bool active() const { return stage != 0; }

  private:
	int stage = 0;  // 0 idle, 1 attack, 2 decay
	float pos = 0.f, peak = 0.f, start = 0.f;
};

// 4-pole ladder, trapezoidal (TPT) one-poles with the feedback loop solved
// implicitly; tanh on the loop input for the analog-style drive. LP is the
// last stage, HP the binomial combination (1 - LP1)^4 of the stage taps.
struct Ladder {
	float s[4] = {0.f, 0.f, 0.f, 0.f};
	float lp = 0.f, hp = 0.f;
	void process(float x, float cutoffHz, float k, float sampleRate) {
		float fc = cutoffHz;
		const float fmax = 0.45f * sampleRate;
		if (fc < 10.f) fc = 10.f;
		if (fc > fmax) fc = fmax;
		const float g = std::tan(kPi * fc / sampleRate);
		const float G = g / (1.f + g), beta = 1.f / (1.f + g);
		const float G2 = G * G, G3 = G2 * G, G4 = G3 * G;
		const float S = G3 * beta * s[0] + G2 * beta * s[1] + G * beta * s[2] + beta * s[3];
		// Resonance makeup keeps the passband from collapsing as k rises.
		float u = (x * (1.f + 0.5f * k) - k * S) / (1.f + k * G4);
		u = std::tanh(u);
		float y[4];
		float in = u;
		for (int i = 0; i < 4; i++) {
			float v = (in - s[i]) * G;
			y[i] = v + s[i];
			s[i] = y[i] + v;
			in = y[i];
		}
		lp = y[3];
		hp = u - 4.f * y[0] + 6.f * y[1] - 4.f * y[2] + y[3];
	}
};

}  // namespace fdam
