// Scattah Studio 0.8: Beat Repeat and Rotary Speaker — the Effects around core/BeatRepeat.h and core/Rotary.h. Included by
// core/MixSuite.cpp at namespace mixsuite level (it uses `fmt`).

namespace
{
class BeatRepeatFx final : public Effect
{
public:
    void prepare (double rate) noexcept override { engine.prepare (rate); }
    void reset() noexcept override { engine.reset(); }
    int tailSamples() const noexcept override { return engine.tail(); }
    void setSongPosition (double ticks) noexcept override { position = ticks; }
    void setPlaying (bool on) noexcept override { playing = on; }
    float controlOutput (int k) const noexcept override { return k == 7 ? (float) shown.load (std::memory_order_relaxed) : 0.0f; } // the repeat playing now (0 = none)
    void process (float* l, float* r, int n, const EffectParams& p, double bpm) noexcept override
    {
        engine.process (l, r, n, p.data(), bpm, position, playing);
        shown.store (engine.repeat(), std::memory_order_relaxed);
    }

private:
    beatrepeat::Engine engine;
    double position = 0.0;
    bool playing = false;
    std::atomic<int> shown { 0 };
};

class RotaryFx final : public Effect
{
public:
    void prepare (double rate) noexcept override { engine.prepare (rate); }
    void reset() noexcept override { engine.reset(); }
    void transportReset() noexcept override {} // (the rotors keep turning when the song starts)
    int tailSamples() const noexcept override { return engine.tail(); }
    // 6 / 7: where the horn and the drum point (0 … 1), 5: the horn's speed in Hz
    float controlOutput (int k) const noexcept override
    {
        return k == 7 ? horn.load (std::memory_order_relaxed) : k == 6 ? drum.load (std::memory_order_relaxed) : k == 5 ? hz.load (std::memory_order_relaxed) : 0.0f;
    }
    void process (float* l, float* r, int n, const EffectParams& p, double) noexcept override
    {
        engine.process (l, r, n, p.data());
        horn.store ((float) engine.hornPhase(), std::memory_order_relaxed);
        drum.store ((float) engine.drumPhase(), std::memory_order_relaxed);
        hz.store ((float) engine.hornSpeed(), std::memory_order_relaxed);
    }

private:
    rotary::Engine engine;
    std::atomic<float> horn { 0.0f }, drum { 0.0f }, hz { 0.0f };
};
} // namespace

std::unique_ptr<Effect> makeBeatRepeat() { return std::make_unique<BeatRepeatFx>(); }
std::unique_ptr<Effect> makeRotary() { return std::make_unique<RotaryFx>(); }

const EffectInfo& beatRepeatInfo()
{
    namespace b = beatrepeat;
    // a fresh one: the last quarter of every bar rolls in 16ths
    static const EffectInfo info { "Beat Repeat",
                                   { { "Mode", 0.0f }, { "Interval", b::stepValue (2, b::intervalCount) }, { "Offset", 12.0f / 15.0f },
                                     { "Grid", b::stepValue (3, b::gridCount) }, { "Length", b::stepValue (2, b::lengthCount) }, { "Chance", 1.0f },
                                     { "Variation", 0.0f }, { "Pitch", 0.0f }, { "Decay", 0.0f }, { "Gate", 1.0f }, { "Tone", 0.0f },
                                     { "Reverse", 0.0f }, { "Tape stop", 0.0f }, { "Output", 0.0f } } };
    static_assert (b::count == 14);
    return info;
}

const EffectInfo& rotaryInfo()
{
    static const EffectInfo info { "Rotary Speaker",
                                   { { "Speed", 0.0f }, { "Slow rate", 0.36f }, { "Fast rate", 0.54f }, { "Acceleration", 0.5f }, { "Drive", 0.2f },
                                     { "Balance", 0.5f }, { "Distance", 0.3f }, { "Width", 0.8f }, { "Vibrato", 0.0f }, { "Mix", 1.0f } } };
    static_assert (rotary::count == 10);
    return info;
}

std::string beatRepeatParamText (int param, float v)
{
    namespace b = beatrepeat;
    switch (param)
    {
        case b::mode: return v >= 0.5f ? "Hold" : "Auto";
        case b::interval: return b::intervals[b::step (v, b::intervalCount)].name;
        case b::offset: return fmt ("%.0f/16", std::floor (v * 15.0 + 0.5));
        case b::grid: return b::grids[b::step (v, b::gridCount)].name;
        case b::length: return b::lengths[b::step (v, b::lengthCount)].name;
        case b::pitch: return fmt ("%.1f st", b::pitchSemitones (v) + 0.0);
        case b::tapeStop: return v >= 0.5f ? "on" : "off";
        case b::routing: return b::step (v, 3) == 0 ? "Insert" : b::step (v, 3) == 1 ? "Mix" : "Repeats";
        default: return fmt ("%.0f%%", v * 100.0);
    }
}

std::string rotaryParamText (int param, float v)
{
    namespace o = rotary;
    switch (param)
    {
        case o::speed: return o::speedOf (v) == 0 ? "Slow" : o::speedOf (v) == 1 ? "Stop" : "Fast";
        case o::slowRate: return fmt ("%.2f Hz", o::slowHz (v));
        case o::fastRate: return fmt ("%.1f Hz", o::fastHz (v));
        case o::accel: return fmt ("%.1f s", o::seconds (v));
        case o::drive: return fmt ("%.1f dB", o::driveDb (v));
        case o::distance: return fmt ("%.2f m", o::metres (v));
        case o::vibrato: return o::vibratoNames[o::vibratoOf (v)];
        default: return fmt ("%.0f%%", v * 100.0);
    }
}

// Scattah 1.1: Howl, the fuzz-wah (core/Howl.h)
namespace
{
class HowlFx final : public Effect
{
public:
    void prepare (double rate) noexcept override { engine.prepare (rate); }
    void reset() noexcept override { engine.reset(); }
    int tailSamples() const noexcept override { return engine.tail(); }
    float controlOutput (int k) const noexcept override { return k == 7 ? shown.load (std::memory_order_relaxed) : 0.0f; } // the wah's position
    void process (float* l, float* r, int n, const EffectParams& p, double bpm) noexcept override
    {
        engine.process (l, r, n, p.data(), bpm);
        shown.store ((float) engine.position(), std::memory_order_relaxed);
    }

private:
    howl::Engine engine;
    std::atomic<float> shown { 0.0f };
};
} // namespace

std::unique_ptr<Effect> makeHowl() { return std::make_unique<HowlFx>(); }

const EffectInfo& howlInfo()
{
    // a fresh one: an auto wah that opens with the playing, a touch of fuzz first
    static const EffectInfo info { "Howl",
                                   { { "Mode", 0.0f }, { "Pedal", 0.5f }, { "Sensitivity", 0.5f }, { "Rate", 4.0f / 7.0f }, { "Low", 0.35f }, { "High", 0.5f },
                                     { "Resonance", 0.55f }, { "Fuzz", 0.25f }, { "Tone", 0.6f }, { "Order", 0.0f }, { "Mix", 1.0f }, { "Output", 0.75f } } };
    static_assert (howl::count == 12);
    return info;
}

std::string howlParamText (int param, float v)
{
    namespace h = howl;
    switch (param)
    {
        case h::mode: return h::modeOf (v) == 0 ? "Auto" : h::modeOf (v) == 1 ? "Pedal" : "LFO";
        case h::rate: return h::rates[(std::size_t) h::rateOf (v)].name;
        case h::low: return fmt ("%.0f Hz", h::lowHz (v));
        case h::high: return fmt ("%.2f kHz", h::highHz (v) / 1000.0);
        case h::resonance: return fmt ("%.1f", h::q (v));
        case h::tone: return fmt ("%.1f kHz", h::toneHz (v) / 1000.0);
        case h::order: return v >= 0.5f ? "Wah first" : "Fuzz first";
        case h::output: return fmt ("%+.1f dB", h::outputDb (v));
        default: return fmt ("%.0f%%", v * 100.0);
    }
}

// Scattah 1.1: Bassbox, the bass amp (core/Bassbox.h)
namespace
{
class BassboxFx final : public Effect
{
public:
    void prepare (double rate) noexcept override { engine.prepare (rate); }
    void reset() noexcept override { engine.reset(); }
    int tailSamples() const noexcept override { return engine.tail(); }
    void process (float* l, float* r, int n, const EffectParams& p, double) noexcept override { engine.process (l, r, n, p.data()); }

private:
    bassbox::Engine engine;
};
} // namespace

std::unique_ptr<Effect> makeBassbox() { return std::make_unique<BassboxFx>(); }

const EffectInfo& bassboxInfo()
{
    // a fresh one: a warm push on an 808, the tight cabinet, a third clean, a little sub
    static const EffectInfo info { "Bassbox",
                                   { { "Gain", 0.35f }, { "Bass", 0.55f }, { "Mid", 0.55f }, { "Mid freq", 0.4f }, { "Treble", 0.5f }, { "Cab", 0.5f },
                                     { "DI blend", 0.35f }, { "Sub", 0.25f }, { "Output", 0.75f } } };
    static_assert (bassbox::count == 9);
    return info;
}

std::string bassboxParamText (int param, float v)
{
    namespace b = bassbox;
    switch (param)
    {
        case b::gain: return fmt ("x%.1f", b::driveGain (v));
        case b::bass: case b::mid: case b::treble: return fmt ("%+.1f dB", b::toneDb (v));
        case b::midFreq: return b::midHz (v) >= 1000.0 ? fmt ("%.2f kHz", b::midHz (v) / 1000.0) : fmt ("%.0f Hz", b::midHz (v));
        case b::cab: return b::cabOf (v) == 0 ? "Off" : b::cabOf (v) == 1 ? "Tight 4x10" : "Deep 1x15";
        case b::sub: return fmt ("+%.1f dB", b::subDb (v));
        case b::output: return fmt ("%+.1f dB", b::outputDb (v));
        default: return fmt ("%.0f%%", v * 100.0);
    }
}

// Scattah 1.3: Sieve, the spectral gate (core/Sieve.h)
namespace
{
class SieveFx final : public Effect
{
public:
    void prepare (double rate) noexcept override { engine.prepare (rate); }
    void reset() noexcept override { engine.reset(); }
    int latencySamples() const noexcept override { return engine.latency(); }
    int tailSamples() const noexcept override { return engine.tail(); }
    float controlOutput (int k) const noexcept override { return k == 0 ? shown.load (std::memory_order_relaxed) : 0.0f; } // how open it is
    void process (float* l, float* r, int n, const EffectParams& p, double) noexcept override
    {
        engine.process (l, r, n, p.data());
        shown.store ((float) engine.openness(), std::memory_order_relaxed);
    }

private:
    sieve::Engine engine;
    std::atomic<float> shown { 1.0f };
};
} // namespace

std::unique_ptr<Effect> makeSieve() { return std::make_unique<SieveFx>(); }

const EffectInfo& sieveInfo()
{
    // a fresh one: noise and room between the notes gone, the notes whole
    static const EffectInfo info { "Sieve",
                                   { { "Threshold", 0.45f }, { "Depth", 0.7f }, { "Attack", 0.15f }, { "Release", 0.4f }, { "Tilt", 0.5f },
                                     { "Low", 0.0f }, { "High", 1.0f }, { "Invert", 0.0f }, { "Mix", 1.0f }, { "Output", 0.75f } } };
    static_assert (sieve::count == 10);
    return info;
}

std::string sieveParamText (int param, float v)
{
    namespace s = sieve;
    switch (param)
    {
        case s::threshold: return fmt ("%.0f dB", s::thresholdDb (v));
        case s::depth: return v >= 0.999f ? std::string ("-inf dB") : fmt ("%.0f dB", s::depthDb (v));
        case s::attack: return fmt ("%.1f ms", s::attackMs (v));
        case s::release: return s::releaseMs (v) >= 1000.0 ? fmt ("%.2f s", s::releaseMs (v) / 1000.0) : fmt ("%.0f ms", s::releaseMs (v));
        case s::tilt: return fmt ("%+.1f dB/oct", s::tiltDb (v));
        case s::low: return v <= 0.001f ? std::string ("Off") : s::lowHz (v) >= 1000.0 ? fmt ("%.2f kHz", s::lowHz (v) / 1000.0) : fmt ("%.0f Hz", s::lowHz (v));
        case s::high: return v >= 0.999f ? std::string ("Off") : fmt ("%.1f kHz", s::highHz (v) / 1000.0);
        case s::invert: return v >= 0.5f ? "Keep the quiet" : "Keep the loud";
        case s::output: return fmt ("%+.1f dB", s::outputDb (v));
        default: return fmt ("%.0f%%", v * 100.0);
    }
}

// Scattah 1.3: Stepper, the step effect (core/Stepper.h)
namespace
{
class StepperFx final : public Effect
{
public:
    void prepare (double rate) noexcept override { engine.prepare (rate); }
    void reset() noexcept override { engine.reset(); }
    int tailSamples() const noexcept override { return engine.tail(); }
    void setSongPosition (double ticks) noexcept override { position = ticks / (double) ppq; }
    void setPlaying (bool on) noexcept override { playing = on; }
    float controlOutput (int k) const noexcept override { return k == 0 ? (float) shown.load (std::memory_order_relaxed) / 15.0f : 0.0f; } // the step
    void process (float* l, float* r, int n, const EffectParams& p, double bpm) noexcept override
    {
        engine.setPosition (position, playing);
        engine.process (l, r, n, p.data(), bpm);
        shown.store (engine.step(), std::memory_order_relaxed);
    }

private:
    stepper::Engine engine;
    double position = 0.0;
    bool playing = false;
    std::atomic<int> shown { 0 };
};
} // namespace

std::unique_ptr<Effect> makeStepper() { return std::make_unique<StepperFx>(); }

const EffectInfo& stepperInfo()
{
    // a fresh one: the trance gate in sixteenths, soft edges
    static const EffectInfo info { "Stepper",
                                   { { "Pattern", 0.0f }, { "Rate", 0.25f }, { "Gate", 1.0f }, { "Smooth", 0.25f }, { "Filter", 0.0f },
                                     { "Resonance", 0.3f }, { "Pan", 0.0f }, { "Swing", 0.0f }, { "Mix", 1.0f }, { "Output", 0.75f } } };
    static_assert (stepper::count == 10);
    return info;
}

std::string stepperParamText (int param, float v)
{
    namespace s = stepper;
    switch (param)
    {
        case s::pattern: return s::patterns[(std::size_t) s::patternOf (v)].name;
        case s::rate: return s::rates[(std::size_t) s::rateOf (v)].name;
        case s::smooth: return fmt ("%.1f ms", s::smoothMs (v));
        case s::resonance: return fmt ("%.1f", s::q (v));
        case s::swing: return fmt ("%.0f%%", s::swingAmount (v) * 100.0);
        case s::output: return fmt ("%+.1f dB", s::outputDb (v));
        default: return fmt ("%.0f%%", v * 100.0);
    }
}
