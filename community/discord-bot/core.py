"""Zero Drift bot: game logic and data with no Discord dependency (unit-tested in tests/)."""
import json, math, os, random, tempfile, threading, time

# ------------------------------------------------------------------ sensitivity
# Degrees of turn per mouse count at sens 1.0.
GAMES = {
    "valorant": ("Valorant", 0.07),
    "cs2": ("CS2", 0.022),
    "apex": ("Apex Legends", 0.022),
    "overwatch": ("Overwatch 2", 0.0066),
}


def convert(value, src, dst):
    """Same turn per inch of mouse movement in another game."""
    return value * GAMES[src][1] / GAMES[dst][1]


def cm360(sens, dpi, game):
    """Centimetres of mouse movement for one full 360 degree turn."""
    return 2.54 * 360.0 / (GAMES[game][1] * sens * dpi)


def sens_for_cm360(cm, dpi, game):
    return 2.54 * 360.0 / (GAMES[game][1] * cm * dpi)


def sens_style(cm):
    if cm < 20: return "very fast"
    if cm < 30: return "fast"
    if cm < 45: return "medium"
    if cm < 60: return "slow"
    return "very slow"


def fmt_sens(v):
    return f"{v:.3f}".rstrip("0").rstrip(".") if v < 10 else f"{v:.2f}"


# ------------------------------------------------------------------ storage
class Store:
    """Per-server user stats in one JSON file, written atomically."""

    def __init__(self, path):
        self.path = path; self.lock = threading.Lock()
        try:
            with open(path, encoding="utf-8") as f: self.data = json.load(f)
        except (FileNotFoundError, json.JSONDecodeError):
            self.data = {}

    def user(self, guild_id, user_id):
        g = self.data.setdefault(str(guild_id), {})
        return g.setdefault(str(user_id), {"xp": 0, "level": 0, "last_xp": 0, "reaction_best": None,
                                            "reaction_tries": 0, "trivia": 0, "duels_won": 0, "duels_lost": 0, "sens": None})

    def users(self, guild_id):
        return self.data.get(str(guild_id), {})

    def save(self):
        with self.lock:
            d = os.path.dirname(os.path.abspath(self.path)) or "."
            fd, tmp = tempfile.mkstemp(dir=d, suffix=".tmp")
            with os.fdopen(fd, "w", encoding="utf-8") as f: json.dump(self.data, f, indent=1)
            os.replace(tmp, self.path)

    def top(self, guild_id, key, n=10, reverse=True):
        rows = [(uid, u[key]) for uid, u in self.users(guild_id).items() if u.get(key) not in (None, 0)]
        rows.sort(key=lambda r: r[1], reverse=reverse)
        return rows[:n]


# ------------------------------------------------------------------ levels
def xp_for_next(level):
    """XP needed to go from `level` to `level + 1`."""
    return 5 * level * level + 50 * level + 100


def level_from_xp(xp):
    level = 0
    while xp >= xp_for_next(level):
        xp -= xp_for_next(level); level += 1
    return level, xp, xp_for_next(level)


def award_xp(user, now, cooldown=60, rng=random):
    """Give 15-25 XP at most once per cooldown. Returns the new level if it went up, else None."""
    if now - user.get("last_xp", 0) < cooldown: return None
    user["last_xp"] = now
    user["xp"] = user.get("xp", 0) + rng.randint(15, 25)
    level, _, _ = level_from_xp(user["xp"])
    if level > user.get("level", 0):
        user["level"] = level; return level
    return None


def progress_bar(cur, total, width=14):
    filled = int(round(width * cur / total)) if total else 0
    return "█" * filled + "░" * (width - filled)


# ------------------------------------------------------------------ reaction test
def reaction_rank(ms):
    """Discord adds its own delay, so these tiers are generous."""
    for limit, name in ((250, "Radiant reflexes"), (330, "Pro"), (420, "Sharp"), (550, "Solid"), (700, "Warming up")):
        if ms < limit: return name
    return "Were you AFK?"


def record_reaction(user, ms):
    user["reaction_tries"] = user.get("reaction_tries", 0) + 1
    best = user.get("reaction_best")
    if best is None or ms < best:
        user["reaction_best"] = ms; return True
    return False


# ------------------------------------------------------------------ trivia
# (question, correct answer, three wrong answers, explanation)
TRIVIA = [
    ("What does DPI stand for on a mouse?", "Dots per inch", ["Data per input", "Distance per impulse", "Degrees per inch"], "It's how many counts the sensor reports per inch of movement."),
    ("What is eDPI?", "Sens multiplied by DPI", ["DPI divided by sens", "DPI with acceleration on", "Sens per 360 degrees"], "eDPI lets you compare sensitivity between players with different DPI in the same game."),
    ("What does cm/360 measure?", "Mouse travel for a full turn", ["Crosshair size", "Recoil per bullet", "Screen distance per frame"], "It's the most game-independent way to describe sensitivity."),
    ("How many degrees does Valorant turn per mouse count at sens 1.0?", "0.07", ["0.022", "0.0066", "1.0"], "That's why Valorant sens values are small."),
    ("What is CS2's default m_yaw value?", "0.022", ["0.07", "0.044", "0.01"], "Apex Legends uses the same 0.022, so their sens values match."),
    ("To convert a Valorant sens to CS2, you multiply it by about...", "3.18", ["0.31", "10.6", "1.5"], "0.07 divided by 0.022 is about 3.18."),
    ("Which game shares CS2's sensitivity scale?", "Apex Legends", ["Valorant", "Overwatch 2", "Rocket League"], "Both turn 0.022 degrees per count at sens 1.0."),
    ("What does Windows' 'Enhance pointer precision' do?", "Adds mouse acceleration", ["Raises polling rate", "Locks DPI", "Smooths frame times"], "It makes cursor speed depend on how fast you move. Most aimers turn it off."),
    ("What does 'raw input' mean in a game?", "It reads the mouse sensor directly", ["It disables V-Sync", "It removes recoil", "It doubles DPI"], "Windows pointer settings then have no effect in game."),
    ("A 1000 Hz polling rate means the mouse reports every...", "1 millisecond", ["10 milliseconds", "1 second", "0.1 milliseconds"], "Hz is reports per second; 1000 per second is one per millisecond."),
    ("Fitts's law predicts that pointing time grows with...", "Distance and smaller target size", ["Screen brightness", "Mouse weight only", "Frame rate only"], "Sens Lab scores flicks with Fitts throughput, in bits per second."),
    ("What is counter-strafing in CS?", "Tapping the opposite key to stop instantly", ["Strafing while crouched", "Jumping between strafes", "Strafing with a knife out"], "Stopping fast makes your first shot accurate."),
    ("What's the horizontal field of view in Valorant at 16:9?", "103 degrees", ["90 degrees", "106 degrees", "120 degrees"], "Valorant's FOV is fixed."),
    ("CS2's 90 degree FOV is measured at which aspect ratio?", "4:3", ["16:9", "21:9", "1:1"], "At 16:9 that works out to about 106 degrees."),
    ("What's a 'flick' in aiming?", "A fast snap onto a target", ["Holding aim on a moving target", "Pre-aiming a corner", "Spraying at a wall"], "Sens Lab's flick test measures these."),
    ("What's 'tracking' in aiming?", "Keeping your crosshair on a moving target", ["Following a teammate", "Watching the minimap", "Counting enemy money"], "Sens Lab's tracking test uses a strafing enemy."),
    ("What's 'crosshair placement'?", "Keeping your crosshair where enemies will appear", ["Picking a crosshair colour", "Centring the crosshair on screen", "Hiding the crosshair"], "Good placement means smaller flicks."),
    ("Lower sensitivity usually helps with...", "Precision on small targets", ["Turning around faster", "Higher frame rates", "Less input lag"], "Higher sens helps speed; lower sens helps precision. Your best is in between."),
    ("Why does Sens Lab hide the sensitivity during tests?", "So habit doesn't bias the result", ["To save memory", "Because games hide it", "To make it harder"], "Blind rounds measure how you really aim at each sens."),
    ("If you double your DPI, keeping the same feel needs your sens to be...", "Halved", ["Doubled", "Unchanged", "Squared"], "eDPI stays the same."),
    ("What's 'input lag'?", "Delay between your input and the screen", ["Packet loss", "Mouse weight", "Low DPI"], "High frame rates and fast displays reduce it."),
    ("Which usually has more effect on aim consistency?", "Keeping the same sens for weeks", ["Changing sens every day", "Buying a new mouse monthly", "Turning on acceleration"], "Muscle memory needs a stable sens."),
    ("What's an 'ADAD' strafe?", "Rapid left-right direction changes", ["Two jumps in a row", "A crouch spam", "Aim-down-sights twice"], "It makes you harder to track."),
    ("A sens with 25 cm/360 is usually called...", "Fast", ["Very slow", "Slow", "Medium"], "Under 30 cm/360 is generally fast."),
    ("Which mouse spec most directly affects how far you move for a turn?", "DPI", ["Click latency", "Weight", "Cable length"], "Together with in-game sens, DPI sets cm/360."),
]


def trivia_question(rng=random):
    q, right, wrong, why = rng.choice(TRIVIA)
    options = [right] + list(wrong); rng.shuffle(options)
    return {"q": q, "options": options, "answer": options.index(right), "why": why}


# ------------------------------------------------------------------ fun text
EIGHTBALL = [
    "Yes, and you'll hit it first try.", "It is certain.", "Without a doubt.", "Signs point to yes.", "Most likely.",
    "Ask again after warm-up.", "Reply hazy, check your ping.", "Cannot predict now, the server is lagging.", "Better not tell you now.",
    "Don't count on it.", "My sources say no.", "Outlook not so good.", "Very doubtful. Even with aim assist.",
]
ROASTS = [
    "{name}'s crosshair has more frequent flyer miles than a pilot.",
    "{name} flicks so far past the target they end up in the next map.",
    "{name}'s tracking is technically following the enemy. Three seconds later.",
    "{name} turned off mouse acceleration, but their aim found another way to accelerate wrong.",
    "{name}'s cm/360 is measured in kilometres.",
    "The enemy team asked for {name}'s sens. To make their own aim look good.",
    "{name}'s best clip is the one where the enemy disconnected.",
    "{name} doesn't miss shots. The shots just choose freedom.",
    "{name}'s crosshair placement is perfect for shooting the floor.",
    "{name} pre-aims every corner except the one the enemy is in.",
    "{name} hit a 300 ms reaction time once. The enemy was AFK too.",
    "Sens Lab tried to find {name}'s best sens. It's still loading.",
]
HYPES = [
    "{name} is built different. Crosshair on heads before they even peek.",
    "{name}'s flicks are so clean they come with a warranty.",
    "{name} doesn't track targets. Targets track {name}, and lose.",
    "Opponents check {name}'s profile and queue dodge.",
    "{name}'s aim is so locked in that Sens Lab asked them for tips.",
    "{name} has the reflexes of a cat that drinks energy drinks.",
    "If clutches were currency, {name} would be a billionaire.",
    "{name} hits shots that physics hasn't approved yet.",
]
EXCUSES = [
    "My mousepad was cold.", "I was lagging, check the graph.", "The sun was in my eyes. Indoors.", "My cat walked on my keyboard.",
    "I was testing a new sens. Blind. Like Sens Lab told me.", "My monitor only shows every other frame of enemies.",
    "I was holding an angle nobody else knew about.", "My headset told me they were on the other side.",
    "I aimed exactly where the hitbox should have been.", "I was saving my good aim for ranked.",
    "My chair is too comfortable to tryhard.", "The enemy had a gaming chair.",
]
DRILLS = [
    ("Gridshot-style flicks", "Hit 3 targets as fast as you can, ignoring perfect accuracy for now."),
    ("Micro-adjustments", "Small, close targets. Click only when you're dead on."),
    ("Wide flicks", "Targets 60-90 degrees apart. Snap, stop, click."),
    ("Smooth tracking", "Follow a slow strafing target. Keep the crosshair glued to the chest."),
    ("Reactive tracking", "Follow an ADAD strafe. Don't predict, react."),
    ("Crosshair placement walk", "Walk a map and keep your crosshair at head height on every corner."),
    ("Counter-strafe taps", "Strafe, counter-strafe, tap a head. Repeat on both sides."),
    ("Target switching", "Kill a target, snap to the next one immediately. No pauses."),
    ("Precision bursts", "Short bursts at a far target. Reset fully between bursts."),
    ("Sens Lab practice round", "60 seconds of Sens Lab's flick or tracking practice at your tested sens."),
]
CROSSHAIR_COLORS = ["White", "Green", "Cyan", "Yellow", "Pink", "Red", "Purple", "Orange"]


def warmup(minutes, rng=random):
    minutes = max(5, min(60, int(minutes)))
    n = 4 if minutes <= 10 else 5 if minutes <= 20 else 6
    picks = rng.sample(DRILLS, n)
    base = minutes / n
    times = [max(1, round(base)) for _ in picks]
    times[-1] += minutes - sum(times)
    return [(name, desc, t) for (name, desc), t in zip(picks, times)]


def random_crosshair(rng=random):
    style = rng.choice(["Dot", "Classic", "Plus", "T-shape"])
    c = {"Style": style, "Colour": rng.choice(CROSSHAIR_COLORS),
         "Outline": rng.choice(["Off", "On, 1px", "On, 2px"]),
         "Center dot": "On" if style == "Dot" else rng.choice(["On", "Off"])}
    if style != "Dot":
        c["Line length"] = rng.randint(2, 7); c["Line thickness"] = rng.randint(1, 3); c["Gap"] = rng.randint(0, 4)
    c["Vibe"] = rng.choice(["Tournament clean", "Menace energy", "Tiny but deadly", "Comfort pick", "Main character", "Sniper-brain"])
    return c


def clutch(enemies, rng=random):
    enemies = max(1, min(5, int(enemies)))
    chance = [0.62, 0.38, 0.2, 0.09, 0.03][enemies - 1]
    won = rng.random() < chance
    kills = enemies if won else rng.randint(0, enemies - 1)
    beats = []
    for i in range(kills):
        beats.append(rng.choice(["one-taps", "flicks onto", "out-peeks", "spray-transfers into", "jiggle-peeks and drops", "no-scopes"]) + f" enemy #{i + 1}")
    return won, kills, chance, beats


RPS = {"rock": "scissors", "paper": "rock", "scissors": "paper"}


def rps(player, rng=random):
    bot = rng.choice(list(RPS))
    if player == bot: return bot, "draw"
    return bot, "win" if RPS[player] == bot else "lose"
