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
		STEP_PITCH_PARAM,
		STEP_VELOCITY_PARAM,
		GATE_PARAM,
		ENUMS(STEP_PARAM, fdam::kSteps),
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
	int selected = 0;
	float lastPitch = 0.f, lastVelocity = 0.f;
	int playing = 0;  // for the lights and the display

	dsp::SchmittTrigger clockTrig, resetTrig, trigInTrig, advanceTrig, triggerTrig, gateTrig;
	dsp::SchmittTrigger stepTrig[fdam::kSteps];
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
		configParam(STEP_PITCH_PARAM, -5.f, 5.f, 0.f, "Selected step: pitch", " V");
		configParam(STEP_VELOCITY_PARAM, 0.f, 5.f, 3.5f, "Selected step: velocity", " V");
		configButton(GATE_PARAM, "Selected step: gate on / off");
		for (int i = 0; i < fdam::kSteps; i++) configButton(STEP_PARAM + i, string::f("Step %d (select)", i + 1));
		// The step knobs edit the selected step: they are not state of their own.
		paramQuantities[STEP_PITCH_PARAM]->randomizeEnabled = false;
		paramQuantities[STEP_VELOCITY_PARAM]->randomizeEnabled = false;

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
		syncStepKnobs();
	}

	void syncStepKnobs() {
		params[STEP_PITCH_PARAM].setValue(seq.steps[selected].pitch);
		params[STEP_VELOCITY_PARAM].setValue(seq.steps[selected].velocity);
		lastPitch = seq.steps[selected].pitch;
		lastVelocity = seq.steps[selected].velocity;
	}

	void onReset() override {
		seq = fdam::Sequencer();
		selected = 0;
		syncStepKnobs();
	}

	void onRandomize() override {
		for (auto& s : seq.steps) {
			s.pitch = random::uniform() * 2.f - 1.f;
			s.velocity = 1.f + random::uniform() * 4.f;
			s.gate = random::uniform() < 0.8f;
		}
		syncStepKnobs();
	}

	void onSampleRateChange(const SampleRateChangeEvent& e) override { voice.sampleRate = e.sampleRate; }

	json_t* dataToJson() override {
		json_t* root = json_object();
		json_t* steps = json_array();
		for (auto& s : seq.steps) {
			json_t* sj = json_object();
			json_object_set_new(sj, "pitch", json_real(s.pitch));
			json_object_set_new(sj, "velocity", json_real(s.velocity));
			json_object_set_new(sj, "gate", json_boolean(s.gate));
			json_array_append_new(steps, sj);
		}
		json_object_set_new(root, "steps", steps);
		json_object_set_new(root, "selected", json_integer(selected));
		return root;
	}

	void dataFromJson(json_t* root) override {
		json_t* steps = json_object_get(root, "steps");
		for (int i = 0; i < fdam::kSteps && steps && i < (int)json_array_size(steps); i++) {
			json_t* sj = json_array_get(steps, i);
			if (json_t* v = json_object_get(sj, "pitch")) seq.steps[i].pitch = clamp((float)json_number_value(v), -5.f, 5.f);
			if (json_t* v = json_object_get(sj, "velocity")) seq.steps[i].velocity = clamp((float)json_number_value(v), 0.f, 5.f);
			if (json_t* v = json_object_get(sj, "gate")) seq.steps[i].gate = json_is_true(v);
		}
		if (json_t* v = json_object_get(root, "selected")) selected = clamp((int)json_integer_value(v), 0, fdam::kSteps - 1);
		syncStepKnobs();
	}

	void process(const ProcessArgs& args) override {
		voice.sampleRate = args.sampleRate;

		// Step editing: a step button selects, the step knobs edit the selection.
		for (int i = 0; i < fdam::kSteps; i++) {
			if (stepTrig[i].process(params[STEP_PARAM + i].getValue())) {
				selected = i;
				syncStepKnobs();
			}
		}
		const float kp = params[STEP_PITCH_PARAM].getValue(), kv = params[STEP_VELOCITY_PARAM].getValue();
		if (kp != lastPitch) {
			seq.steps[selected].pitch = kp;
			lastPitch = kp;
		}
		if (kv != lastVelocity) {
			seq.steps[selected].velocity = kv;
			lastVelocity = kv;
		}
		if (gateTrig.process(params[GATE_PARAM].getValue())) seq.steps[selected].gate = !seq.steps[selected].gate;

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
				// Red: playing; green: gate on; blue: selected for editing.
				lights[STEP_LIGHT + 3 * i + 0].setBrightnessSmooth(i == playing ? 1.f : 0.f, t);
				lights[STEP_LIGHT + 3 * i + 1].setBrightness(inRange && seq.steps[i].gate ? 0.35f : 0.f);
				lights[STEP_LIGHT + 3 * i + 2].setBrightness(i == selected ? 0.8f : 0.f);
			}
			lights[RUN_LIGHT].setBrightness(running ? 1.f : 0.f);
		}
	}
};

// Shows the selected step.
struct StepDisplay : widget::Widget {
	Fdam* module = nullptr;
	void draw(const DrawArgs& args) override {
		nvgBeginPath(args.vg);
		nvgRoundedRect(args.vg, 0, 0, box.size.x, box.size.y, 2.f);
		nvgFillColor(args.vg, nvgRGB(0x0a, 0x0c, 0x0f));
		nvgFill(args.vg);
		Widget::draw(args);
	}
	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1) return;
		std::shared_ptr<window::Font> font = APP->window->loadFont(asset::system("res/fonts/ShareTechMono-Regular.ttf"));
		if (!font) return;
		std::string l1 = "STEP --", l2 = "", l3 = "";
		if (module) {
			const fdam::Step& s = module->seq.steps[module->selected];
			l1 = string::f("STEP %02d %s", module->selected + 1, s.gate ? "ON" : "--");
			l2 = string::f("P %+.2fV", s.pitch);
			l3 = string::f("V %.2fV", s.velocity);
		}
		nvgFontFaceId(args.vg, font->handle);
		nvgFontSize(args.vg, 10.f);
		nvgFillColor(args.vg, nvgRGB(0xff, 0x9a, 0x4a));
		nvgTextAlign(args.vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
		nvgText(args.vg, 4.f, 3.f, l1.c_str(), nullptr);
		nvgText(args.vg, 4.f, 15.f, l2.c_str(), nullptr);
		nvgText(args.vg, 4.f, 27.f, l3.c_str(), nullptr);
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
		addLabel(this, Vec(75.f, 6.5f), "Fenomenal Drums Assortment Mother", 6.f, dim);

		auto col = [](float i) { return 9.f + 16.9f * i; };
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
		// Section titles.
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

		// Sequencer: 16 step buttons, then transport and step editing.
		addLabel(this, Vec(101.6f, 55.f), "SEQUENCER", 6.f, dim);
		for (int i = 0; i < fdam::kSteps; i++) {
			const float x = 12.f + 11.9f * i;
			addParam(createLightParamCentered<VCVLightBezel<RedGreenBlueLight>>(mm2px(Vec(x, 63.f)), module,
			                                                                    Fdam::STEP_PARAM + i, Fdam::STEP_LIGHT + 3 * i));
			addLabel(this, Vec(x, 69.f), std::to_string(i + 1), 5.5f, dim);
		}
		const float r4 = 82.f;
		auto knobAt = [&](int id, float x, const char* name) {
			addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, r4)), module, id));
			addLabel(this, Vec(x, r4 - 6.8f), name);
		};
		knobAt(Fdam::STEP_PITCH_PARAM, 12.f, "PITCH");
		knobAt(Fdam::STEP_VELOCITY_PARAM, 28.f, "VELOCITY");
		addParam(createParamCentered<VCVButton>(mm2px(Vec(42.f, r4)), module, Fdam::GATE_PARAM));
		addLabel(this, Vec(42.f, r4 - 6.8f), "GATE");
		knobAt(Fdam::TEMPO_PARAM, 60.f, "TEMPO");
		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<GreenLight>>>(mm2px(Vec(74.f, r4)), module,
		                                                                                Fdam::RUN_PARAM, Fdam::RUN_LIGHT));
		addLabel(this, Vec(74.f, r4 - 6.8f), "RUN");
		addParam(createParamCentered<VCVButton>(mm2px(Vec(87.f, r4)), module, Fdam::ADVANCE_PARAM));
		addLabel(this, Vec(87.f, r4 - 6.8f), "ADV");
		addParam(createParamCentered<VCVButton>(mm2px(Vec(100.f, r4)), module, Fdam::TRIGGER_PARAM));
		addLabel(this, Vec(100.f, r4 - 6.8f), "TRIG");
		knobAt(Fdam::LENGTH_PARAM, 117.f, "LENGTH");
		knobAt(Fdam::DIRECTION_PARAM, 133.f, "DIRECTION");
		knobAt(Fdam::ADDRESS_MODE_PARAM, 149.f, "ADDRESS");

		StepDisplay* d = new StepDisplay;
		d->module = module;
		d->box.pos = mm2px(Vec(160.f, 74.5f));
		d->box.size = mm2px(Vec(36.f, 14.f));
		addChild(d);

		// Jacks: two rows of 13, inputs then (on the dark plate) outputs.
		auto jx = [](int i) { return 9.f + 15.4f * i; };
		const char* inNames[] = {"TRIG",     "VEL",  "VCA CV", "VCA DEC", "EXT IN", "VCF DEC", "NOISE",  "VCO DEC",  "VCF MOD",
		                         "VCO1 CV",  "FM",   "VCO2 CV", "TEMPO",  "CLOCK",  "RESET",   "RUN",    "ADDRESS"};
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
