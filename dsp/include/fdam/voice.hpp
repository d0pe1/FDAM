// FDAM voice: the DFAM functional topology (Moog DFAM manual + block diagram,
// see docs/DFAM-REFERENCE.md) as DSP. Grades in comments: [M]/[B] follow the
// published architecture, [I] is our interpretation where Moog publishes no
// transfer curve.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>

#include "osc.hpp"
#include "oversample.hpp"
#include "parts.hpp"

namespace fdam {

constexpr float kC4 = 261.6256f;

// Front-panel state. Knobs 0..1 unless noted.
struct VoiceParams {
	float vcoDecay = 0.25f;
	int seqPitchMod = 0;  // 0 = VCO 1&2, 1 = off, 2 = VCO 2 [M]
	float vco1EgAmt = 0.f, vco2EgAmt = 0.f;  // -1..1, centre = none [M]
	float vco1Freq = -1.f, vco2Freq = 0.f;   // volts, -5..5 (ten octaves around C4) [M range]
	float vco1Shape = 1.f, vco2Shape = 1.f;
	int vco1Model = Osc::Classic, vco2Model = Osc::Classic;
	const WavetableBank* vco1Table = nullptr;  // user tables for the Wavetable model (nullptr: built-in)
	const WavetableBank* vco2Table = nullptr;  // FDAM: Classic, PhaseDistortion, Wavefold  // 0 sine, 1 tri, 2 saw, 3 square, 4 narrow pulse (FDAM; the DFAM has tri/square)
	float fmAmt = 0.f;  // VCO1 -> VCO2 linear FM depth [M]
	bool sync = false;  // VCO2 reset by VCO1 [M]
	float vco1Level = 0.7f, noiseLevel = 0.f, vco2Level = 0.7f;
	bool vcfHighpass = false;
	float cutoff = 0.6f;     // 20 Hz .. 20 kHz [M range]
	float resonance = 0.f;
	float vcfDecay = 0.3f;
	float vcfEgAmt = 0.f;    // -1..1 [M]
	float noiseVcfMod = 0.f;
	bool vcaSlowAttack = false;  // 1 ms / 100 ms [M]
	float vcaDecay = 0.3f;
	float volume = 0.8f;
	// FDAM additions (not on the DFAM):
	float pitchCurve = -0.6f;  // VCO EG curve, -1 sharp .. 0 linear .. +1 late drop
	int oversample = 1;        // 1, 2 or 4: the audio path's rate multiple
	float parallel = 0.f;      // unfiltered mixer signal added after the filter
	// How VCO1 acts on VCO2; fmAmt is the depth for every mode.
	enum Interaction { LinearFM, PhaseMod, RingMod, Crossfold, ShapeMod, FeedbackFM, kInteractions };
	int interaction = LinearFM;
	// ABUSE (Abuse::Algo), before the filter or after it; 0 = off.
	int abuseAlgo = Abuse::Fold;
	float abuseAmt = 0.f, abuseChar = 0.5f;
	bool abusePost = false;
};

// Per-sample inputs, already resolved by the caller: a normalled jack that is
// unpatched carries its default here (velocity = the step's, etc.).
struct VoiceIn {
	bool trigger = false;     // rising edge this sample: fire all three EGs [M]
	float velocity = 5.f;     // 0..5 V, latched at the trigger, peak of all three EGs [M]
	float stepPitch = 0.f;    // -5..5 V, routed by seqPitchMod [M]
	float vco1Cv = 0.f, vco2Cv = 0.f;  // 1 V/oct, added [M]
	float fmAmtCv = 0.f;      // 0..8 V, added to the FM depth [M]
	float vco1ShapeCv = 0.f, vco2ShapeCv = 0.f;
	float abuseCv = 0.f;  // FDAM: -5..5 V, added to ABUSE (5 V = the whole range)  // FDAM: -5..5 V, 1.25 V per SHAPE mark (5 V spans the range)
	float vcoDecayCv = 0.f, vcfDecayCv = 0.f, vcaDecayCv = 0.f;  // -5..5 V, added [M]
	float noiseLevelCv = 0.f;  // 0..8 V, added [M]
	float vcaCv = 0.f;         // 0..8 V, added to the VCA EG [M]
	bool extAudioPatched = false;  // replaces noise in the mixer only [M]
	float extAudio = 0.f;          // 10 Vpp nominal
	bool vcfModPatched = false;    // replaces noise as the filter-mod source [M]
	float vcfMod = 0.f;            // -5..5 V
};

struct VoiceOut {
	float vca = 0.f;                           // -5..5 V
	float vcaEg = 0.f, vcfEg = 0.f, vcoEg = 0.f;  // 0..8 V
	float vco1 = 0.f, vco2 = 0.f;              // -5..5 V, ahead of the mixer [M]
};

struct Voice {
	Osc osc1, osc2;
	DecayEnv vcoEg, vcfEg, vcaEg;
	Ladder vcf;
	Noise noise;
	Decimator decVca, decVco1, decVco2;
	Abuse abuse;
	float pmPrev = 0.f, fbPrev = 0.f;  // phase-mod and feedback state
	float outDcX = 0.f, outDcY = 0.f;  // DC blocker before the VCA while ABUSE is on
	float sampleRate = 48000.f;

	VoiceOut process(const VoiceParams& P, const VoiceIn& in) {
		const float dt = 1.f / sampleRate;
		VoiceOut o;

		// Envelopes: one trigger, one latched velocity, three EGs [M].
		if (in.trigger) {
			float v = in.velocity / 5.f;
			v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
			vcoEg.trigger(v);
			vcfEg.trigger(v);
			vcaEg.trigger(v);
		}
		const float eVco = vcoEg.process(dt, 0.001f, vcoT.get(P.vcoDecay + in.vcoDecayCv / 10.f), P.pitchCurve);
		const float eVcf = vcfEg.process(dt, 0.001f, vcfT.get(P.vcfDecay + in.vcfDecayCv / 10.f), -0.5f);
		const float eVca = vcaEg.process(dt, P.vcaSlowAttack ? 0.1f : 0.001f,
		                                 vcaT.get(P.vcaDecay + in.vcaDecayCv / 10.f), -0.5f);

		// Pitch: knob + CV + routed step pitch + signed VCO EG (up to 5 octaves) [M/I].
		const float route1 = P.seqPitchMod == 0 ? 1.f : 0.f;
		const float route2 = P.seqPitchMod != 1 ? 1.f : 0.f;
		const float v1 = P.vco1Freq + in.vco1Cv + route1 * in.stepPitch + P.vco1EgAmt * 5.f * eVco;
		const float v2 = P.vco2Freq + in.vco2Cv + route2 * in.stepPitch + P.vco2EgAmt * 5.f * eVco;
		const float f1 = kC4 * std::exp2(clampV(v1));
		const float f2exp = kC4 * std::exp2(clampV(v2));

		osc1.model = P.vco1Model;
		osc2.model = P.vco2Model;
		osc1.table = P.vco1Table;
		osc2.table = P.vco2Table;
		osc1.shape = P.vco1Shape + in.vco1ShapeCv * 0.8f;
		osc2.shape = P.vco2Shape + in.vco2ShapeCv * 0.8f;
		// The audio path runs at `oversample` x the rate, then is decimated:
		// FM, sync, folding and the saturating stages alias far less [I].
		const int os = (P.oversample == 2 || P.oversample == 4) ? P.oversample : 1;
		decVca.factor = decVco1.factor = decVco2.factor = os;
		const float dto = dt / float(os), srO = sampleRate * float(os);
		// Linear FM: Hz deviation proportional to VCO1's signal, depth squared
		// for a usable knob; may push VCO2 through zero [M linear; I depth].
		float fm = P.fmAmt + in.fmAmtCv / 8.f;
		fm = fm < 0.f ? 0.f : (fm > 1.f ? 1.f : fm);
		float nl = P.noiseLevel + in.noiseLevelCv / 8.f;
		nl = nl < 0.f ? 0.f : (nl > 1.f ? 1.f : nl);
		// VCA: EG + CV, then volume [M].
		float gain = eVca + in.vcaCv / 8.f;
		gain = gain < 0.f ? 0.f : (gain > 1.5f ? 1.5f : gain);
		const float cutoffOct = 4.3219f + P.cutoff * 9.9658f + P.vcfEgAmt * 8.f * eVcf;  // log2(20) .. log2(20000) + EG
		float yVca[4], y1[4], y2[4];
		const float shape2 = P.vco2Shape + in.vco2ShapeCv * 0.8f;
		float abuseAmt = P.abuseAmt + in.abuseCv / 5.f;
		abuseAmt = abuseAmt < 0.f ? 0.f : (abuseAmt > 1.f ? 1.f : abuseAmt);
		const bool abuseOn = abuseAmt > 0.f;  // off is bit-exact: not even the DC blocker runs
		for (int k = 0; k < os; k++) {
			const float s1 = osc1.process(f1 * dto);
			// VCO1 -> VCO2 interaction, depth fm^2 [M linear FM; I the others].
			const float depth = fm * fm;
			float inc2 = f2exp * dto;
			osc2.shape = shape2;
			switch (P.interaction) {
				case VoiceParams::LinearFM:
					inc2 = (f2exp + depth * 8000.f * s1) * dto;
					break;
				case VoiceParams::PhaseMod: {  // phase offset up to +-2 cycles, as a phase step
					const float pm = depth * 2.f * s1;
					inc2 += pm - pmPrev;
					pmPrev = pm;
					break;
				}
				case VoiceParams::FeedbackFM: {  // VCO2's own last sample as its phase offset
					const float pm = depth * 0.6f * fbPrev;
					inc2 += pm - pmPrev;
					pmPrev = pm;
					break;
				}
				case VoiceParams::ShapeMod:
					osc2.shape = shape2 + depth * 4.f * s1;
					break;
				default:
					break;
			}
			float s2 = osc2.process(inc2, (P.sync && osc1.wrapped) ? osc1.wrapAt : -1.f);
			fbPrev = s2;
			if (P.interaction == VoiceParams::RingMod) s2 += depth * (s1 * s2 - s2);
			else if (P.interaction == VoiceParams::Crossfold)
				s2 += depth * (std::sin(1.5707963f * (s2 + 4.f * depth * s1)) - s2);

			// Mixer: VCO1 + noise/ext + VCO2, saturating when driven [M topology, I curve].
			const float white = noise.next();
			const float third = in.extAudioPatched ? in.extAudio / 5.f : white;
			const float sum = sq(P.vco1Level) * s1 + sq(nl) * third + sq(P.vco2Level) * s2;
			float mix = std::tanh(2.f * sum);
			if (abuseOn && !P.abusePost) mix = abuse.process(mix, P.abuseAlgo, abuseAmt, P.abuseChar, srO);

			// Filter: knob + signed VCF EG (up to 8 octaves) + noise/VCF mod (up to 4) [M/I].
			const float modSrc = in.vcfModPatched ? in.vcfMod / 5.f : white;
			// A whisper of noise lets the ladder self-oscillate from silence, as
			// the analog one does.
			vcf.process(mix + 1e-5f * white, std::exp2(cutoffOct + P.noiseVcfMod * 4.f * modSrc), P.resonance * 4.2f, srO);
			float filtered = P.vcfHighpass ? vcf.hp : vcf.lp;
			filtered += P.parallel * mix;
			if (abuseOn && P.abusePost) filtered = abuse.process(filtered, P.abuseAlgo, abuseAmt, P.abuseChar, srO);
			if (abuseOn) {
				// An abused signal is asymmetric; the saturating filter after a "pre"
				// ABUSE turns that into DC again. Block it before the VCA (10 Hz).
				const float R = 1.f - 6.2831853f * 10.f / srO;
				const float y = filtered - outDcX + R * outDcY;
				outDcX = filtered;
				outDcY = y;
				filtered = y;
			}

			yVca[k] = 5.5f * std::tanh(6.f * P.volume * gain * filtered / 5.5f);  // about +-5 V, soft-limited [I]
			y1[k] = 5.f * s1;
			y2[k] = 5.f * s2;
		}
		o.vca = decVca.process(yVca);
		o.vco1 = decVco1.process(y1);
		o.vco2 = decVco2.process(y2);
		o.vcaEg = 8.f * eVca;
		o.vcfEg = 8.f * eVcf;
		o.vcoEg = 8.f * eVco;
		return o;
	}

  private:
	// Decay time for a knob + CV position, recomputed only when it moves.
	struct DecayTime {
		float knob = -1.f, seconds = 0.f;
		float get(float k) {
			if (k != knob) {
				knob = k;
				seconds = decaySeconds(k);
			}
			return seconds;
		}
	};
	DecayTime vcoT, vcfT, vcaT;
	static float sq(float x) { return x * x; }
	static float clampV(float v) { return v < -8.f ? -8.f : (v > 7.f ? 7.f : v); }
};

}  // namespace fdam
