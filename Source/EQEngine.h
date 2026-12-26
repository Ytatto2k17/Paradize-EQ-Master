// DSP puro (sin JUCE): filtros SVF TPT, EQ dinámico y ruteo estéreo / M-S.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace pz {
constexpr double kPi = 3.14159265358979323846;
constexpr int kBands = 24, kMaxSections = 4;
enum Type { Bell, LowShelf, HighShelf, LowCut, HighCut, Notch, BandPass, Tilt };
enum Route { Stereo, Left, Right, Mid, Side };

struct BandParams {
    bool on = false, dynamic = false, rms = false;
    int type = Bell, slope = 0, route = Stereo;   // slope 0..3 = 12..48 dB/oct
    double freq = 1000, gain = 0, q = 0.707;
    double threshold = -24, range = -6, knee = 6, attackMs = 10, releaseMs = 120;
};

struct Coefs { double g = 0.1, k = 1.4, m0 = 1, m1 = 0, m2 = 0; };

inline int sectionsFor(const BandParams& p) {
    return (p.type == LowCut || p.type == HighCut) ? p.slope + 1 : 1;
}

inline Coefs design(int type, double f, double gainDb, double q, double fs, int section, int sections) {
    const double A = std::pow(10.0, gainDb / 40.0);
    Coefs c;
    c.g = std::tan(kPi * std::clamp(f, 10.0, 0.49 * fs) / fs);
    c.k = 1.0 / q;
    switch (type) {
        case Bell:      c.k = 1.0 / (q * A); c.m1 = c.k * (A * A - 1); break;
        case LowShelf:  c.g /= std::sqrt(A); c.m1 = c.k * (A - 1); c.m2 = A * A - 1; break;
        case HighShelf: c.g *= std::sqrt(A); c.m0 = A * A; c.m1 = c.k * (1 - A) * A; c.m2 = 1 - A * A; break;
        case Tilt:      c.g *= std::sqrt(A); c.m0 = A; c.m1 = c.k * (1 - A); c.m2 = (1 - A * A) / A; break;
        case LowCut: case HighCut: {
            // Butterworth en cascada; Q != 0.707 añade resonancia a la última etapa
            double sq = 1.0 / (2.0 * std::cos((2 * section + 1) * kPi / (4.0 * sections)));
            if (section == sections - 1) sq *= q / 0.7071067811865476;
            c.k = 1.0 / sq;
            if (type == LowCut) { c.m1 = -c.k; c.m2 = -1; } else { c.m0 = 0; c.m2 = 1; }
        } break;
        case Notch:     c.m1 = -c.k; break;
        case BandPass:  c.m0 = 0; c.m1 = c.k; break;
    }
    return c;
}

struct Svf {
    double s1 = 0, s2 = 0;
    void reset() { s1 = s2 = 0; }
    double tick(double x, const Coefs& c) {
        const double a1 = 1.0 / (1.0 + c.g * (c.g + c.k)), a2 = c.g * a1, a3 = c.g * a2;
        const double v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
        return c.m0 * x + c.m1 * v1 + c.m2 * v2;
    }
};

// Respuesta compleja exacta del filtro digital (para la curva y las pruebas)
inline std::complex<double> response(const BandParams& p, double f, double fs, double dynDb = 0) {
    std::complex<double> h = 1.0;
    const int n = sectionsFor(p);
    for (int i = 0; i < n; ++i) {
        const Coefs c = design(p.type, p.freq, p.gain + dynDb, p.q, fs, i, n);
        const std::complex<double> s(0, std::tan(kPi * f / fs) / c.g);
        h *= c.m0 + (c.m1 * s + c.m2) / (s * s + c.k * s + 1.0);
    }
    return h;
}

class Band {
public:
    void prepare(double sampleRate) {
        fs = sampleRate; smooth = 1.0 - std::exp(-1.0 / (0.02 * fs)); reset(); primed = false;
    }
    void reset() {
        for (auto& ch : filt) for (auto& f : ch) f.reset();
        for (auto& d : det) d.reset();
        ms = 0; dynDb = 0; counter = 0;
    }
    void set(const BandParams& np) {
        const bool changed = np.type != p.type || np.slope != p.slope || np.route != p.route;
        p = np;
        if (!primed) { logF = std::log(p.freq); gain = p.gain; q = p.q; mix = p.on ? 1 : 0; primed = true; }
        if (changed) { reset(); mix = 0; }   // entra con fundido
        atk = 1.0 - std::exp(-1.0 / (0.001 * p.attackMs * fs));
        rel = 1.0 - std::exp(-1.0 / (0.001 * p.releaseMs * fs));
        detC = design(BandPass, p.freq, 0, p.type == Bell ? p.q : 0.707, fs, 0, 1);
        rmsC = 1.0 - std::exp(-1.0 / (0.01 * fs));
        counter = 0;
    }
    float dynamicGain() const { return (float) dynDb; }

    void process(double& l, double& r, bool stereo) {
        if (!p.on && mix < 1e-5) { if (mix != 0) { mix = 0; reset(); } return; }
        double a = l, b = r;
        if (stereo && (p.route == Mid || p.route == Side)) { a = 0.5 * (l + r); b = 0.5 * (l - r); }
        const bool useA = p.route == Stereo || p.route == Left || p.route == Mid;
        const bool useB = stereo && (p.route == Stereo || p.route == Right || p.route == Side);

        const bool dynOk = p.dynamic && (p.type == Bell || p.type == LowShelf || p.type == HighShelf || p.type == Tilt);
        double target = 0;
        if (dynOk) {
            const double da = useA ? det[0].tick(a, detC) : 0, db = useB ? det[1].tick(b, detC) : 0;
            double level = std::max(std::abs(da), std::abs(db));   // detección enlazada
            if (p.rms) { ms += rmsC * (level * level - ms); level = std::sqrt(ms); }
            const double over = 20 * std::log10(level + 1e-12) - p.threshold, half = 0.5 * p.knee;
            double s = over >= half ? over : (over <= -half ? 0.0 : (over + half) * (over + half) / (2 * p.knee));
            target = std::copysign(std::min(s, std::abs(p.range)), p.range);
        }
        dynDb += (std::abs(target) > std::abs(dynDb) ? atk : rel) * (target - dynDb);

        logF += smooth * (std::log(p.freq) - logF);
        gain += smooth * (p.gain - gain);
        q += smooth * (p.q - q);
        mix += smooth * ((p.on ? 1.0 : 0.0) - mix);

        const int n = sectionsFor(p);
        if (counter-- <= 0) {
            counter = 15;
            for (int i = 0; i < n; ++i) c[i] = design(p.type, std::exp(logF), gain + dynDb, q, fs, i, n);
        }
        if (useA) { double y = a; for (int i = 0; i < n; ++i) y = filt[0][i].tick(y, c[i]); a += mix * (y - a); }
        if (useB) { double y = b; for (int i = 0; i < n; ++i) y = filt[1][i].tick(y, c[i]); b += mix * (y - b); }
        if (stereo && (p.route == Mid || p.route == Side)) { l = a + b; r = a - b; } else { l = a; r = b; }
    }
private:
    BandParams p;
    std::array<std::array<Svf, kMaxSections>, 2> filt;
    std::array<Svf, 2> det;
    std::array<Coefs, kMaxSections> c;
    Coefs detC;
    double fs = 48000, smooth = 0, logF = 6.9, gain = 0, q = 0.707, mix = 0;
    double atk = 0, rel = 0, rmsC = 0, ms = 0, dynDb = 0;
    int counter = 0;
    bool primed = false;
};

struct Engine {
    std::array<Band, kBands> bands;
    void prepare(double fs) { for (auto& b : bands) b.prepare(fs); }
    void process(float* left, float* right, int n) {   // right == nullptr: mono
        for (int i = 0; i < n; ++i) {
            double l = left[i], r = right ? right[i] : 0.0;
            for (auto& b : bands) b.process(l, r, right != nullptr);
            left[i] = (float) l; if (right) right[i] = (float) r;
        }
    }
};
}
