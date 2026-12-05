"""Tests for core.py. Run: python -m pytest tests  (or: python tests/test_core.py)"""
import os, random, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import core


def test_conversions():
    assert abs(core.convert(0.4, "valorant", "cs2") - 1.2727) < 1e-3
    assert abs(core.convert(1.2727, "cs2", "valorant") - 0.4) < 1e-3
    assert abs(core.convert(1.5, "cs2", "apex") - 1.5) < 1e-12
    assert abs(core.convert(0.4, "valorant", "overwatch") - 4.2424) < 1e-3
    # same cm/360 in every game after converting
    base = core.cm360(0.342, 800, "valorant")
    for g in core.GAMES:
        assert abs(core.cm360(core.convert(0.342, "valorant", g), 800, g) - base) < 1e-9
    assert abs(base - 47.74) < 0.05
    assert abs(core.sens_for_cm360(base, 800, "valorant") - 0.342) < 1e-9
    assert core.sens_style(25) == "fast" and core.sens_style(70) == "very slow"
    assert core.fmt_sens(0.400) == "0.4" and core.fmt_sens(1.272727) == "1.273" and core.fmt_sens(12.345) == "12.35"


def test_levels():
    assert core.xp_for_next(0) == 100 and core.xp_for_next(1) == 155
    assert core.level_from_xp(0) == (0, 0, 100)
    assert core.level_from_xp(100)[0] == 1 and core.level_from_xp(254)[0] == 1 and core.level_from_xp(255)[0] == 2
    u = {"xp": 0, "level": 0, "last_xp": 0}
    rng = random.Random(1); ups = []
    for t in range(0, 60 * 40, 30):            # a message every 30 s, cooldown 60 s
        lv = core.award_xp(u, t + 1000, 60, rng)
        if lv: ups.append(lv)
    assert ups == sorted(ups) and ups[0] == 1 and 15 * 40 <= u["xp"] <= 25 * 40
    assert core.progress_bar(50, 100, 10) == "█" * 5 + "░" * 5


def test_reaction():
    u = {}
    assert core.record_reaction(u, 400) is True and core.record_reaction(u, 450) is False and core.record_reaction(u, 300) is True
    assert u["reaction_best"] == 300 and u["reaction_tries"] == 3
    assert core.reaction_rank(200) == "Radiant reflexes" and core.reaction_rank(900) == "Were you AFK?"


def test_trivia_bank():
    seen = set()
    for q, right, wrong, why in core.TRIVIA:
        assert q not in seen; seen.add(q)
        opts = [right] + wrong
        assert len(wrong) == 3 and len(set(opts)) == 4
        assert all(0 < len(o) <= 80 for o in opts), q          # button label limit is 80
        assert len(q) <= 256 and why
    for s in range(50):
        t = core.trivia_question(random.Random(s))
        assert t["options"][t["answer"]] in [r for _, r, _, _ in core.TRIVIA]


def test_fun():
    rng = random.Random(3)
    for m in (5, 10, 15, 30, 60, 200, 1):
        plan = core.warmup(m, rng)
        assert sum(t for _, _, t in plan) == max(5, min(60, m)) and all(t >= 1 for _, _, t in plan)
    for _ in range(20):
        c = core.random_crosshair(rng); assert "Style" in c and "Vibe" in c
    for n in range(1, 6):
        won, kills, chance, beats = core.clutch(n, rng)
        assert len(beats) == kills and (kills == n) == won
    results = {core.rps(p, rng)[1] for p in core.RPS for _ in range(30)}
    assert results == {"win", "lose", "draw"}
    for line in core.ROASTS + core.HYPES: assert "{name}" in line


def test_store():
    d = tempfile.mkdtemp(); p = os.path.join(d, "data.json")
    s = core.Store(p); u = s.user(1, 2); u["trivia"] = 30; s.user(1, 3)["trivia"] = 10; s.save()
    s2 = core.Store(p)
    assert s2.user(1, 2)["trivia"] == 30 and s2.top(1, "trivia")[0] == ("2", 30)
    s2.user(1, 2)["reaction_best"] = 280; s2.user(1, 3)["reaction_best"] = 250
    assert s2.top(1, "reaction_best", reverse=False)[0] == ("3", 250)
    open(p, "w").write("{broken"); assert core.Store(p).data == {}


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"): fn(); print("ok", name)
