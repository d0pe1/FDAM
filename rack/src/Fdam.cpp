// FDAM: Fenomenal Drums Assortment Mother. One DFAM-topology percussion voice
// with a 16-step sequencer. Two side by side make the double: patch A's
// TRIGGER/VELOCITY/PITCH outs into B for one sequence driving two voices.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fdam/sequencer.hpp>
#include <fdam/voice.hpp>

#include "plugin.hpp"

namespace {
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
	int playing = 0;

	dsp::SchmittTrigger clockTrig, resetTrig, trigInTrig, advanceTrig, triggerTrig;
	dsp::PulseGenerator trigOut;
	float tempoPhase = 0.f;
	dsp::ClockDivider lightDivider;

	Fdam() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		const float c4 = fdam::kC4;
		// Oscillators
		configParam(VCO_DECAY_PARAM, 0.f, 1.f, 0.25f, "VCO decay", " s", 1000.f, 0.01f);
		configSwitch(SEQ_PITCH_PARAM, 0.f, 2.f, 0.f, "Seq pitch mod", {"VCO 1 & 2", "Off", "VCO 2"});
		configParam(VCO1_EG_PARAM, -1.f, 1.f, 0.f, "VCO 1 EG amount", " %", 0.f, 100.f);
		configParam(VCO1_FREQ_PARAM, -5.f, 5.f, -1.f, "VCO 1 frequency", " Hz", 2.f, c4);
		configSwitch(VCO1_WAVE_PARAM, 0.f, 1.f, 1.f, "VCO 1 wave", {"Triangle", "Square"});
		configParam(FM_PARAM, 0.f, 1.f, 0.f, "1 -> 2 FM amount", " %", 0.f, 100.f);
		configSwitch(SYNC_PARAM, 0.f, 1.f, 0.f, "Hard sync", {"Off", "On"});
		configParam(VCO2_EG_PARAM, -1.f, 1.f, 0.f, "VCO 2 EG amount", " %", 0.f, 100.f);
		configParam(VCO2_FREQ_PARAM, -5.f, 5.f, 0.f, "VCO 2 frequency", " Hz", 2.f, c4);
		configSwitch(VCO2_WAVE_PARAM, 0.f, 1.f, 1.f, "VCO 2 wave", {"Triangle", "Square"});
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
		for (int i = 0; i < fdam::kSteps; i++) {
			configParam(STEP_PITCH_PARAM + i, -5.f, 5.f, 0.f, string::f("Step %d pitch", i + 1), " V");
			configParam(STEP_VELOCITY_PARAM + i, 0.f, 5.f, 4.5f, string::f("Step %d velocity", i + 1), " V");
			configSwitch(STEP_GATE_PARAM + i, 0.f, 1.f, 1.f, string::f("Step %d gate", i + 1), {"Off", "On"});
		}
		// Transport state is not sound: keep it out of Randomize.
		for (int id : {TEMPO_PARAM, RUN_PARAM, LENGTH_PARAM, DIRECTION_PARAM, ADDRESS_MODE_PARAM, VOLUME_PARAM})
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

	void process(const ProcessArgs& args) override {
		voice.sampleRate = args.sampleRate;

		// The step knobs are the pattern.
		for (int i = 0; i < fdam::kSteps; i++) {
			seq.steps[i].pitch = params[STEP_PITCH_PARAM + i].getValue();
			seq.steps[i].velocity = params[STEP_VELOCITY_PARAM + i].getValue();
			seq.steps[i].gate = params[STEP_GATE_PARAM + i].getValue() > 0.5f;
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
		P.vco1Square = params[VCO1_WAVE_PARAM].getValue() > 0.5f;
		P.vco2Square = params[VCO2_WAVE_PARAM].getValue() > 0.5f;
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

struct FdamWidget : ModuleWidget {
	FdamWidget(Fdam* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Fdam.svg")));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		const NVGcolor dim = nvgRGB(0x9a, 0xa0, 0xa8);
		addLabel(this, Vec(30.f, 6.5f), "FDAM", 12.f, nvgRGB(0xff, 0xff, 0xff));
		addLabel(this, Vec(85.f, 6.5f), "Fenomenal Drums Assortment Mother", 6.f, dim);

		// Synth controls: 12 columns, two rows.
		auto col = [](float i) { return 11.f + 20.2f * i; };
		const float r1 = 26.f, r2 = 45.f;
		auto knob = [&](int id, int c, float y, const char* name, bool big = false) {
			if (big)
				addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(col(c), y)), module, id));
			else
				addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(col(c), y)), module, id));
			addLabel(this, Vec(col(c), y - (big ? 8.f : 6.8f)), name);
		};
		auto sw2 = [&](int id, int c, float y, const char* name) {
			addParam(createParamCentered<CKSS>(mm2px(Vec(col(c), y)), module, id));
			addLabel(this, Vec(col(c), y - 6.8f), name);
		};
		addLabel(this, Vec(col(2.5f), 15.5f), "OSCILLATORS", 6.f, dim);
		addLabel(this, Vec(col(7), 15.5f), "MIXER", 6.f, dim);
		addLabel(this, Vec(col(10), 15.5f), "FILTER / AMP", 6.f, dim);

		knob(Fdam::VCO_DECAY_PARAM, 0, r1, "VCO DECAY");
		knob(Fdam::VCO1_EG_PARAM, 1, r1, "VCO1 EG");
		knob(Fdam::VCO1_FREQ_PARAM, 2, r1, "VCO1 FREQ", true);
		knob(Fdam::FM_PARAM, 3, r1, "1>2 FM");
		knob(Fdam::VCO2_FREQ_PARAM, 4, r1, "VCO2 FREQ", true);
		knob(Fdam::VCO2_EG_PARAM, 5, r1, "VCO2 EG");
		knob(Fdam::VCO1_LEVEL_PARAM, 6, r1, "VCO1");
		knob(Fdam::NOISE_LEVEL_PARAM, 7, r1, "NOISE/EXT");
		knob(Fdam::VCO2_LEVEL_PARAM, 8, r1, "VCO2");
		knob(Fdam::CUTOFF_PARAM, 9, r1, "CUTOFF", true);
		knob(Fdam::RESONANCE_PARAM, 10, r1, "RESO");
		knob(Fdam::VOLUME_PARAM, 11, r1, "VOLUME");

		knob(Fdam::PITCH_CURVE_PARAM, 0, r2, "CURVE");
		addParam(createParamCentered<CKSSThree>(mm2px(Vec(col(1), r2)), module, Fdam::SEQ_PITCH_PARAM));
		addLabel(this, Vec(col(1), r2 - 7.8f), "SEQ PITCH");
		sw2(Fdam::VCO1_WAVE_PARAM, 2, r2, "TRI/SQR");
		sw2(Fdam::SYNC_PARAM, 3, r2, "SYNC");
		sw2(Fdam::VCO2_WAVE_PARAM, 4, r2, "TRI/SQR");
		knob(Fdam::PARALLEL_PARAM, 5, r2, "PARALLEL");
		knob(Fdam::NOISE_VCF_PARAM, 6, r2, "NOISE>VCF");
		knob(Fdam::VCF_EG_PARAM, 7, r2, "VCF EG");
		knob(Fdam::VCF_DECAY_PARAM, 8, r2, "VCF DECAY");
		sw2(Fdam::VCF_MODE_PARAM, 9, r2, "LP/HP");
		sw2(Fdam::VCA_ATTACK_PARAM, 10, r2, "ATK F/S");
		knob(Fdam::VCA_DECAY_PARAM, 11, r2, "VCA DECAY");

		// Sequencer: a pitch knob, a velocity knob and a gate button per step.
		auto sx = [](int i) { return 18.f + 11.4f * i; };
		const float yP = 61.f, yV = 71.5f, yG = 82.f;
		addLabel(this, Vec(7.5f, yP), "PITCH", 5.f, dim);
		addLabel(this, Vec(7.5f, yV), "VEL", 5.f, dim);
		addLabel(this, Vec(7.5f, yG), "GATE", 5.f, dim);
		for (int i = 0; i < fdam::kSteps; i++) {
			addLabel(this, Vec(sx(i), 55.f), std::to_string(i + 1), 5.5f, dim);
			addParam(createParamCentered<Trimpot>(mm2px(Vec(sx(i), yP)), module, Fdam::STEP_PITCH_PARAM + i));
			addParam(createParamCentered<Trimpot>(mm2px(Vec(sx(i), yV)), module, Fdam::STEP_VELOCITY_PARAM + i));
			addParam(createLightParamCentered<VCVLightBezelLatch<RedGreenBlueLight>>(
			    mm2px(Vec(sx(i), yG)), module, Fdam::STEP_GATE_PARAM + i, Fdam::STEP_LIGHT + 3 * i));
		}

		// Transport column, right of the steps.
		const float tx1 = 205.f, tx2 = 220.f, tx3 = 235.f;
		auto tknob = [&](int id, float x, float y, const char* name) {
			addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, y)), module, id));
			addLabel(this, Vec(x, y - 6.5f), name, 5.5f);
		};
		auto tbtn = [&](int id, float x, float y, const char* name) {
			addParam(createParamCentered<VCVButton>(mm2px(Vec(x, y)), module, id));
			addLabel(this, Vec(x, y - 5.5f), name, 5.5f);
		};
		tknob(Fdam::TEMPO_PARAM, tx1, 64.f, "TEMPO");
		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<GreenLight>>>(mm2px(Vec(tx2, 64.f)), module,
		                                                                                Fdam::RUN_PARAM, Fdam::RUN_LIGHT));
		addLabel(this, Vec(tx2, 58.5f), "RUN", 5.5f);
		tknob(Fdam::LENGTH_PARAM, tx3, 64.f, "LENGTH");
		tbtn(Fdam::ADVANCE_PARAM, tx1, 81.f, "ADV");
		tknob(Fdam::DIRECTION_PARAM, tx2, 81.f, "DIR");
		tknob(Fdam::ADDRESS_MODE_PARAM, tx3, 81.f, "ADDRESS");
		// TRIG sits between the two rows, left of the column.
		tbtn(Fdam::TRIGGER_PARAM, 197.5f, 72.5f, "TRIG");

		// Jacks: two rows of 13, inputs then (on the dark plate) outputs.
		auto jx = [](int i) { return 11.f + 18.5f * i; };
		const char* inNames[] = {"TRIG",    "VEL", "VCA CV",  "VCA DEC", "EXT IN", "VCF DEC", "NOISE",   "VCO DEC", "VCF MOD",
		                         "VCO1 CV", "FM",  "VCO2 CV", "TEMPO",   "CLOCK",  "RESET",   "RUN",     "ADDRESS"};
		for (int i = 0; i < Fdam::INPUTS_LEN; i++) {
			const int row = i < 13 ? 0 : 1, c = i < 13 ? i : i - 13;
			const float y = row == 0 ? 102.f : 118.f;
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(jx(c), y)), module, i));
			addLabel(this, Vec(jx(c), y - 6.3f), inNames[i], 5.5f);
		}
		const char* outNames[] = {"OUT", "VCA EG", "VCF EG", "VCO EG", "VCO1", "VCO2", "TRIG", "VEL", "PITCH"};
		for (int i = 0; i < Fdam::OUTPUTS_LEN; i++) {
			const float x = jx(4 + i), y = 118.f;
			addOutput(createOutputCentered<DarkPJ301MPort>(mm2px(Vec(x, y)), module, i));
			addLabel(this, Vec(x, y - 6.3f), outNames[i], 5.5f, nvgRGB(0xff, 0xff, 0xff));
		}
	}
};

Model* modelFdam = createModel<Fdam, FdamWidget>("FDAM");
