// FDAM sequencer: 16 steps of pitch, velocity and gate, four address modes.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Transport follows the DFAM [M]: a clock edge advances and fires the step,
// TRIGGER fires the current step without advancing, ADVANCE moves without
// firing. FDAM additions: 16 steps, length, direction, per-step gates, a reset
// input, and addressing by CV:
//   Clocked       the counter picks the step
//   Direct        CV 0..10 V picks the step (a voltage-addressed lookup table)
//   Offset        counter + CV, wrapped
//   Interpolated  CV picks a fractional position; pitch and velocity blend
//                 between neighbours, the gate is the nearest step's
// A reset arms the counter: the next clock plays step 1, so a reset arriving
// with (or just before) the clock never skips the downbeat.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fdam {

constexpr int kSteps = 16;

struct Step {
	float pitch = 0.f;    // -5..5 V
	float velocity = 4.5f;  // 0..5 V
	bool gate = true;
};

enum class Direction { Forward, Backward, Pendulum, Random };
enum class AddressMode { Clocked, Direct, Offset, Interpolated };

struct SeqOut {
	bool trigger = false;  // fire the voice this sample
	int step = 0;          // the step being played (0-based)
	float pitch = 0.f, velocity = 0.f;
	bool gate = false;
};

struct Sequencer {
	Step steps[kSteps];
	int length = kSteps;
	Direction direction = Direction::Forward;
	AddressMode mode = AddressMode::Clocked;

	int counter = 0;
	bool armed = true;  // next clock plays step 0

	void reset() { armed = true; }

	// Move one step without firing (the ADVANCE button).
	void advance() { step(); }

	// One sample. `address` is 0..10 V (ignored in Clocked mode).
	SeqOut process(bool clock, bool fireOnly, bool running, float address) {
		SeqOut o;
		if (length < 1) length = 1;
		if (length > kSteps) length = kSteps;
		if (counter >= length) counter %= length;

		bool fire = false;
		if (clock && running) {
			step();
			fire = true;
		}
		if (fireOnly) fire = true;

		const float a = (address < 0.f ? 0.f : (address > 10.f ? 10.f : address)) / 10.f;
		int idx = counter;
		float pitch, vel;
		bool gate;
		switch (mode) {
			case AddressMode::Direct:
				idx = std::min(int(a * length), length - 1);
				break;
			case AddressMode::Offset:
				idx = (counter + std::min(int(a * length), length - 1)) % length;
				break;
			default:
				break;
		}
		if (mode == AddressMode::Interpolated) {
			const float pos = a * float(length - 1);
			const int i0 = int(pos);
			const int i1 = std::min(i0 + 1, length - 1);
			const float t = pos - float(i0);
			pitch = steps[i0].pitch + (steps[i1].pitch - steps[i0].pitch) * t;
			vel = steps[i0].velocity + (steps[i1].velocity - steps[i0].velocity) * t;
			idx = int(pos + 0.5f);
			gate = steps[idx].gate;
		}
		else {
			pitch = steps[idx].pitch;
			vel = steps[idx].velocity;
			gate = steps[idx].gate;
		}
		o.step = idx;
		o.pitch = pitch;
		o.velocity = vel;
		o.gate = gate;
		o.trigger = fire && gate;
		return o;
	}

  private:
	bool up = true;
	uint32_t rng = 0x2545f491u;

	void step() {
		if (armed) {
			armed = false;
			counter = direction == Direction::Backward ? length - 1 : 0;
			up = true;
			return;
		}
		switch (direction) {
			case Direction::Forward:
				counter = (counter + 1) % length;
				break;
			case Direction::Backward:
				counter = (counter + length - 1) % length;
				break;
			case Direction::Pendulum:
				if (length == 1) {
					counter = 0;
					break;
				}
				if (up && counter >= length - 1) up = false;
				else if (!up && counter <= 0) up = true;
				counter += up ? 1 : -1;
				break;
			case Direction::Random: {
				rng ^= rng << 13;
				rng ^= rng >> 17;
				rng ^= rng << 5;
				counter = int(rng % uint32_t(length));
				break;
			}
		}
	}
};

}  // namespace fdam
