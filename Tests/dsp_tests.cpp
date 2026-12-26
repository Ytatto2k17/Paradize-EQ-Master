#include "../Source/EQEngine.h"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
using namespace pz;
static int fails = 0;
static void check(bool ok, const char* name, double v) {
    std::printf("%s  %s (%.3f)\n", ok ? "OK   " : "FALLO", name, v); if (!ok) ++fails;
}
// ganancia medida con una senoidal real, en dB
static double measure(BandParams p, double f, double fs, double amp = 0.1, bool sideOnly = false) {
    auto e = std::make_unique<Engine>(); e->prepare(fs); e->bands[0].set(p);
    const int n = (int) fs; std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i) { l[i] = (float) (amp * std::sin(2 * kPi * f * i / fs)); r[i] = sideOnly ? -l[i] : l[i]; }
    e->process(l.data(), r.data(), n);
    double s = 0; for (int i = n / 2; i < n; ++i) s += (double) l[i] * l[i];
    return 20 * std::log10(std::sqrt(s / (n / 2)) / (amp / std::sqrt(2.0)) + 1e-12);
}
int main() {
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
        BandParams p; p.on = true; p.freq = 1000; p.gain = 6; p.q = 1.4;
        double v = measure(p, 1000, fs); check(std::abs(v - 6) < 0.05, "campana +6 dB en f0", v);
        p.type = LowCut; p.slope = 1; p.q = 0.7071067811865476;
        v = measure(p, 1000, fs); check(std::abs(v + 3.01) < 0.05, "corte 24 dB/oct: -3 dB en fc", v);
        v = measure(p, 250, fs); check(std::abs(v + 48.2) < 0.6, "corte 24 dB/oct: 2 octavas abajo", v);
        for (int t = Bell; t <= Tilt; ++t) {
            p.type = t; p.freq = 3000; p.gain = -9; p.q = 2;
            v = measure(p, 700, fs);
            const double expected = 20 * std::log10(std::abs(response(p, 700, fs)));
            check(std::abs(v - expected) < 0.1, "curva dibujada = audio medido", v - expected);
        }
    }
    BandParams d; d.on = d.dynamic = true; d.threshold = -30; d.range = -6;
    double v = measure(d, 1000, 48000, 0.5);   check(v < -5 && v > -6.5, "dinamico reduce senal fuerte", v);
    v = measure(d, 1000, 48000, 0.001);        check(std::abs(v) < 0.05, "dinamico ignora senal debil", v);
    BandParams m; m.on = true; m.gain = 12; m.route = Mid;
    v = measure(m, 1000, 48000, 0.1, true);    check(std::abs(v) < 0.01, "banda Mid no toca Side", v);
    m.route = Side;
    v = measure(m, 1000, 48000, 0.1, true);    check(std::abs(v - 12) < 0.05, "banda Side procesa Side", v);

    auto e = std::make_unique<Engine>(); e->prepare(192000); std::srand(1);
    auto rnd = [] { return std::rand() / (double) RAND_MAX; };
    float l[64], r[64]; bool finite = true; float peak = 0;
    for (int block = 0; block < 3000; ++block) {
        if (block % 50 == 0) for (auto& b : e->bands) {
            BandParams p; p.on = rnd() > 0.7; p.dynamic = rnd() > 0.5; p.type = std::rand() % 8;
            p.slope = std::rand() % 4; p.route = std::rand() % 5; p.freq = 10 * std::pow(2200.0, rnd());
            p.gain = rnd() * 12 - 6; p.q = 0.3 + rnd() * 3; b.set(p);
        }
        for (int i = 0; i < 64; ++i) { l[i] = (float) (rnd() - 0.5) * 0.1f; r[i] = (float) (rnd() - 0.5) * 0.1f; }
        e->process(l, r, 64);
        for (float x : l) { finite = finite && std::isfinite(x); peak = std::max(peak, std::abs(x)); }
    }
    check(finite && peak < 100, "estabilidad con cambios aleatorios", peak);
    std::printf("%d fallos\n", fails); return fails ? 1 : 0;
}
