// FDAM: Fenomenal Drums Assortment Mother. One DFAM-topology percussion voice
// with a 16-step sequencer. Two side by side make the double: patch A's
// TRIGGER/VELOCITY/PITCH outs into B for one sequence driving two voices.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fdam/sequencer.hpp>
#include <fdam/voice.hpp>

#include <osdialog.h>

#include <algorithm>
#include <atomic>
#include <memory>

#include "plugin.hpp"

namespace {
// SHAPE 0..4 by name: the marks, the blend between them, the pulse width.
// Names of the oscillator models, in fdam::Osc::Model order.
const std::vector<std::string> kModelNames = {"Classic (sine, tri, saw, square, pulse)", "Phase distortion (CZ-style)",
                                              "Wavefold (sine folder)", "Wavetable (8 built-in frames)"};
const char* const kModelShort[] = {"CLASSIC", "PHASE DIST", "WAVEFOLD", "WAVETABLE"};

// SHAPE by name, for the oscillator's current model.
struct ShapeQuantity : ParamQuantity {
	const int* model = nullptr;
	const std::atomic<const fdam::WavetableBank*>* table = nullptr;  // the VCO's user table, if any
	std::string getDisplayValueString() override {
		static const char* names[] = {"Sine", "Triangle", "Saw", "Square"};
		const float s = getValue();
		const int m = model ? *model : 0;
		if (m == fdam::Osc::PhaseDistortion) return string::f("Phase distortion %.0f %%", s * 25.f);
		if (m == fdam::Osc::Wavefold) return string::f("Fold %.0f %% (gain %.1f)", s * 25.f, 1.f + 7.f * s / 4.f);
		if (m == fdam::Osc::Wavetable) {
			const fdam::WavetableBank* user = table ? table->load() : nullptr;
			const fdam::WavetableBank& b = user ? *user : fdam::wavetables();
			const int nf = b.frames();
			const float pos = s / 4.f * float(nf - 1);
			const int f = std::min((int)pos, nf - 1);
			const float fr = pos - f;
			if (fr < 0.02f || f == nf - 1) return b.frameName(f);
			if (fr > 0.98f) return b.frameName(f + 1);
			return string::f("%s > %s %.0f %%", b.frameName(f).c_str(), b.frameName(f + 1).c_str(), fr * 100.f);
		}
		if (s > 3.02f) return string::f("Pulse %.0f %%", 50.f - 40.f * (s - 3.f));
		const int i = std::min((int)s, 3);
		const float f = s - i;
		if (f < 0.02f || i == 3) return names[i];
		if (f > 0.98f) return names[i + 1];
		return string::f("%s > %s %.0f %%", names[i], names[i + 1], f * 100.f);
	}
};
constexpr float kTempoDefault = 0.35266f;  // 8 Hz = 16ths at 120 BPM
}

struct Fdam : Module {
	enum ParamId {
		VCO_DECAY_PARAM,
		SEQ_PITCH_PARAM,
		VCO1_EG_PARAM,
		VCO1_FREQ_PARAM,
		VCO1_WAVE_PARAM,
		FM_PARAM,
		SYNC_PARAM,
		VCO2_EG_PARAM,
		VCO2_FREQ_PARAM,
		VCO2_WAVE_PARAM,
		VCO1_LEVEL_PARAM,
		NOISE_LEVEL_PARAM,
		VCO2_LEVEL_PARAM,
		VCF_MODE_PARAM,
		CUTOFF_PARAM,
		RESONANCE_PARAM,
		VCF_DECAY_PARAM,
		VCF_EG_PARAM,
		NOISE_VCF_PARAM,
		VCA_ATTACK_PARAM,
		VCA_DECAY_PARAM,
		VOLUME_PARAM,
		PITCH_CURVE_PARAM,
		PARALLEL_PARAM,
		TEMPO_PARAM,
		RUN_PARAM,
		ADVANCE_PARAM,
		TRIGGER_PARAM,
		LENGTH_PARAM,
		DIRECTION_PARAM,
		ADDRESS_MODE_PARAM,
		ENUMS(STEP_PITCH_PARAM, fdam::kSteps),
		ENUMS(STEP_VELOCITY_PARAM, fdam::kSteps),
		ENUMS(STEP_GATE_PARAM, fdam::kSteps),
		ENUMS(STEP_PROB_PARAM, fdam::kSteps),
		ENUMS(STEP_RATCHET_PARAM, fdam::kSteps),
		PAGE_PARAM,
		PARAMS_LEN
	};
	enum InputId {
		TRIGGER_INPUT,
		VELOCITY_INPUT,
		VCA_CV_INPUT,
		VCA_DECAY_INPUT,
		EXT_AUDIO_INPUT,
		VCF_DECAY_INPUT,
		NOISE_LEVEL_INPUT,
		VCO_DECAY_INPUT,
		VCF_MOD_INPUT,
		VCO1_CV_INPUT,
		FM_INPUT,
		VCO2_CV_INPUT,
		TEMPO_INPUT,
		CLOCK_INPUT,
		RESET_INPUT,
		RUN_INPUT,
		ADDRESS_INPUT,
		VCO1_SHAPE_INPUT,
		VCO2_SHAPE_INPUT,
		INPUTS_LEN
	};
	enum OutputId {
		VCA_OUTPUT,
		VCA_EG_OUTPUT,
		VCF_EG_OUTPUT,
		VCO_EG_OUTPUT,
		VCO1_OUTPUT,
		VCO2_OUTPUT,
		TRIGGER_OUTPUT,
		VELOCITY_OUTPUT,
		PITCH_OUTPUT,
		OUTPUTS_LEN
	};
	enum LightId { ENUMS(STEP_LIGHT, fdam::kSteps * 3), RUN_LIGHT, LIGHTS_LEN };

	fdam::Voice voice;
	fdam::Sequencer seq;
	int vcoModel[2] = {fdam::Osc::Classic, fdam::Osc::Classic};  // right-click menu; saved with the patch
	int oversample = 2;  // 1, 2 or 4 (right-click menu); 2x already removes audible-band aliasing

	// User wavetables for the Wavetable model. The audio thread reads tablePtr;
	// the UI thread owns the banks and keeps the one it replaced until the next
	// swap, so a sample already reading it never touches freed memory.
	std::shared_ptr<const fdam::WavetableBank> table[2], retired[2];
	std::atomic<const fdam::WavetableBank*> tablePtr[2];
	std::string tablePath[2];   // "" = the built-in table
	std::string tableError[2];  // why the last load failed, if it did

	// UI thread. "" selects the built-in table.
	bool setTable(int v, const std::string& path) {
		std::shared_ptr<const fdam::WavetableBank> b;
		if (!path.empty()) {
			std::string err;
			b = fdam::loadWavetable(path, &err);
			if (!b) {
				tableError[v] = err;
				return false;
			}
		}
		retired[v] = table[v];
		table[v] = b;
		tablePtr[v].store(b.get());
		tablePath[v] = path;
		tableError[v].clear();
		return true;
	}
	int playing = 0;

	dsp::SchmittTrigger clockTrig, resetTrig, trigInTrig, advanceTrig, triggerTrig;
	dsp::PulseGenerator trigOut;
	float tempoPhase = 0.f;
	dsp::ClockDivider lightDivider;

	Fdam() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		fdam::wavetables();  // build the shared bank here (~30 ms once), never in the audio thread
		const float c4 = fdam::kC4;
		// Oscillators
		configParam(VCO_DECAY_PARAM, 0.f, 1.f, 0.25f, "VCO decay", " s", 1000.f, 0.01f);
		configSwitch(SEQ_PITCH_PARAM, 0.f, 2.f, 0.f, "Seq pitch mod", {"VCO 1 & 2", "Off", "VCO 2"});
		configParam(VCO1_EG_PARAM, -1.f, 1.f, 0.f, "VCO 1 EG amount", " %", 0.f, 100.f);
		configParam(VCO1_FREQ_PARAM, -5.f, 5.f, -1.f, "VCO 1 frequency", " Hz", 2.f, c4);
		tablePtr[0].store(nullptr);
		tablePtr[1].store(nullptr);
		ShapeQuantity* q1 = configParam<ShapeQuantity>(VCO1_WAVE_PARAM, 0.f, 4.f, 3.f, "VCO 1 shape");
		q1->model = &vcoModel[0];
		q1->table = &tablePtr[0];
		configParam(FM_PARAM, 0.f, 1.f, 0.f, "1 -> 2 FM amount", " %", 0.f, 100.f);
		configSwitch(SYNC_PARAM, 0.f, 1.f, 0.f, "Hard sync", {"Off", "On"});
		configParam(VCO2_EG_PARAM, -1.f, 1.f, 0.f, "VCO 2 EG amount", " %", 0.f, 100.f);
		configParam(VCO2_FREQ_PARAM, -5.f, 5.f, 0.f, "VCO 2 frequency", " Hz", 2.f, c4);
		ShapeQuantity* q2 = configParam<ShapeQuantity>(VCO2_WAVE_PARAM, 0.f, 4.f, 3.f, "VCO 2 shape");
		q2->model = &vcoModel[1];
		q2->table = &tablePtr[1];
		configParam(PITCH_CURVE_PARAM, -1.f, 1.f, -0.6f, "VCO EG curve (sharp / linear / late drop)", " %", 0.f, 100.f);
		// Mixer
		configParam(VCO1_LEVEL_PARAM, 0.f, 1.f, 0.7f, "VCO 1 level", " %", 0.f, 100.f);
		configParam(NOISE_LEVEL_PARAM, 0.f, 1.f, 0.f, "Noise / ext level", " %", 0.f, 100.f);
		configParam(VCO2_LEVEL_PARAM, 0.f, 1.f, 0.7f, "VCO 2 level", " %", 0.f, 100.f);
		configParam(PARALLEL_PARAM, 0.f, 1.f, 0.f, "Parallel (unfiltered mix after the filter)", " %", 0.f, 100.f);
		// Filter
		configSwitch(VCF_MODE_PARAM, 0.f, 1.f, 0.f, "VCF mode", {"Low-pass", "High-pass"});
		configParam(CUTOFF_PARAM, 0.f, 1.f, 0.6f, "Cutoff", " Hz", 1000.f, 20.f);
		configParam(RESONANCE_PARAM, 0.f, 1.f, 0.f, "Resonance", " %", 0.f, 100.f);
		configParam(VCF_DECAY_PARAM, 0.f, 1.f, 0.3f, "VCF decay", " s", 1000.f, 0.01f);
		configParam(VCF_EG_PARAM, -1.f, 1.f, 0.f, "VCF EG amount", " %", 0.f, 100.f);
		configParam(NOISE_VCF_PARAM, 0.f, 1.f, 0.f, "Noise / VCF mod", " %", 0.f, 100.f);
		// Amp
		configSwitch(VCA_ATTACK_PARAM, 0.f, 1.f, 0.f, "VCA EG attack", {"Fast (1 ms)", "Slow (100 ms)"});
		configParam(VCA_DECAY_PARAM, 0.f, 1.f, 0.3f, "VCA decay", " s", 1000.f, 0.01f);
		configParam(VOLUME_PARAM, 0.f, 1.f, 0.8f, "Volume", " %", 0.f, 100.f);
		// Sequencer
		configParam(TEMPO_PARAM, 0.f, 1.f, kTempoDefault, "Tempo (internal clock, used when CLOCK is unpatched)", " Hz", 1000.f, 0.7f);
		configSwitch(RUN_PARAM, 0.f, 1.f, 1.f, "Run / stop", {"Stopped", "Running"});
		configButton(ADVANCE_PARAM, "Advance (move one step without firing)");
		configButton(TRIGGER_PARAM, "Trigger (fire the current step without moving)");
		configParam(LENGTH_PARAM, 1.f, 16.f, 8.f, "Length", " steps")->snapEnabled = true;
		configSwitch(DIRECTION_PARAM, 0.f, 3.f, 0.f, "Direction", {"Forward", "Backward", "Pendulum", "Random"});
		configSwitch(ADDRESS_MODE_PARAM, 0.f, 3.f, 0.f, "Address mode",
		             {"Clocked", "Direct (CV picks the step)", "Offset (counter + CV)", "Interpolated (CV blends steps)"});
		configSwitch(PAGE_PARAM, 0.f, 1.f, 0.f, "Step knobs show", {"Pitch / velocity", "Probability / ratchets"});
		for (int i = 0; i < fdam::kSteps; i++) {
			configParam(STEP_PITCH_PARAM + i, -5.f, 5.f, 0.f, string::f("Step %d pitch", i + 1), " V");
			configParam(STEP_VELOCITY_PARAM + i, 0.f, 5.f, 4.5f, string::f("Step %d velocity", i + 1), " V");
			configSwitch(STEP_GATE_PARAM + i, 0.f, 1.f, 1.f, string::f("Step %d gate", i + 1), {"Off", "On"});
			configParam(STEP_PROB_PARAM + i, 0.f, 1.f, 1.f, string::f("Step %d probability", i + 1), " %", 0.f, 100.f);
			configSwitch(STEP_RATCHET_PARAM + i, 1.f, 4.f, 1.f, string::f("Step %d ratchets", i + 1), {"1 hit", "2 hits", "3 hits", "4 hits"});
		}
		// Transport state is not sound: keep it out of Randomize.
		for (int id : {TEMPO_PARAM, RUN_PARAM, LENGTH_PARAM, DIRECTION_PARAM, ADDRESS_MODE_PARAM, VOLUME_PARAM, PAGE_PARAM})
			paramQuantities[id]->randomizeEnabled = false;

		configInput(TRIGGER_INPUT, "Trigger (replaces the sequencer's)");
		configInput(VELOCITY_INPUT, "Velocity 0-5 V (replaces the step's)");
		configInput(VCA_CV_INPUT, "VCA CV 0-8 V (added)");
		configInput(VCA_DECAY_INPUT, "VCA decay CV");
		configInput(EXT_AUDIO_INPUT, "External audio (replaces noise in the mixer)");
		configInput(VCF_DECAY_INPUT, "VCF decay CV");
		configInput(NOISE_LEVEL_INPUT, "Noise level CV 0-8 V");
		configInput(VCO_DECAY_INPUT, "VCO decay CV");
		configInput(VCF_MOD_INPUT, "VCF mod (replaces noise as the filter mod source)");
		configInput(VCO1_CV_INPUT, "VCO 1 pitch 1 V/oct");
		configInput(FM_INPUT, "1 -> 2 FM amount CV 0-8 V");
		configInput(VCO2_CV_INPUT, "VCO 2 pitch 1 V/oct");
		configInput(TEMPO_INPUT, "Tempo CV 1 V/oct");
		configInput(CLOCK_INPUT, "Clock (advances and fires)");
		configInput(RESET_INPUT, "Reset (next clock plays step 1)");
		configInput(RUN_INPUT, "Run gate (high runs)");
		configInput(ADDRESS_INPUT, "Address 0-10 V");
		configInput(VCO1_SHAPE_INPUT, "VCO 1 shape CV (5 V = the whole range)");
		configInput(VCO2_SHAPE_INPUT, "VCO 2 shape CV (5 V = the whole range)");
		configOutput(VCA_OUTPUT, "Audio");
		configOutput(VCA_EG_OUTPUT, "VCA EG");
		configOutput(VCF_EG_OUTPUT, "VCF EG");
		configOutput(VCO_EG_OUTPUT, "VCO EG");
		configOutput(VCO1_OUTPUT, "VCO 1");
		configOutput(VCO2_OUTPUT, "VCO 2");
		configOutput(TRIGGER_OUTPUT, "Trigger");
		configOutput(VELOCITY_OUTPUT, "Velocity");
		configOutput(PITCH_OUTPUT, "Pitch");
		lightDivider.setDivision(64);
	}

	void onSampleRateChange(const SampleRateChangeEvent& e) override { voice.sampleRate = e.sampleRate; }

	void onReset() override {
		vcoModel[0] = vcoModel[1] = fdam::Osc::Classic;
		oversample = 2;
		setTable(0, "");
		setTable(1, "");
	}

	json_t* dataToJson() override {
		json_t* root = json_object();
		json_object_set_new(root, "vco1Model", json_integer(vcoModel[0]));
		json_object_set_new(root, "vco2Model", json_integer(vcoModel[1]));
		json_object_set_new(root, "oversample", json_integer(oversample));
		// The table's absolute path, and its path below a wavetable folder so the
		// patch still finds it on a machine where that folder lives elsewhere.
		for (int v = 0; v < 2; v++) {
			if (tablePath[v].empty()) continue;
			json_object_set_new(root, v ? "vco2Table" : "vco1Table", json_string(tablePath[v].c_str()));
			const std::string rel = relativeToRoots(tablePath[v]);
			if (!rel.empty()) json_object_set_new(root, v ? "vco2TableRel" : "vco1TableRel", json_string(rel.c_str()));
		}
		return root;
	}

	// The path of `path` below one of the wavetable folders, or "".
	static std::string relativeToRoots(const std::string& path) {
		auto norm = [](std::string s) {
			for (char& c : s) c = (c == '\\') ? '/' : char(std::tolower((unsigned char)c));
			return s;
		};
		const std::string p = norm(path);
		for (const std::string& r : fdamSettings().wavetableRoots) {
			std::string rr = norm(r);
			if (!rr.empty() && rr.back() != '/') rr += '/';
			if (p.size() > rr.size() && p.compare(0, rr.size(), rr) == 0) return path.substr(rr.size());
		}
		return "";
	}

	void dataFromJson(json_t* root) override {
		const int n = (int)kModelNames.size();
		if (json_t* v = json_object_get(root, "vco1Model")) vcoModel[0] = clamp((int)json_integer_value(v), 0, n - 1);
		if (json_t* v = json_object_get(root, "vco2Model")) vcoModel[1] = clamp((int)json_integer_value(v), 0, n - 1);
		if (json_t* v = json_object_get(root, "oversample")) {
			const int o = (int)json_integer_value(v);
			oversample = (o == 1 || o == 4) ? o : 2;
		}
		for (int v = 0; v < 2; v++) {
			json_t* abs = json_object_get(root, v ? "vco2Table" : "vco1Table");
			json_t* rel = json_object_get(root, v ? "vco2TableRel" : "vco1TableRel");
			if (!json_is_string(abs)) {
				setTable(v, "");
				continue;
			}
			const std::string path = json_string_value(abs);
			bool ok = system::isFile(path) && setTable(v, path);
			if (!ok && json_is_string(rel)) {
				for (const std::string& r : fdamSettings().wavetableRoots) {
					const std::string cand = r + "/" + json_string_value(rel);
					if (system::isFile(cand) && setTable(v, cand)) {
						ok = true;
						break;
					}
				}
			}
			if (!ok) {
				// Keep the path so saving does not lose it; play the built-in table.
				setTable(v, "");
				tablePath[v] = path;
				tableError[v] = "not found: " + path;
			}
		}
	}

	void process(const ProcessArgs& args) override {
		voice.sampleRate = args.sampleRate;

		// The step knobs are the pattern.
		for (int i = 0; i < fdam::kSteps; i++) {
			seq.steps[i].pitch = params[STEP_PITCH_PARAM + i].getValue();
			seq.steps[i].velocity = params[STEP_VELOCITY_PARAM + i].getValue();
			seq.steps[i].gate = params[STEP_GATE_PARAM + i].getValue() > 0.5f;
			seq.steps[i].probability = params[STEP_PROB_PARAM + i].getValue();
			seq.steps[i].ratchet = (int)params[STEP_RATCHET_PARAM + i].getValue();
		}

		// Transport.
		bool clock;
		if (inputs[CLOCK_INPUT].isConnected()) {
			clock = clockTrig.process(inputs[CLOCK_INPUT].getVoltage(), 0.1f, 1.f);
		}
		else {
			const float hz = 0.7f * std::pow(1000.f, params[TEMPO_PARAM].getValue()) *
			                 std::exp2(clamp(inputs[TEMPO_INPUT].getVoltage(), -5.f, 5.f));
			tempoPhase += hz * args.sampleTime;
			clock = tempoPhase >= 1.f;
			if (clock) tempoPhase -= std::floor(tempoPhase);
		}
		const bool running = inputs[RUN_INPUT].isConnected() ? inputs[RUN_INPUT].getVoltage() >= 1.f
		                                                     : params[RUN_PARAM].getValue() > 0.5f;
		if (resetTrig.process(inputs[RESET_INPUT].getVoltage(), 0.1f, 1.f)) {
			seq.reset();
			tempoPhase = 0.f;
		}
		if (advanceTrig.process(params[ADVANCE_PARAM].getValue())) seq.advance();
		const bool fireOnly = triggerTrig.process(params[TRIGGER_PARAM].getValue());

		seq.length = (int)params[LENGTH_PARAM].getValue();
		seq.direction = (fdam::Direction)(int)params[DIRECTION_PARAM].getValue();
		seq.mode = (fdam::AddressMode)(int)params[ADDRESS_MODE_PARAM].getValue();
		const fdam::SeqOut so = seq.process(clock, fireOnly, running, inputs[ADDRESS_INPUT].getVoltage());
		playing = so.step;
		if (so.trigger) trigOut.trigger(1e-3f);

		// Voice.
		fdam::VoiceParams P;
		P.vcoDecay = params[VCO_DECAY_PARAM].getValue();
		P.seqPitchMod = (int)params[SEQ_PITCH_PARAM].getValue();
		P.vco1EgAmt = params[VCO1_EG_PARAM].getValue();
		P.vco2EgAmt = params[VCO2_EG_PARAM].getValue();
		P.vco1Freq = params[VCO1_FREQ_PARAM].getValue();
		P.vco2Freq = params[VCO2_FREQ_PARAM].getValue();
		P.vco1Shape = params[VCO1_WAVE_PARAM].getValue();
		P.vco2Shape = params[VCO2_WAVE_PARAM].getValue();
		P.vco1Model = vcoModel[0];
		P.vco2Model = vcoModel[1];
		P.oversample = oversample;
		P.vco1Table = tablePtr[0].load(std::memory_order_acquire);
		P.vco2Table = tablePtr[1].load(std::memory_order_acquire);
		P.fmAmt = params[FM_PARAM].getValue();
		P.sync = params[SYNC_PARAM].getValue() > 0.5f;
		P.vco1Level = params[VCO1_LEVEL_PARAM].getValue();
		P.noiseLevel = params[NOISE_LEVEL_PARAM].getValue();
		P.vco2Level = params[VCO2_LEVEL_PARAM].getValue();
		P.vcfHighpass = params[VCF_MODE_PARAM].getValue() > 0.5f;
		P.cutoff = params[CUTOFF_PARAM].getValue();
		P.resonance = params[RESONANCE_PARAM].getValue();
		P.vcfDecay = params[VCF_DECAY_PARAM].getValue();
		P.vcfEgAmt = params[VCF_EG_PARAM].getValue();
		P.noiseVcfMod = params[NOISE_VCF_PARAM].getValue();
		P.vcaSlowAttack = params[VCA_ATTACK_PARAM].getValue() > 0.5f;
		P.vcaDecay = params[VCA_DECAY_PARAM].getValue();
		P.volume = params[VOLUME_PARAM].getValue();
		P.pitchCurve = params[PITCH_CURVE_PARAM].getValue();
		P.parallel = params[PARALLEL_PARAM].getValue();

		fdam::VoiceIn in;
		if (inputs[TRIGGER_INPUT].isConnected())
			in.trigger = trigInTrig.process(inputs[TRIGGER_INPUT].getVoltage(), 0.1f, 1.f) || fireOnly;
		else
			in.trigger = so.trigger;
		in.velocity = inputs[VELOCITY_INPUT].isConnected() ? inputs[VELOCITY_INPUT].getVoltage() : so.velocity;
		in.stepPitch = so.pitch;
		in.vco1Cv = inputs[VCO1_CV_INPUT].getVoltage();
		in.vco2Cv = inputs[VCO2_CV_INPUT].getVoltage();
		in.fmAmtCv = inputs[FM_INPUT].getVoltage();
		in.vcoDecayCv = inputs[VCO_DECAY_INPUT].getVoltage();
		in.vcfDecayCv = inputs[VCF_DECAY_INPUT].getVoltage();
		in.vcaDecayCv = inputs[VCA_DECAY_INPUT].getVoltage();
		in.noiseLevelCv = inputs[NOISE_LEVEL_INPUT].getVoltage();
		in.vcaCv = inputs[VCA_CV_INPUT].getVoltage();
		in.extAudioPatched = inputs[EXT_AUDIO_INPUT].isConnected();
		in.extAudio = inputs[EXT_AUDIO_INPUT].getVoltage();
		in.vcfModPatched = inputs[VCF_MOD_INPUT].isConnected();
		in.vcfMod = inputs[VCF_MOD_INPUT].getVoltage();
		in.vco1ShapeCv = inputs[VCO1_SHAPE_INPUT].getVoltage();
		in.vco2ShapeCv = inputs[VCO2_SHAPE_INPUT].getVoltage();
		const fdam::VoiceOut o = voice.process(P, in);

		outputs[VCA_OUTPUT].setVoltage(o.vca);
		outputs[VCA_EG_OUTPUT].setVoltage(o.vcaEg);
		outputs[VCF_EG_OUTPUT].setVoltage(o.vcfEg);
		outputs[VCO_EG_OUTPUT].setVoltage(o.vcoEg);
		outputs[VCO1_OUTPUT].setVoltage(o.vco1);
		outputs[VCO2_OUTPUT].setVoltage(o.vco2);
		outputs[TRIGGER_OUTPUT].setVoltage(trigOut.process(args.sampleTime) ? 10.f : 0.f);
		outputs[VELOCITY_OUTPUT].setVoltage(so.velocity);
		outputs[PITCH_OUTPUT].setVoltage(so.pitch);

		if (lightDivider.process()) {
			const float t = args.sampleTime * lightDivider.getDivision();
			for (int i = 0; i < fdam::kSteps; i++) {
				const bool inRange = i < seq.length;
				// Red: the playing step; green: gate on (dim outside the length).
				lights[STEP_LIGHT + 3 * i + 0].setBrightnessSmooth(i == playing ? 1.f : 0.f, t);
				lights[STEP_LIGHT + 3 * i + 1].setBrightness(seq.steps[i].gate ? (inRange ? 0.5f : 0.08f) : 0.f);
				lights[STEP_LIGHT + 3 * i + 2].setBrightness(0.f);
			}
			lights[RUN_LIGHT].setBrightness(running ? 1.f : 0.f);
		}
	}
};

// Layout follows the DFAM's functional arrangement (signal flow left to
// right, decays under their sections, mixer as a narrow strip, sequencer in
// the lower half, patchbay as IN | IN | OUT columns on the right), in FDAM's
// own colours and labels. All positions in mm.
// The model an oscillator runs, under its SHAPE knob.
struct ModelLabel : PanelLabel {
	Fdam* module = nullptr;
	int which = 0;
	void step() override {
		const int m = module ? module->vcoModel[which] : 0;
		text = kModelShort[m];
		if (module && m == fdam::Osc::Wavetable && !module->tablePath[which].empty()) {
			std::string stem = system::getStem(module->tablePath[which]);
			if (stem.size() > 14) stem = stem.substr(0, 13) + "~";
			text = module->tablePtr[which].load() ? stem : "MISSING";
		}
		PanelLabel::step();
	}
};

// Adds `items` to `menu` with `add`; more than 32 are split into pages
// ("First ... Last" submenus) so no menu grows taller than the screen.
static void addPaged(Menu* menu, const std::vector<std::string>& items,
                     std::function<void(Menu*, const std::string&)> add, bool stems) {
	const size_t page = 32;
	auto name = [=](const std::string& p) { return stems ? system::getStem(p) : system::getFilename(p); };
	if (items.size() <= page) {
		for (const std::string& it : items) add(menu, it);
		return;
	}
	for (size_t i = 0; i < items.size(); i += page) {
		std::vector<std::string> chunk(items.begin() + i, items.begin() + std::min(items.size(), i + page));
		menu->addChild(createSubmenuItem(name(chunk.front()) + "  ...  " + name(chunk.back()), "", [=](Menu* sub) {
			for (const std::string& it : chunk) add(sub, it);
		}));
	}
}

// One folder of the wavetable browser: subfolders as submenus (read when
// opened), .wav files as items; long lists of either are paged.
static void addWavetableDir(Menu* menu, Fdam* m, int v, const std::string& dir) {
	std::vector<std::string> dirs, files;
	for (const std::string& e : system::getEntries(dir)) {
		if (system::isDirectory(e)) dirs.push_back(e);
		else if (string::lowercase(system::getExtension(e)) == ".wav") files.push_back(e);
	}
	auto byName = [](const std::string& a, const std::string& b) {
		return string::lowercase(system::getFilename(a)) < string::lowercase(system::getFilename(b));
	};
	std::sort(dirs.begin(), dirs.end(), byName);
	std::sort(files.begin(), files.end(), byName);
	addPaged(menu, dirs, [=](Menu* to, const std::string& d) {
		to->addChild(createSubmenuItem(system::getFilename(d), "", [=](Menu* sub) { addWavetableDir(sub, m, v, d); }));
	}, false);
	addPaged(menu, files, [=](Menu* to, const std::string& f) {
		to->addChild(createCheckMenuItem(
		    system::getStem(f), "", [=]() { return m->tablePath[v] == f; },
		    [=]() {
			    if (m->setTable(v, f)) m->vcoModel[v] = fdam::Osc::Wavetable;
		    }));
	}, true);
	if (dirs.empty() && files.empty()) menu->addChild(createMenuLabel("(no .wav files)"));
}

// "Serum 2 Presets/Tables" for a long folder path.
static std::string folderLabel(const std::string& path) {
	const std::string parent = system::getFilename(system::getDirectory(path));
	return (parent.empty() ? "" : parent + "/") + system::getFilename(path);
}

struct FdamWidget : ModuleWidget {
	// The step knob pages: A = pitch / velocity, B = probability / ratchets.
	std::vector<Widget*> pageA, pageB;
	PanelLabel* rowTop = nullptr;
	PanelLabel* rowBottom = nullptr;
	int shownPage = -1;
	void showPage(int page) {
		if (page == shownPage) return;
		shownPage = page;
		for (Widget* w : pageA) w->visible = page == 0;
		for (Widget* w : pageB) w->visible = page == 1;
		if (rowTop) rowTop->text = page ? "PROB" : "PITCH";
		if (rowBottom) rowBottom->text = page ? "RATCH" : "VEL";
	}
	void step() override {
		if (module) showPage(module->params[Fdam::PAGE_PARAM].getValue() > 0.5f ? 1 : 0);
		ModuleWidget::step();
	}

	void appendContextMenu(Menu* menu) override {
		Fdam* m = getModule<Fdam>();
		if (!m) return;
		menu->addChild(new MenuSeparator);
		menu->addChild(createIndexPtrSubmenuItem("VCO 1 model", kModelNames, &m->vcoModel[0]));
		menu->addChild(createIndexPtrSubmenuItem("VCO 2 model", kModelNames, &m->vcoModel[1]));
		for (int v = 0; v < 2; v++) {
			const std::string current = m->tablePath[v].empty() ? "Built-in" : system::getStem(m->tablePath[v]);
			menu->addChild(createSubmenuItem(string::f("VCO %d wavetable", v + 1), current, [=](Menu* sub) {
				sub->addChild(createCheckMenuItem(
				    "Built-in (8 frames)", "", [=]() { return m->tablePath[v].empty(); },
				    [=]() {
					    m->setTable(v, "");
					    m->vcoModel[v] = fdam::Osc::Wavetable;
				    }));
				if (!m->tableError[v].empty()) sub->addChild(createMenuLabel("Last load: " + m->tableError[v]));
				sub->addChild(new MenuSeparator);
				const auto& roots = fdamSettings().wavetableRoots;
				if (roots.empty()) sub->addChild(createMenuLabel("No wavetable folders: add one under Wavetable folders"));
				for (const std::string& r : roots)
					sub->addChild(createSubmenuItem(folderLabel(r), "", [=](Menu* s2) { addWavetableDir(s2, m, v, r); }));
			}));
		}
		menu->addChild(createSubmenuItem("Wavetable folders", "", [=](Menu* sub) {
			for (const std::string& r : fdamSettings().wavetableRoots) {
				sub->addChild(createSubmenuItem(folderLabel(r), "", [=](Menu* s2) {
					s2->addChild(createMenuLabel(r));
					s2->addChild(createMenuItem("Remove from the list", "", [=]() {
						auto& roots = fdamSettings().wavetableRoots;
						roots.erase(std::remove(roots.begin(), roots.end(), r), roots.end());
						fdamSettings().save();
					}));
				}));
			}
			sub->addChild(createMenuItem("Add folder...", "", [=]() {
				char* p = osdialog_file(OSDIALOG_OPEN_DIR, nullptr, nullptr, nullptr);
				if (!p) return;
				auto& roots = fdamSettings().wavetableRoots;
				if (std::find(roots.begin(), roots.end(), std::string(p)) == roots.end()) roots.push_back(p);
				fdamSettings().save();
				std::free(p);
			}));
		}));
		menu->addChild(createIndexSubmenuItem(
		    "Anti-aliasing (oversampling)", {"Off (1x)", "2x (default)", "4x"},
		    [=]() { return m->oversample == 4 ? 2 : m->oversample == 2 ? 1 : 0; },
		    [=](int i) { m->oversample = i == 2 ? 4 : i == 1 ? 2 : 1; }));
	}

	FdamWidget(Fdam* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Fdam.svg")));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		const NVGcolor dim = nvgRGB(0x9a, 0xa0, 0xa8), white = nvgRGB(0xff, 0xff, 0xff);
		addLabel(this, Vec(22.f, 120.5f), "FDAM", 13.f, white);
		addLabel(this, Vec(22.f, 124.5f), "Fenomenal Drums Assortment Mother", 4.2f, dim);

		auto big = [&](int id, float x, float y, const char* name) {
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(x, y)), module, id));
			addLabel(this, Vec(x, y - 7.8f), name);
		};
		auto small = [&](int id, float x, float y, const char* name) {
			addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, y)), module, id));
			addLabel(this, Vec(x, y - 6.6f), name);
		};
		auto sw2 = [&](int id, float x, float y, const char* name) {
			addParam(createParamCentered<CKSS>(mm2px(Vec(x, y)), module, id));
			addLabel(this, Vec(x, y - 6.8f), name);
		};

		// Synth: two rows in signal-flow order.
		const float r1 = 22.f, r2 = 44.f;
		big(Fdam::VCO_DECAY_PARAM, 12.f, r1, "VCO DECAY");
		big(Fdam::FM_PARAM, 12.f, r2, "1>2 FM");
		addParam(createParamCentered<CKSSThree>(mm2px(Vec(27.f, r1)), module, Fdam::SEQ_PITCH_PARAM));
		addLabel(this, Vec(27.f, r1 - 7.8f), "SEQ PITCH");
		addLabel(this, Vec(27.f, r1 + 6.6f), "1&2/OFF/2", 4.2f, dim);
		sw2(Fdam::SYNC_PARAM, 27.f, r2, "SYNC");
		big(Fdam::VCO1_EG_PARAM, 42.f, r1, "VCO1 EG");
		big(Fdam::VCO2_EG_PARAM, 42.f, r2, "VCO2 EG");
		addParam(createParamCentered<RoundLargeBlackKnob>(mm2px(Vec(59.f, r1)), module, Fdam::VCO1_FREQ_PARAM));
		addLabel(this, Vec(59.f, r1 - 9.f), "VCO1 FREQ");
		addParam(createParamCentered<RoundLargeBlackKnob>(mm2px(Vec(59.f, r2)), module, Fdam::VCO2_FREQ_PARAM));
		addLabel(this, Vec(59.f, r2 - 9.f), "VCO2 FREQ");
		small(Fdam::VCO1_WAVE_PARAM, 75.f, r1, "SHAPE");
		small(Fdam::VCO2_WAVE_PARAM, 75.f, r2, "SHAPE");
		for (int v = 0; v < 2; v++) {
			ModelLabel* l = new ModelLabel;
			l->module = module;
			l->which = v;
			l->fontSize = 4.2f;
			l->color = nvgRGB(0xff, 0x9a, 0x4a);
			l->box.size = mm2px(Vec(16.f, 3.f));
			l->box.pos = mm2px(Vec(75.f, (v ? r2 : r1) + 5.6f)).minus(l->box.size.div(2));
			addChild(l);
		}
		// FDAM extras next to the oscillators.
		small(Fdam::PITCH_CURVE_PARAM, 89.f, r1, "CURVE");
		small(Fdam::PARALLEL_PARAM, 89.f, r2, "PARALLEL");
		// Mixer strip.
		small(Fdam::VCO1_LEVEL_PARAM, 105.f, 19.f, "VCO1");
		small(Fdam::NOISE_LEVEL_PARAM, 105.f, 33.f, "NOISE/EXT");
		small(Fdam::VCO2_LEVEL_PARAM, 105.f, 47.f, "VCO2");
		// Filter and amp, decays underneath.
		sw2(Fdam::VCF_MODE_PARAM, 120.f, r1, "LP/HP");
		addParam(createParamCentered<RoundLargeBlackKnob>(mm2px(Vec(137.f, r1)), module, Fdam::CUTOFF_PARAM));
		addLabel(this, Vec(137.f, r1 - 9.f), "CUTOFF");
		big(Fdam::RESONANCE_PARAM, 155.f, r1, "RESO");
		sw2(Fdam::VCA_ATTACK_PARAM, 171.f, r1, "ATK F/S");
		big(Fdam::VOLUME_PARAM, 189.f, r1, "VOLUME");
		big(Fdam::VCF_DECAY_PARAM, 137.f, r2, "VCF DECAY");
		big(Fdam::VCF_EG_PARAM, 155.f, r2, "VCF EG");
		big(Fdam::NOISE_VCF_PARAM, 171.f, r2, "NOISE>VCF");
		big(Fdam::VCA_DECAY_PARAM, 189.f, r2, "VCA DECAY");

		// Sequencer: transport block on the left, then 16 steps of
		// pitch knob / gate button / velocity knob.
		big(Fdam::TEMPO_PARAM, 11.f, 69.f, "TEMPO");
		small(Fdam::LENGTH_PARAM, 26.f, 69.f, "LENGTH");
		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<GreenLight>>>(mm2px(Vec(11.f, 85.f)), module,
		                                                                                Fdam::RUN_PARAM, Fdam::RUN_LIGHT));
		addLabel(this, Vec(11.f, 79.5f), "RUN");
		addParam(createParamCentered<VCVButton>(mm2px(Vec(26.f, 85.f)), module, Fdam::TRIGGER_PARAM));
		addLabel(this, Vec(26.f, 79.5f), "TRIG");
		addParam(createParamCentered<VCVButton>(mm2px(Vec(11.f, 100.f)), module, Fdam::ADVANCE_PARAM));
		addLabel(this, Vec(11.f, 94.5f), "ADV");
		small(Fdam::DIRECTION_PARAM, 26.f, 100.f, "DIR");
		small(Fdam::ADDRESS_MODE_PARAM, 26.f, 113.f, "ADDRESS");

		// PAGE: the step knobs show pitch/velocity or probability/ratchets.
		addParam(createParamCentered<CKSS>(mm2px(Vec(11.f, 113.f)), module, Fdam::PAGE_PARAM));
		addLabel(this, Vec(11.f, 106.2f), "PAGE");

		auto sx = [](int i) { return 46.f + 10.1f * i; };
		const float yN = 61.5f, yP = 70.f, yG = 84.f, yV = 98.f;
		rowTop = addLabel(this, Vec(38.f, yP), "PITCH", 4.6f, dim);
		addLabel(this, Vec(38.f, yG), "GATE", 4.6f, dim);
		rowBottom = addLabel(this, Vec(38.f, yV), "VEL", 4.6f, dim);
		for (int i = 0; i < fdam::kSteps; i++) {
			addLabel(this, Vec(sx(i), yN), std::to_string(i + 1), 5.5f, white);
			ParamWidget* p = createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(sx(i), yP)), module, Fdam::STEP_PITCH_PARAM + i);
			ParamWidget* v = createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(sx(i), yV)), module, Fdam::STEP_VELOCITY_PARAM + i);
			ParamWidget* pr = createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(sx(i), yP)), module, Fdam::STEP_PROB_PARAM + i);
			ParamWidget* r = createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(sx(i), yV)), module, Fdam::STEP_RATCHET_PARAM + i);
			for (ParamWidget* w : {p, v, pr, r}) addParam(w);
			pageA.push_back(p);
			pageA.push_back(v);
			pageB.push_back(pr);
			pageB.push_back(r);
			addParam(createLightParamCentered<VCVLightBezelLatch<RedGreenBlueLight>>(
			    mm2px(Vec(sx(i), yG)), module, Fdam::STEP_GATE_PARAM + i, Fdam::STEP_LIGHT + 3 * i));
		}
		showPage(0);

		// Patchbay: IN | IN | OUT, nine rows.
		const float px[3] = {214.f, 226.f, 238.f};
		auto py = [](int r) { return 19.f + 11.4f * r; };
		const int inCol[Fdam::INPUTS_LEN] = {0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0, 0, 1, 1, 1, 1};
		const int inRow[Fdam::INPUTS_LEN] = {0, 1, 0, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 6, 7, 8, 9};
		const char* inNames[] = {"TRIG",   "VEL",  "VCA CV", "VCA DEC", "EXT IN", "VCF DEC", "NOISE",  "VCO DEC", "VCF MOD",
		                         "VCO1 CV", "FM",  "VCO2 CV", "TEMPO",  "CLOCK",  "RESET",   "RUN",    "ADDRESS", "SHAPE 1", "SHAPE 2"};
		for (int i = 0; i < Fdam::INPUTS_LEN; i++) {
			const Vec p(px[inCol[i]], py(inRow[i]));
			addInput(createInputCentered<PJ301MPort>(mm2px(p), module, i));
			addLabel(this, Vec(p.x, p.y - 5.9f), inNames[i], 4.4f);
		}
		const char* outNames[] = {"OUT", "VCA EG", "VCF EG", "VCO EG", "VCO1", "VCO2", "TRIG", "VEL", "PITCH"};
		for (int i = 0; i < Fdam::OUTPUTS_LEN; i++) {
			const Vec p(px[2], py(i));
			addOutput(createOutputCentered<DarkPJ301MPort>(mm2px(p), module, i));
			addLabel(this, Vec(p.x, p.y - 5.9f), outNames[i], 4.4f, white);
		}
		addLabel(this, Vec(220.f, 7.5f), "IN", 4.6f, dim);
		addLabel(this, Vec(238.f, 7.5f), "OUT", 4.6f, white);
	}
};

Model* modelFdam = createModel<Fdam, FdamWidget>("FDAM");
