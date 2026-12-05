// Simulated players with a known best sensitivity; checks the model recovers it.
// Build: g++ -std=c++17 -O2 -I../src test_model.cpp -o test_model
#include "model.hpp"
#include <cstdio>
#include <random>

using namespace sl;

struct Player { double flickBest, trackBest, noise; };

static FlickRound simFlick(const Player& p, double m, std::mt19937& g, int n) {
    std::normal_distribution<double> N(0, 1); std::uniform_real_distribution<double> U(0, 1);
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
    std::normal_distribution<double> N(0, 1);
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

static int run(const char* name, Player p, double wF, unsigned seed, bool refine) {
    std::mt19937 g(seed);
    std::vector<FlickRound> F; std::vector<TrackRound> T;
    std::vector<double> ms = {0.6, 0.77, 1.0, 1.3, 1.67};
    for (double m : ms) { F.push_back(simFlick(p, m, g, 15)); T.push_back(simTrack(p, m, g, 6)); }
    if (refine) {
        Report pre = analyze(F, T, 0.4, wF, false);
        for (double m : {pre.mult / 1.15, pre.mult, pre.mult * 1.15}) { F.push_back(simFlick(p, m, g, 15)); T.push_back(simTrack(p, m, g, 6)); }
    }
    Report R = analyze(F, T, 0.4, wF, true, seed);
    double sF = 0.4 * std::exp(R.flick.xOpt), sT = 0.4 * std::exp(R.track.xOpt);
    double expF = 0.4 * p.flickBest, expT = 0.4 * p.trackBest;
    bool okF = std::fabs(std::log(sF / expF)) < 0.16, okT = std::fabs(std::log(sT / expT)) < 0.15;
    double lo = std::min(sF, sT) * 0.97, hi = std::max(sF, sT) * 1.03;
    bool okJ = R.sens >= lo && R.sens <= hi;
    std::printf("%-28s flick %.3f (true %.3f) %s | track %.3f (true %.3f) %s | rec %.3f [%.3f-%.3f] conf %.0f%% %s\n",
                name, sF, expF, okF ? "ok" : "FAIL", sT, expT, okT ? "ok" : "FAIL", R.sens, R.ciLo, R.ciHi, R.conf * 100, okJ ? "ok" : "FAIL");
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
