"""Sensitivity tools and Sens Lab info."""
import discord
from discord import app_commands
from discord.ext import commands

import core, ui

GAME_CHOICES = [app_commands.Choice(name=name, value=key) for key, (name, _) in core.GAMES.items()]
TARGET, ARROW, PLUS = "\U0001F3AF", "\u27A1\uFE0F", "\u2795"

FAQ = {
    "safe": ("Is Sens Lab safe next to Vanguard or VAC?", "Sens Lab is a separate program. It doesn't read, change or inject into any game. Close it before you queue, like any other app."),
    "settings": ("Does it change my game settings?", "No. It gives you a number, and you type it into the game yourself."),
    "blind": ("Why are the test rounds blind?", "If you know the sens, you aim the way you expect it to feel. Hiding it measures how you actually perform."),
    "length": ("How long does a test take?", "Quick is about 2.5 minutes, Standard about 5 and Precise about 7. Precise gives the tightest range."),
    "accuracy": ("How accurate is the result?", "Every result has an 80% range and a confidence score. If confidence is low, run Precise, or retest around the new value on another day."),
    "smartscreen": ("Why does Windows warn me about the installer?", "It isn't code-signed yet. Click **More info**, then **Run anyway**."),
    "change": ("My new sens feels weird. Is that normal?", "A change of more than about 20% can feel wrong for a few sessions even when it's right. Use Sens Lab's practice modes before you judge it."),
    "mac": ("Does it work on Mac or Linux?", "There's no installer for them yet, but the source code builds on both. Instructions are in the README."),
}
FAQ_CHOICES = [app_commands.Choice(name=q[:100], value=k) for k, (q, _) in FAQ.items()]


def profile_line(p):
    name = core.GAMES[p["game"]][0]
    cm = core.cm360(p["sens"], p["dpi"], p["game"])
    return f"**{name}** {core.fmt_sens(p['sens'])} at {p['dpi']} DPI  ·  eDPI {p['sens'] * p['dpi']:.0f}  ·  {cm:.1f} cm/360 ({core.sens_style(cm)})"


class Sens(commands.Cog):
    sens = app_commands.Group(name="sens", description="Sensitivity tools: convert, cm/360, eDPI and saved profiles")

    def __init__(self, bot):
        self.bot = bot

    @sens.command(name="convert", description="Convert a sensitivity from one game to another")
    @app_commands.describe(value="Your sensitivity", from_game="The game it's from", to_game="The game to convert it to")
    @app_commands.choices(from_game=GAME_CHOICES, to_game=GAME_CHOICES)
    async def convert(self, interaction: discord.Interaction, value: app_commands.Range[float, 0.001, 1000.0],
                      from_game: app_commands.Choice[str], to_game: app_commands.Choice[str]):
        out = core.convert(value, from_game.value, to_game.value)
        e = ui.embed(f"{from_game.name} {core.fmt_sens(value)}  →  {to_game.name} {core.fmt_sens(out)}",
                     "Same turn for the same hand movement, at the same DPI.")
        others = [f"{core.GAMES[k][0]}: **{core.fmt_sens(core.convert(value, from_game.value, k))}**" for k in core.GAMES if k != from_game.value]
        e.add_field(name="In every game", value="\n".join(others), inline=False)
        e.set_footer(text="Field of view changes how a sens feels, so give it a session or two.")
        await interaction.response.send_message(embed=e)

    @sens.command(name="cm360", description="How far you move your mouse for a full 360 turn")
    @app_commands.describe(value="Your in-game sensitivity", dpi="Your mouse DPI", game="The game")
    @app_commands.choices(game=GAME_CHOICES)
    async def cm360(self, interaction: discord.Interaction, value: app_commands.Range[float, 0.001, 1000.0],
                    dpi: app_commands.Range[int, 50, 64000], game: app_commands.Choice[str]):
        cm = core.cm360(value, dpi, game.value)
        e = ui.embed(f"{cm:.1f} cm per 360°", f"{game.name} sens {core.fmt_sens(value)} at {dpi} DPI is **{core.sens_style(cm)}**.", ui.TEAL)
        e.add_field(name="Inches per 360", value=f"{cm / 2.54:.1f} in")
        e.add_field(name="eDPI", value=f"{value * dpi:.0f}")
        e.add_field(name="180° turn", value=f"{cm / 2:.1f} cm")
        await interaction.response.send_message(embed=e)

    @sens.command(name="target", description="Find the sens that gives you a chosen cm/360")
    @app_commands.describe(cm="The cm/360 you want", dpi="Your mouse DPI", game="The game")
    @app_commands.choices(game=GAME_CHOICES)
    async def target(self, interaction: discord.Interaction, cm: app_commands.Range[float, 5.0, 200.0],
                     dpi: app_commands.Range[int, 50, 64000], game: app_commands.Choice[str]):
        s = core.sens_for_cm360(cm, dpi, game.value)
        await interaction.response.send_message(embed=ui.embed(f"{game.name} sens {core.fmt_sens(s)}",
                                                               f"That's {cm:g} cm/360 at {dpi} DPI (eDPI {s * dpi:.0f}).", ui.TEAL))

    @sens.command(name="edpi", description="Work out your eDPI (sens times DPI)")
    @app_commands.describe(value="Your in-game sensitivity", dpi="Your mouse DPI")
    async def edpi(self, interaction: discord.Interaction, value: app_commands.Range[float, 0.001, 1000.0], dpi: app_commands.Range[int, 50, 64000]):
        await interaction.response.send_message(embed=ui.embed(f"eDPI {value * dpi:.0f}",
                                                               "eDPI only compares players within the same game. Use /sens cm360 to compare across games.", ui.TEAL))

    @sens.command(name="set", description="Save your sensitivity to your server profile")
    @app_commands.describe(game="The game", value="Your sensitivity", dpi="Your mouse DPI")
    @app_commands.choices(game=GAME_CHOICES)
    async def set_(self, interaction: discord.Interaction, game: app_commands.Choice[str],
                   value: app_commands.Range[float, 0.001, 1000.0], dpi: app_commands.Range[int, 50, 64000]):
        u = self.bot.store.user(interaction.guild_id, interaction.user.id)
        u["sens"] = {"game": game.value, "sens": value, "dpi": dpi}; self.bot.store.save()
        await interaction.response.send_message(embed=ui.embed("Saved", profile_line(u["sens"]), ui.TEAL), ephemeral=True)

    @sens.command(name="show", description="Show someone's saved sensitivity")
    @app_commands.describe(member="Whose sens to show (you, if left empty)")
    async def show(self, interaction: discord.Interaction, member: discord.Member = None):
        member = member or interaction.user
        p = self.bot.store.user(interaction.guild_id, member.id).get("sens")
        if not p:
            who = "You haven't" if member == interaction.user else f"{member.display_name} hasn't"
            return await interaction.response.send_message(f"{who} saved a sens yet. Use /sens set.", ephemeral=True)
        e = ui.embed(f"{member.display_name}'s sens", profile_line(p))
        e.set_thumbnail(url=member.display_avatar.url)
        await interaction.response.send_message(embed=e)

    @sens.command(name="compare", description="Compare your saved sens with someone else's")
    @app_commands.describe(member="Who to compare with")
    async def compare(self, interaction: discord.Interaction, member: discord.Member):
        a = self.bot.store.user(interaction.guild_id, interaction.user.id).get("sens")
        b = self.bot.store.user(interaction.guild_id, member.id).get("sens")
        if not a or not b:
            return await interaction.response.send_message("Both of you need a saved sens first (/sens set).", ephemeral=True)
        ca, cb = core.cm360(a["sens"], a["dpi"], a["game"]), core.cm360(b["sens"], b["dpi"], b["game"])
        faster = interaction.user.display_name if ca < cb else member.display_name
        diff = abs(ca - cb) / max(ca, cb) * 100
        e = ui.embed(f"{interaction.user.display_name} vs {member.display_name}",
                     f"{interaction.user.display_name}: {profile_line(a)}\n{member.display_name}: {profile_line(b)}\n\n"
                     + ("Practically identical!" if diff < 3 else f"**{faster}** turns {diff:.0f}% faster per cm of mouse movement."))
        await interaction.response.send_message(embed=e)

    # ---------------------------------------------------------------- Sens Lab info
    @app_commands.command(name="senslab", description="What Sens Lab is and how to get it")
    async def senslab(self, interaction: discord.Interaction):
        g = interaction.guild
        e = ui.embed(f"{ui.emo(g, 'zerodrift')} Sens Lab".strip(),
                     "The aim trainer that finds the Valorant or CS2 sens you actually aim best with.\n\n"
                     f"{ui.emo(g, 'zd_target', TARGET)} **Blind flick test**: targets at random angles, every round at a hidden sens.\n"
                     f"{ui.emo(g, 'zd_flick', '➡️')} **Tracking test**: follow a strafing enemy at three speeds.\n"
                     f"{ui.emo(g, 'zd_crosshair', '➕')} **The model**: fits a curve to both and gives you one number with an 80% range.")
        self._links(e)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="download", description="Get the Sens Lab download links")
    async def download(self, interaction: discord.Interaction):
        e = ui.embed("Download Sens Lab", "Windows 10 or 11, 64-bit. The installer isn't code-signed yet, so Windows may warn you: click **More info**, then **Run anyway**.")
        self._links(e)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="howto", description="How a Sens Lab test works, step by step")
    async def howto(self, interaction: discord.Interaction):
        e = ui.embed("How a Sens Lab test works", color=ui.BONE)
        e.add_field(name="1. Enter your setup", value="Pick Valorant or CS2, then type your current sens and mouse DPI.", inline=False)
        e.add_field(name="2. Play the rounds", value="A warm-up, then 5 blind stages from 0.6x to 1.67x your sens, plus 3 refine stages near your best.", inline=False)
        e.add_field(name="3. Get your sens", value="Your best sens with an 80% range, eDPI, cm/360 and the other game's equivalent.", inline=False)
        e.add_field(name="Tip", value="Keep your grip, posture and mousepad position the same for the whole test.", inline=False)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="faq", description="Answers to common Sens Lab questions")
    @app_commands.describe(topic="The question")
    @app_commands.choices(topic=FAQ_CHOICES)
    async def faq(self, interaction: discord.Interaction, topic: app_commands.Choice[str]):
        q, a = FAQ[topic.value]
        await interaction.response.send_message(embed=ui.embed(q, a, ui.TEAL))

    def _links(self, e):
        lines = []
        for key, label in (("download", "Windows installer"), ("website", "Website"), ("github", "Source code")):
            url = self.bot.link(key)
            if url and "YOUR-" not in url: lines.append(f"[{label}]({url})")
        e.add_field(name="Links", value="  ·  ".join(lines) if lines else "Links are coming soon.", inline=False)


async def setup(bot):
    await bot.add_cog(Sens(bot))
