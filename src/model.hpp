// Sens Lab - sensitivity model.
// Pure C++ (no graphics). Turns raw flick and tracking measurements into
// per-round scores, fits a performance curve for each test, and fuses both
// into one recommended sensitivity with a bootstrap confidence range.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <random>
#include <string>
#include <vector>

namespace sl {

// ---------------------------------------------------------------- helpers
inline double clampd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }
inline double meanv(const std::vector<double>& v) {
    if (v.empty()) return 0.0;
    double s = 0; for (double x : v) s += x; return s / (double)v.size();
}
inline double medianv(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}
inline double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    double idx = p * (double)(v.size() - 1);
    size_t i = (size_t)idx; double f = idx - (double)i;
    return i + 1 < v.size() ? v[i] * (1 - f) + v[i + 1] * f : v[i];
}
inline std::string fmt(const char* f, double a) { char b[128]; std::snprintf(b, sizeof b, f, a); return b; }

// Least-squares polynomial (normal equations + Gauss-Jordan with pivoting).
struct Poly {
    std::vector<double> c; double r2 = 0; bool ok = false;
    double operator()(double x) const { double y = 0, p = 1; for (double k : c) { y += k * p; p *= x; } return y; }
};
inline Poly polyfit(const std::vector<double>& x, const std::vector<double>& y, int deg, const std::vector<double>* w = nullptr) {
    Poly P; const int k = deg + 1; const size_t n = x.size();
    if ((int)n < k) return P;
    std::vector<std::vector<double>> M(k, std::vector<double>(k, 0.0));
    std::vector<double> v(k, 0.0), p(k);
    for (size_t j = 0; j < n; j++) {
        p[0] = 1; for (int i = 1; i < k; i++) p[i] = p[i - 1] * x[j];
        const double wj = w ? (*w)[j] : 1.0;
        for (int a = 0; a < k; a++) { v[a] += wj * p[a] * y[j]; for (int b = 0; b < k; b++) M[a][b] += wj * p[a] * p[b]; }
    }
    for (int c = 0; c < k; c++) {
        int pv = c;
        for (int r = c + 1; r < k; r++) if (std::fabs(M[r][c]) > std::fabs(M[pv][c])) pv = r;
        std::swap(M[c], M[pv]); std::swap(v[c], v[pv]);
        if (std::fabs(M[c][c]) < 1e-12) return P;
        for (int r = 0; r < k; r++) {
            if (r == c) continue;
            double f = M[r][c] / M[c][c];
            for (int b = c; b < k; b++) M[r][b] -= f * M[c][b];
            v[r] -= f * v[c];
        }
    }
    P.c.resize(k);
    for (int i = 0; i < k; i++) P.c[i] = v[i] / M[i][i];
    double sw = 0, my = 0, ss = 0, sr = 0;
    for (size_t j = 0; j < n; j++) { double wj = w ? (*w)[j] : 1.0; sw += wj; my += wj * y[j]; }
    my /= sw;
    for (size_t j = 0; j < n; j++) { double wj = w ? (*w)[j] : 1.0, e = y[j] - P(x[j]); sr += wj * e * e; ss += wj * (y[j] - my) * (y[j] - my); }
    P.r2 = ss > 1e-12 ? 1 - sr / ss : 0; P.ok = true;
    return P;
}
// Gaussian kernel regression, used when the quadratic does not describe the data.
inline double kernel(const std::vector<double>& x, const std::vector<double>& y, double at, double bw) {
    double s = 0, w = 0;
    for (size_t i = 0; i < x.size(); i++) { double d = (x[i] - at) / bw, k = std::exp(-0.5 * d * d); s += k * y[i]; w += k; }
    return w > 0 ? s / w : 0;
}

// ---------------------------------------------------------------- flick data
struct FlickRec {
    double distDeg = 0, radDeg = 0;   // angular distance to target, angular radius
    double timeMs = -1;               // time to kill, -1 = timed out
    int clicks = 0;
    double landing = -1;              // where the first movement stopped, as a fraction of the distance
    bool over = false;                // crosshair passed beyond the target at some point
    double reactMs = -1;              // time until the mouse started moving
};
struct FlickRound {
    double mult = 1, sens = 0; bool warm = false; int phase = 0;
    std::vector<FlickRec> recs;
    // derived
    double score = 0, tp = 0, acc = 0, completion = 0, medianMs = 0, landPct = -1, lnLand = 0, overPct = 0, reactMs = 0;
    bool hasLand = false; int hits = 0, shots = 0;
};
inline void summarize(FlickRound& r) {
    std::vector<double> tps, times, lands, reacts; int clicks = 0, hits = 0, over = 0;
    for (const auto& e : r.recs) {
        clicks += e.clicks;
        if (e.timeMs > 0) {
            hits++;
            tps.push_back(std::log2(e.distDeg / (2 * e.radDeg) + 1) / (e.timeMs / 1000.0));   // Fitts throughput, bits/s
            times.push_back(e.timeMs);
        }
        if (e.landing > 0) lands.push_back(std::log(clampd(e.landing, 0.3, 3.0)));
        if (e.over) over++;
        if (e.reactMs > 0) reacts.push_back(e.reactMs);
    }
    r.hits = hits; r.shots = clicks;
    r.acc = hits / (double)std::max(1, clicks);
    r.completion = r.recs.empty() ? 0 : hits / (double)r.recs.size();
    r.tp = meanv(tps);
    // Score uses a smoothed accuracy (as if every round also had 4 extra clean hits) so a
    // single stray miss in a 10-20 target round doesn't swing the curve.
    double accS = (hits + 4.0) / (std::max(1, clicks) + 4.0);
    double compS = r.recs.empty() ? 0 : (hits + 2.0) / (r.recs.size() + 2.0);
    r.score = r.tp * accS * compS;
    r.medianMs = medianv(times);
    r.hasLand = lands.size() >= 3;
    r.lnLand = r.hasLand ? meanv(lands) : 0;
    r.landPct = r.hasLand ? std::exp(r.lnLand) * 100 : -1;
    r.overPct = r.recs.empty() ? 0 : 100.0 * over / (double)r.recs.size();
    r.reactMs = medianv(reacts);
}

// ---------------------------------------------------------------- tracking data
enum { SPD_SLOW = 0, SPD_MED = 1, SPD_FAST = 2, NSPD = 3 };
struct TrackSeg {           // one stretch of tracking at one strafe speed; all values time-integrated
    int speed = 0;
    double t = 0, tOn = 0, tHead = 0;   // seconds measured, on body, on head
    double kInt = 0;                    // integral of closeness score (Gaussian of error / hitbox radius)
    double errInt = 0;                  // integral of angular error, degrees
    double lagInt = 0, lagT = 0;        // signed error along the motion direction (+ = behind)
    double jitInt = 0;                  // integral of squared relative angular velocity (deg/s)^2
    int revs = 0; double offRev = 0;    // direction changes, and seconds off target in the 0.6 s after each
};
struct TrackRound {
    double mult = 1, sens = 0; bool warm = false; int phase = 0;
    std::vector<TrackSeg> segs;
    double score = 0, onPct = 0, headPct = 0, errDeg = 0, lag = 0, lostMs = 0, jitter = 0;
    double spScore[NSPD] = {0, 0, 0}; bool spHas[NSPD] = {false, false, false};
};
inline void summarize(TrackRound& r) {
    double T = 0, on = 0, hd = 0, er = 0, lg = 0, lt = 0, ji = 0, off = 0; int rv = 0;
    std::vector<double> sc; double sp[NSPD] = {0, 0, 0}; int spn[NSPD] = {0, 0, 0};
    for (const auto& s : r.segs) {
        if (s.t <= 0.2) continue;
        double v = 100.0 * s.kInt / s.t;
        sc.push_back(v); sp[s.speed] += v; spn[s.speed]++;
        T += s.t; on += s.tOn; hd += s.tHead; er += s.errInt; lg += s.lagInt; lt += s.lagT; ji += s.jitInt; rv += s.revs; off += s.offRev;
    }
    r.score = meanv(sc);
    r.onPct = T > 0 ? 100 * on / T : 0;
    r.headPct = T > 0 ? 100 * hd / T : 0;
    r.errDeg = T > 0 ? er / T : 0;
    r.lag = lt > 0 ? lg / lt : 0;
    r.jitter = T > 0 ? std::sqrt(ji / T) : 0;
    r.lostMs = rv > 0 ? 1000 * off / rv : 0;
    for (int i = 0; i < NSPD; i++) { r.spHas[i] = spn[i] > 0; r.spScore[i] = spn[i] ? sp[i] / spn[i] : 0; }
}

// ---------------------------------------------------------------- curves
struct Curve {
    bool valid = false, quad = false, edge = false;
    Poly q; std::vector<double> xs, ys;          // x = ln(multiplier of base sens)
    double lo = 0, hi = 0, xOpt = 0, yOpt = 0, conf = 0, sharp = 0, r2 = 0;
    double operator()(double x) const { return quad ? q(x) : kernel(xs, ys, x, 0.22); }
};
inline Curve fitCurve(const std::vector<double>& xs, const std::vector<double>& ys) {
    Curve C; if (xs.size() < 3) return C;
    C.xs = xs; C.ys = ys;
    double mn = *std::min_element(xs.begin(), xs.end()), mx = *std::max_element(xs.begin(), xs.end());
    if (mx - mn < 1e-6) return C;
    C.lo = mn - 0.08; C.hi = mx + 0.08;
    // Local quadratic: weight rounds by closeness to the smoothed peak so far-off rounds
    // (which fall off non-quadratically) don't drag the vertex around.
    double kb = -1e18, kx = 0;
    for (int i = 0; i <= 120; i++) { double x = mn + (mx - mn) * i / 120.0, y = kernel(xs, ys, x, 0.22); if (y > kb) { kb = y; kx = x; } }
    std::vector<double> w(xs.size());
    for (size_t i = 0; i < xs.size(); i++) { double d = (xs[i] - kx) / 0.42; w[i] = std::exp(-0.5 * d * d); }
    C.q = polyfit(xs, ys, 2, &w);
    C.quad = C.q.ok && C.q.c[2] < 0 && C.q.r2 > 0.2;
    if (C.quad) C.r2 = C.q.r2;
    else {   // goodness of fit of the smoother, discounted because it fits local noise
        double my = meanv(ys), ss = 0, sr = 0;
        for (size_t i = 0; i < xs.size(); i++) { double e = ys[i] - kernel(xs, ys, xs[i], 0.22); sr += e * e; ss += (ys[i] - my) * (ys[i] - my); }
        C.r2 = ss > 1e-12 ? std::max(0.0, 1 - sr / ss) * 0.7 : 0;
    }
    double best = -1e18, bx = 0;
    for (int i = 0; i <= 240; i++) { double x = C.lo + (C.hi - C.lo) * i / 240.0, y = C(x); if (y > best) { best = y; bx = x; } }
    C.xOpt = bx; C.yOpt = best;
    C.edge = bx < mn + 0.02 || bx > mx - 0.02;
    C.conf = clampd(0.15 + 0.6 * C.r2 + (xs.size() >= 6 ? 0.05 : 0) + (xs.size() >= 8 ? 0.1 : 0), 0.08, 0.95);
    if (C.edge) C.conf *= 0.7;
    double yl = C(bx - 0.18), yr = C(bx + 0.18);
    C.sharp = best > 1e-9 ? clampd((best - (yl + yr) / 2) / best, 0, 1) : 0;
    C.valid = true;
    return C;
}

// ---------------------------------------------------------------- fusion
struct Report {
    bool hasFlick = false, hasTrack = false;
    Curve flick, track, speed[NSPD];
    Poly land; bool balOk = false; double xBal = 0, balConf = 0;
    double lo = 0, hi = 0;
    std::vector<double> gx, gF, gT, gJ;            // normalised curves on a grid, for charts
    double base = 0, wFlick = 0.6, aF = 0, aT = 0;
    double x = 0, mult = 1, sens = 0, conf = 0, ciLo = 0, ciHi = 0;
    std::vector<std::string> insights;
};

inline void solve(const std::vector<FlickRound>& F, const std::vector<TrackRound>& T, double base, double wFlick, Report& R) {
    R.base = base; R.wFlick = wFlick;
    std::vector<double> fx, fy, tx, ty, lx, ly, sx[NSPD], sy[NSPD];
    for (const auto& r : F) if (!r.warm) {
        fx.push_back(std::log(r.mult)); fy.push_back(r.score);
        if (r.hasLand) { lx.push_back(std::log(r.mult)); ly.push_back(r.lnLand); }
    }
    for (const auto& r : T) if (!r.warm) {
        tx.push_back(std::log(r.mult)); ty.push_back(r.score);
        for (int s = 0; s < NSPD; s++) if (r.spHas[s]) { sx[s].push_back(std::log(r.mult)); sy[s].push_back(r.spScore[s]); }
    }
    R.flick = fitCurve(fx, fy); R.track = fitCurve(tx, ty);
    R.hasFlick = R.flick.valid; R.hasTrack = R.track.valid;
    for (int s = 0; s < NSPD; s++) R.speed[s] = fitCurve(sx[s], sy[s]);
    if (!R.hasFlick && !R.hasTrack) { R.x = 0; R.mult = 1; R.sens = base; R.conf = 0; return; }

    R.lo = 1e9; R.hi = -1e9;
    if (R.hasFlick) { R.lo = std::min(R.lo, R.flick.lo); R.hi = std::max(R.hi, R.flick.hi); }
    if (R.hasTrack) { R.lo = std::min(R.lo, R.track.lo); R.hi = std::max(R.hi, R.track.hi); }

    // Each test's weight is the user's priority scaled by how trustworthy that test's curve is.
    double aF = R.hasFlick ? wFlick * (0.35 + 0.65 * R.flick.conf) : 0;
    double aT = R.hasTrack ? (1 - wFlick) * (0.35 + 0.65 * R.track.conf) : 0;
    double s = aF + aT; aF /= s; aT /= s; R.aF = aF; R.aT = aT;

    const int N = 200; R.gx.assign(N + 1, 0); R.gF.assign(N + 1, 0); R.gT.assign(N + 1, 0); R.gJ.assign(N + 1, 0);
    double best = -1e18, bx = 0;
    for (int i = 0; i <= N; i++) {
        double x = R.lo + (R.hi - R.lo) * i / N; R.gx[i] = x;
        double nf = R.hasFlick && R.flick.yOpt > 0 ? std::max(0.0, R.flick(x) / R.flick.yOpt) : 0;
        double nt = R.hasTrack && R.track.yOpt > 0 ? std::max(0.0, R.track(x) / R.track.yOpt) : 0;
        double j = aF * nf + aT * nt;
        R.gF[i] = nf; R.gT[i] = nt; R.gJ[i] = j;
        if (j > best) { best = j; bx = x; }
    }
    // Flick landing balance: where the first movement lands at ~95% of the distance (a well-tuned ballistic flick).
    R.balOk = false;
    if (lx.size() >= 3) {
        R.land = polyfit(lx, ly, 1);
        if (R.land.ok && R.land.c[1] > 0.02) {
            R.xBal = clampd((std::log(0.95) - R.land.c[0]) / R.land.c[1], R.lo, R.hi);
            R.balConf = std::max(0.0, R.land.r2); R.balOk = true;
        }
    }
    double beta = R.balOk ? 0.25 * R.balConf * aF : 0;
    R.x = (1 - beta) * bx + beta * R.xBal;
    R.mult = std::exp(R.x); R.sens = base * R.mult;

    double c = aF * (R.hasFlick ? R.flick.conf : 0) + aT * (R.hasTrack ? R.track.conf : 0);
    if (R.hasFlick && R.hasTrack) c -= std::min(0.2, std::fabs(R.flick.xOpt - R.track.xOpt) * 0.4);
    R.conf = clampd(c, 0.05, 0.97);
}

// Bootstrap: resample targets inside each flick round and segments inside each tracking round,
// re-solve, and read the spread of recommendations.
inline void bootstrap(const std::vector<FlickRound>& F, const std::vector<TrackRound>& T, Report& R, int iters, unsigned seed) {
    std::mt19937 rng(seed); std::vector<double> out, fx, tx, xs;
    for (int it = 0; it < iters; it++) {
        std::vector<FlickRound> f2 = F; std::vector<TrackRound> t2 = T;
        for (auto& r : f2) {
            if (r.recs.empty()) continue;
            std::vector<FlickRec> nr; for (size_t i = 0; i < r.recs.size(); i++) nr.push_back(r.recs[rng() % r.recs.size()]);
            r.recs = nr; summarize(r);
        }
        for (auto& r : t2) {
            if (r.segs.empty()) continue;
            std::vector<TrackSeg> ns; for (size_t i = 0; i < r.segs.size(); i++) ns.push_back(r.segs[rng() % r.segs.size()]);
            r.segs = ns; summarize(r);
        }
        Report b; solve(f2, t2, R.base, R.wFlick, b);
        if (b.hasFlick || b.hasTrack) { out.push_back(b.sens); xs.push_back(b.x); }
        if (b.hasFlick) fx.push_back(b.flick.xOpt);
        if (b.hasTrack) tx.push_back(b.track.xOpt);
    }
    if (out.size() < 10) { R.ciLo = R.ciHi = R.sens; return; }
    // Bagging: the median over resamples is a steadier estimate than one fit's argmax.
    R.x = 0.5 * R.x + 0.5 * medianv(xs); R.mult = std::exp(R.x); R.sens = R.base * R.mult;
    if (fx.size() >= 10) R.flick.xOpt = 0.5 * R.flick.xOpt + 0.5 * medianv(fx);
    if (tx.size() >= 10) R.track.xOpt = 0.5 * R.track.xOpt + 0.5 * medianv(tx);
    R.ciLo = std::min(percentile(out, 0.10), R.sens); R.ciHi = std::max(percentile(out, 0.90), R.sens);
    double width = std::log(R.ciHi / R.ciLo);
    R.conf = clampd(0.6 * R.conf + 0.4 * clampd(1 - width / 0.45, 0, 1), 0.05, 0.97);
}

inline std::string s3(double v) { return fmt("%.3f", v); }

inline void buildInsights(const std::vector<FlickRound>& F, const std::vector<TrackRound>& T, Report& R) {
    auto& I = R.insights; I.clear();
    const double b = R.base;
    double sF = b * std::exp(R.flick.xOpt), sT = b * std::exp(R.track.xOpt);
    int pct = (int)std::lround((R.sens / b - 1) * 100);

    if (R.hasFlick && R.hasTrack) {
        if (std::fabs(R.flick.xOpt - R.track.xOpt) < 0.06)
            I.push_back("Both tests agree: your flicks and your tracking peak near " + s3(R.sens) + ".");
        else
            I.push_back("Flicks peak at " + s3(sF) + " and tracking peaks at " + s3(sT) + ". Weighted " +
                        fmt("%.0f", R.wFlick * 100) + "/" + fmt("%.0f", (1 - R.wFlick) * 100) +
                        " flick/tracking and by how reliable each test was, the best overall is " + s3(R.sens) + ".");
    }
    if (std::abs(pct) < 5) I.push_back("Your current sens " + s3(b) + " is already within 5% of your sweet spot.");
    else if (pct < 0) I.push_back("Your current sens is about " + fmt("%.0f", (double)-pct) + "% too fast for you. Lower sens gave you steadier, more accurate aim.");
    else I.push_back("Your current sens is about " + fmt("%.0f", (double)pct) + "% too slow for you. Higher sens got you to targets faster without hurting accuracy.");

    for (const auto& r : F) if (!r.warm && std::fabs(std::log(r.mult)) < 0.01 && r.hasLand) {
        double L = r.landPct;
        if (L < 90) I.push_back("At your current sens your first flick stopped at " + fmt("%.0f", L) + "% of the distance before you corrected, which usually means the sens is a little slow for you.");
        else if (L > 105) I.push_back("At your current sens your first flick travelled " + fmt("%.0f", L) + "% of the distance, so you overshoot and pull back.");
        else I.push_back("At your current sens your first flick landed at " + fmt("%.0f", L) + "% of the distance, right where a well-tuned flick lands.");
        break;
    }
    for (const auto& r : T) if (!r.warm && std::fabs(std::log(r.mult)) < 0.01) {
        if (r.lag > 0.35) I.push_back("At your current sens your crosshair trails strafing enemies by about " + fmt("%.0f", r.lag * 50) + "% of a body width. " +
                                      (pct >= 5 ? std::string("The higher recommended sens should help you keep up.") : std::string("Lead the strafe slightly rather than reacting to it.")));
        else if (r.lag < -0.2) I.push_back("At your current sens you tend to run ahead of strafing enemies and correct back, a sign of over-steering.");
        break;
    }
    if (R.speed[SPD_SLOW].valid && R.speed[SPD_FAST].valid) {
        double sl = b * std::exp(R.speed[SPD_SLOW].xOpt), sf = b * std::exp(R.speed[SPD_FAST].xOpt);
        if (sf > sl * 1.12) I.push_back("Fast strafes favour a higher sens (" + s3(sf) + ") than slow ones (" + s3(sl) + "): extra speed helps you keep up, at a small cost to micro-adjustments.");
        else if (sl > sf * 1.12) I.push_back("Unusually, you tracked fast strafes better at lower sens (" + s3(sf) + ") than slow ones (" + s3(sl) + "). Your arm does the work on fast targets.");
        double ys = R.speed[SPD_SLOW](R.x), yf = R.speed[SPD_FAST](R.x);
        if (ys > 0 && yf < ys * 0.75) I.push_back("Fast strafes are your weakest tracking speed: " + fmt("%.0f", yf) + " vs " + fmt("%.0f", ys) + " on slow targets near your best sens.");
    }
    const Curve& main = R.aF >= R.aT ? R.flick : R.track;
    if (main.valid) {
        if (main.sharp > 0.12) I.push_back("Your aim is sens-sensitive: performance drops noticeably 20% away from the peak, so it's worth sticking with this number.");
        else I.push_back("Your aim is fairly sens-tolerant: anything within about 10% of " + s3(R.sens) + " should feel similar.");
    }
    if ((R.hasFlick && R.flick.edge) || (R.hasTrack && R.track.edge))
        I.push_back("One of your peaks sits at the edge of the tested range. Use Retest around it to confirm the value.");
    std::vector<double> rx;
    for (const auto& r : F) if (r.reactMs > 0) rx.push_back(r.reactMs);
    if (!rx.empty()) I.push_back("Median reaction to a new flick target: " + fmt("%.0f", medianv(rx)) + " ms.");
    if (R.conf < 0.45) I.push_back("The data was noisy (confidence " + fmt("%.0f", R.conf * 100) + "%). Precise mode or a retest will tighten the range.");
}

inline Report analyze(const std::vector<FlickRound>& F, const std::vector<TrackRound>& T, double base, double wFlick, bool boot = true, unsigned seed = 1234) {
    Report R; solve(F, T, base, wFlick, R);
    if (boot && (R.hasFlick || R.hasTrack)) bootstrap(F, T, R, 200, seed);
    else { R.ciLo = R.ciHi = R.sens; }
    buildInsights(F, T, R);
    return R;
}

} // namespace sl
