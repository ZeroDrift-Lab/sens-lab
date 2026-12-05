#include <algorithm>
// Simulated players with a known best sensitivity; checks the model recovers it.
// Build: g++ -std=c++17 -O2 -I../src test_model.cpp -o test_model
#include "model.hpp"
#include <cstdio>
#include <random>

using namespace sl;

struct Player { double flickBest, trackBest, noise; };

// std::normal_distribution etc. differ between standard libraries (MSVC vs libstdc++),
// so derive everything from raw mt19937 output, which is identical everywhere.
static double U01(std::mt19937& g) { return (g() + 0.5) / 4294967296.0; }
static double Nrm(std::mt19937& g) { double u = U01(g), v = U01(g); return std::sqrt(-2 * std::log(u)) * std::cos(6.283185307179586 * v); }

static FlickRound simFlick(const Player& p, double m, std::mt19937& g, int n) {
    auto N = [](std::mt19937& gg) { return Nrm(gg); }; auto U = [](std::mt19937& gg) { return U01(gg); };
    FlickRound r; r.mult = m; r.sens = 0.4 * m;
    double off = std::log(m / p.flickBest);
    for (int i = 0; i < n; i++) {
        FlickRec e; e.distDeg = 10 + U(g) * 34; e.radDeg = 2.05;
        double id = std::log2(e.distDeg / (2 * e.radDeg) + 1);
        double t = (0.22 + 0.11 * id) * (1 + 1.4 * off * off) * std::exp(p.noise * N(g));
        double miss = clampd(0.06 + 0.6 * off * off, 0, 0.8);
        e.clicks = 1; while (U(g) < miss && e.clicks < 6) e.clicks++;
        e.timeMs = U(g) < 0.03 ? -1 : t * 1000;
        e.landing = 0.95 * std::exp(0.5 * off + 0.08 * N(g));
        e.over = e.landing > 1.05; e.reactMs = 200 + 30 * N(g);
        r.recs.push_back(e);
    }
    summarize(r); return r;
}
static TrackRound simTrack(const Player& p, double m, std::mt19937& g, int segs) {
    auto N = [](std::mt19937& gg) { return Nrm(gg); };
    TrackRound r; r.mult = m; r.sens = 0.4 * m;
    double off = std::log(m / p.trackBest);
    for (int i = 0; i < segs; i++) {
        TrackSeg s; s.speed = i % 3; s.t = 2.5;
        double sp = s.speed;   // fast strafes like a little more sens
        double o2 = std::log(m / (p.trackBest * (1 + 0.08 * (sp - 1))));
        double q = clampd(0.72 - 0.1 * sp - 0.9 * o2 * o2 + 0.05 * N(g), 0.02, 0.99);
        s.kInt = q * s.t; s.tOn = clampd(q + 0.1, 0, 1) * s.t; s.tHead = 0.2 * s.tOn; s.errInt = (1 - q) * 3 * s.t;
        s.lagInt = (0.3 - off) * s.t; s.lagT = s.t; s.jitInt = 400 * s.t; s.revs = 3; s.offRev = 0.1;
        r.segs.push_back(s);
    }
    (void)off; summarize(r); return r;
}

// One simulated session; returns |log error| of flick peak, tracking peak, and how far the
// recommendation lands outside the player's true [flickBest, trackBest] range.
struct Err { double f, t, j; Report R; };
static Err session(Player p, double wF, unsigned seed, bool refine) {
    std::mt19937 g(seed);
    std::vector<FlickRound> F; std::vector<TrackRound> T;
    for (double m : {0.6, 0.77, 1.0, 1.3, 1.67}) { F.push_back(simFlick(p, m, g, 15)); T.push_back(simTrack(p, m, g, 6)); }
    if (refine) {
        Report pre = analyze(F, T, 0.4, wF, false);
        for (double m : {pre.mult / 1.15, pre.mult, pre.mult * 1.15}) { F.push_back(simFlick(p, m, g, 15)); T.push_back(simTrack(p, m, g, 6)); }
    }
    Err e; e.R = analyze(F, T, 0.4, wF, true, seed);
    e.f = std::fabs(e.R.flick.xOpt - std::log(p.flickBest));
    e.t = std::fabs(e.R.track.xOpt - std::log(p.trackBest));
    double lo = 0.4 * std::min(p.flickBest, p.trackBest), hi = 0.4 * std::max(p.flickBest, p.trackBest);
    e.j = e.R.sens < lo ? std::log(lo / e.R.sens) : e.R.sens > hi ? std::log(e.R.sens / hi) : 0;
    return e;
}
static double pct(std::vector<double> v, double q) { std::sort(v.begin(), v.end()); return v[(size_t)(q * (v.size() - 1))]; }
static double asPct(double logErr) { return 100 * (std::exp(logErr) - 1); }

// The model is statistical, so test it statistically: 40 simulated players per scenario,
// checking the typical (median) and bad-day (90th percentile) error. A single unlucky
// session can't fail the build, but a real regression in the model will.
static int run(const char* name, Player p, double wF, unsigned seed0, bool refine) {
    std::vector<double> ef, et, ej;
    for (unsigned s = 0; s < 40; s++) { Err e = session(p, wF, seed0 * 1000 + s, refine); ef.push_back(e.f); et.push_back(e.t); ej.push_back(e.j); }
    double f50 = pct(ef, .5), f90 = pct(ef, .9), t50 = pct(et, .5), t90 = pct(et, .9), j90 = pct(ej, .9);
    bool okF = f50 < std::log(1.12) && f90 < std::log(1.45);
    bool okT = t50 < std::log(1.06) && t90 < std::log(1.15);
    bool okJ = j90 < std::log(1.10);
    std::printf("%-28s flick err med %4.1f%% p90 %4.1f%% %s | track med %4.1f%% p90 %4.1f%% %s | rec outside true range p90 %4.1f%% %s\n",
                name, asPct(f50), asPct(f90), okF ? "ok" : "FAIL", asPct(t50), asPct(t90), okT ? "ok" : "FAIL", asPct(j90), okJ ? "ok" : "FAIL");
    return (okF && okT && okJ) ? 0 : 1;
}

int main() {
    int fails = 0;
    fails += run("slow-sens player", {0.80, 0.90, 0.12}, 0.6, 1, true);
    fails += run("fast-sens player", {1.30, 1.40, 0.12}, 0.6, 2, true);
    fails += run("split player (flick<track)", {0.75, 1.25, 0.12}, 0.6, 3, true);
    fails += run("split, tracking focus", {0.75, 1.25, 0.12}, 0.3, 4, true);
    fails += run("already tuned, noisy", {1.00, 1.00, 0.25}, 0.6, 5, false);
    // Insights for one case, to read them.
    std::mt19937 g(9); Player p{0.8, 1.1, 0.12};
    std::vector<FlickRound> F; std::vector<TrackRound> T;
    for (double m : {0.6, 0.77, 1.0, 1.3, 1.67}) { F.push_back(simFlick(p, m, g, 15)); T.push_back(simTrack(p, m, g, 6)); }
    Report R = analyze(F, T, 0.4, 0.6);
    for (auto& s : R.insights) std::printf("  - %s\n", s.c_str());
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails;
}
