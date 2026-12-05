// Headless self-test driver, included into main.cpp only when SENSLAB_SELFTEST is defined.
// A bot whose ideal sens is 0.85x the base plays a full test, pauses once, runs both
// practice modes, and visits every results tab.
static int ST_phase = 0; static double ST_born = -1, ST_t0 = 0, ST_y0 = 0, ST_p0 = 0; static int ST_rounds = 0; static bool ST_paused = false;
static void selftest(long long frame, bool& click, float dt) {
    std::normal_distribution<double> N(0, 1);
    double g = std::pow(curSens / (TEST.base * 0.85), 0.6);           // >1 overshoots, <1 undershoots
    if (frame == 3) { if (const char* gm = std::getenv("ST_GAME")) { S.game = std::atoi(gm); syncFields(); } S.length = 1; S.weighting = 0; startTest(Kind::Full); }
    if (scr == Scr::Ready) { startCurrentRound(); ST_rounds++; return; }
    if (scr == Scr::Flick && !ORBS.empty()) {
        Vector3 d = norm3(ORBS[0].p - EYE); double ty = std::atan2(d.x, d.z), tp = std::asin(d.y), now = GetTime();
        if (FA.born != ST_born) { ST_born = FA.born; ST_y0 = yawA; ST_p0 = pitchA; }
        double t = now - ST_born;
        if (t < 0.18) return;
        if (t < 0.36) {    // ballistic phase towards start + g * (target - start)
            double k = std::min(1.0, (t - 0.18) / 0.15), e = 1 - std::pow(1 - k, 3);
            yawA = (float)(ST_y0 + wrapA(ty - ST_y0) * g * e); pitchA = (float)(ST_p0 + (tp - ST_p0) * g * e);
        } else {           // slow correction
            yawA += (float)(wrapA(ty - yawA) * std::min(1.0, dt * 9.0) + N(RNG) * 0.0004);
            pitchA += (float)((tp - pitchA) * std::min(1.0, dt * 9.0) + N(RNG) * 0.0004);
            if (rayHitsSphere(EYE, fwd(), ORBS[0].p, ORBS[0].r)) click = true;
            else if (RNG() % 400 == 0) click = true;    // the odd stray shot
        }
        if (!ST_paused && ST_rounds == 3 && t > 0.3) { ST_paused = true; pauseGame(); resumeGame(); }
    }
    if (scr == Scr::Track || scr == Scr::PTrack) {
        Vector3 d = norm3(enemyAim() - EYE); double ty = std::atan2(d.x, d.z), tp = std::asin(d.y);
        double gain = std::min(1.0, dt * 14.0 / std::max(0.4, std::fabs(std::log(g)) * 4 + 0.6));
        yawA += (float)(wrapA(ty - yawA) * gain + N(RNG) * 0.001 * (1 + 3 * std::fabs(std::log(g))));
        pitchA += (float)((tp - pitchA) * gain);
    }
    if (scr == Scr::PFlick && !ORBS.empty()) { lookAt(ORBS[0].p); click = true; }
    if (scr == Scr::Results) {
        if (ST_phase == 0) {
            ST_phase = 1; ST_t0 = GetTime();
            std::printf("%s: rounds played: %d flick, %d tracking, hfov at 16:9 %.1f deg\n", GAMES[TEST.game].name, (int)TEST.F.size(), (int)TEST.T.size(), 2 * std::atan(std::tan(GM().vfov / 2 * DEG2RAD) * 16.0 / 9.0) * RAD2DEG);
            std::printf("recommended %.3f [%.3f-%.3f] conf %.0f%%  flick best %.3f  track best %.3f  (bot ideal %.3f)\n", REP.sens, REP.ciLo, REP.ciHi, REP.conf * 100,
                        TEST.base * std::exp(REP.flick.xOpt), TEST.base * std::exp(REP.track.xOpt), TEST.base * 0.85);
            for (auto& r : TEST.F) if (!r.warm) std::printf("  flick %.3f score %.2f acc %.0f%% med %.0f land %.0f%% react %.0f\n", r.sens, r.score, r.acc * 100, r.medianMs, r.landPct, r.reactMs);
            for (auto& r : TEST.T) if (!r.warm) std::printf("  track %.3f score %.0f on %.0f%% head %.0f%% err %.2f lag %+.2f lost %.0f noise %.0f\n", r.sens, r.score, r.onPct, r.headPct, r.errDeg, r.lag, r.lostMs, r.jitter);
            for (auto& s : REP.insights) std::printf("  - %s\n", s.c_str());
        }
        double t = GetTime() - ST_t0; resTab = t < 0.5 ? 0 : t < 1.0 ? 1 : 2;
        if (t > 1.5 && ST_phase == 1) { ST_phase = 2; std::ofstream o("/tmp/senslab_selftest_report.txt"); o << reportText(); startPractice(false, REP.sens, repGame); }
    }
    if (scr == Scr::PDone) {
        if (ST_phase == 2) { std::printf("flick practice: %d hits, score %d\n", PR.hits, PR.score); ST_phase = 3; startPractice(true, REP.sens, repGame); }
        else if (ST_phase == 3) { std::printf("tracking practice: on target %.0f%%\n", 100 * PR.tOn / PR.tAll); QUIT = true; }
    }
}
