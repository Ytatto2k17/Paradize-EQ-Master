#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "EQEngine.h"

using APVTS = juce::AudioProcessorValueTreeState;
static juce::String pid(int band, const char* name) { return "b" + juce::String(band + 1) + "_" + name; }

static APVTS::ParameterLayout makeLayout() {
    APVTS::ParameterLayout out;
    auto id = [](const juce::String& s) { return juce::ParameterID { s, 1 }; };
    auto num = [&](const juce::String& s, float lo, float hi, float def, float centre = 0) {
        juce::NormalisableRange<float> r(lo, hi);
        if (centre > 0) r.setSkewForCentre(centre);
        out.add(std::make_unique<juce::AudioParameterFloat>(id(s), s, r, def));
    };
    for (int b = 0; b < pz::kBands; ++b) {
        auto flag = [&](const char* n) { out.add(std::make_unique<juce::AudioParameterBool>(id(pid(b, n)), pid(b, n), false)); };
        auto pick = [&](const char* n, juce::StringArray c) { out.add(std::make_unique<juce::AudioParameterChoice>(id(pid(b, n)), pid(b, n), c, 0)); };
        flag("on"); flag("dyn"); flag("rms");
        pick("type", { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt" });
        pick("slope", { "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" });
        pick("route", { "Stereo", "Left", "Right", "Mid", "Side" });
        num(pid(b, "freq"), 10, 22000, 1000, 640);
        num(pid(b, "gain"), -18, 18, 0);
        num(pid(b, "q"), 0.1f, 18, 0.707f, 1);
        num(pid(b, "thr"), -60, 0, -24);
        num(pid(b, "range"), -18, 18, -6);
        num(pid(b, "knee"), 0.1f, 24, 6);
        num(pid(b, "atk"), 0.1f, 200, 10, 15);
        num(pid(b, "rel"), 5, 2000, 120, 150);
    }
    num("output", -18, 18, 0);
    return out;
}

class Processor : public juce::AudioProcessor {
public:
    APVTS state;
    std::atomic<float> dyn[pz::kBands] {};
    juce::AbstractFifo fifo { 8192 };
    float fifoData[8192] {};

    Processor() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo(), true)
                                                  .withOutput("Out", juce::AudioChannelSet::stereo(), true)),
                  state(*this, nullptr, "PARADIZE", makeLayout()) {
        for (int b = 0; b < pz::kBands; ++b) {
            const char* names[] = { "on", "dyn", "rms", "type", "slope", "route", "freq", "gain", "q", "thr", "range", "knee", "atk", "rel" };
            for (int i = 0; i < 14; ++i) raw[b][i] = state.getRawParameterValue(pid(b, names[i]));
        }
        out = state.getRawParameterValue("output");
    }
    pz::BandParams params(int b) const {
        auto v = [&](int i) { return raw[b][i]->load(); };
        pz::BandParams p;
        p.on = v(0) > 0.5f; p.dynamic = v(1) > 0.5f; p.rms = v(2) > 0.5f;
        p.type = (int) v(3); p.slope = (int) v(4); p.route = (int) v(5);
        p.freq = v(6); p.gain = v(7); p.q = v(8); p.threshold = v(9);
        p.range = v(10); p.knee = v(11); p.attackMs = v(12); p.releaseMs = v(13);
        return p;
    }
    void prepareToPlay(double fs, int) override {
        engine.prepare(fs); level.reset(fs, 0.02);
        level.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(out->load()));
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto o = l.getMainOutputChannelSet();
        return o == l.getMainInputChannelSet() && (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        for (int b = 0; b < pz::kBands; ++b) engine.bands[(size_t) b].set(params(b));
        const int n = buf.getNumSamples();
        float* r = buf.getNumChannels() > 1 ? buf.getWritePointer(1) : nullptr;
        engine.process(buf.getWritePointer(0), r, n);
        level.setTargetValue(juce::Decibels::decibelsToGain(out->load()));
        level.applyGain(buf, n);
        for (int b = 0; b < pz::kBands; ++b) dyn[b] = engine.bands[(size_t) b].dynamicGain();
        const auto scope = fifo.write(juce::jmin(n, fifo.getFreeSpace()));
        const float* src = buf.getReadPointer(0);
        if (scope.blockSize1 > 0) juce::FloatVectorOperations::copy(fifoData + scope.startIndex1, src, scope.blockSize1);
        if (scope.blockSize2 > 0) juce::FloatVectorOperations::copy(fifoData + scope.startIndex2, src + scope.blockSize1, scope.blockSize2);
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Paradize EQ Master"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override {
        if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, d);
    }
    void setStateInformation(const void* d, int size) override {
        if (auto xml = getXmlFromBinary(d, size))
            if (xml->hasTagName(state.state.getType())) state.replaceState(juce::ValueTree::fromXml(*xml));
    }
private:
    pz::Engine engine;
    std::atomic<float>* raw[pz::kBands][14] {};
    std::atomic<float>* out = nullptr;
    juce::SmoothedValue<float> level;
};

#include "Editor.h"
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
