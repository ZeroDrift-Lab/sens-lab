"""Utility commands: help, ping, about, server and user info, avatars, polls and reminders."""
import asyncio, datetime, time

import discord
from discord import app_commands
from discord.ext import commands

import core, ui

HELP = [
    ("Sens tools", "`/sens convert` · `/sens cm360` · `/sens target` · `/sens edpi` · `/sens set` · `/sens show` · `/sens compare`"),
    ("Sens Lab", "`/senslab` · `/download` · `/howto` · `/faq`"),
    ("Games", "`/flick` reaction test · `/duel` 1v1 reactions · `/trivia` · `/leaderboard` · `/rank`"),
    ("Fun", "`/8ball` · `/coinflip` · `/roll` · `/rps` · `/roast` · `/hype` · `/excuse` · `/crosshair` · `/warmup` · `/clutch`"),
    ("Utility", "`/poll` · `/remind` · `/serverinfo` · `/userinfo` · `/avatar` · `/ping` · `/about`"),
]


class Utility(commands.Cog):
    def __init__(self, bot):
        self.bot = bot
        self.tasks = set()

    @app_commands.command(name="help", description="Everything this bot can do")
    async def help(self, interaction: discord.Interaction):
        e = ui.embed(f"{ui.emo(interaction.guild, 'zerodrift')} Zero Drift bot".strip(), "All commands are slash commands. Type `/` to see them.")
        for name, value in HELP: e.add_field(name=name, value=value, inline=False)
        await interaction.response.send_message(embed=e, ephemeral=True)

    @app_commands.command(name="ping", description="Check the bot's connection speed")
    async def ping(self, interaction: discord.Interaction):
        t = time.perf_counter()
        await interaction.response.send_message(embed=ui.embed("Pong!", f"Gateway: **{self.bot.latency * 1000:.0f} ms**", ui.TEAL))
        rt = (time.perf_counter() - t) * 1000
        await interaction.edit_original_response(embed=ui.embed("Pong!", f"Gateway: **{self.bot.latency * 1000:.0f} ms**\nRound trip: **{rt:.0f} ms**", ui.TEAL))

    @app_commands.command(name="about", description="About the Zero Drift bot")
    async def about(self, interaction: discord.Interaction):
        up = int(time.time() - self.bot.started); h, m = up // 3600, up % 3600 // 60
        n = len(self.bot.tree.get_commands()) + sum(len(c.commands) - 1 for c in self.bot.tree.get_commands() if isinstance(c, app_commands.Group))
        e = ui.embed("Zero Drift bot", "Made by Zero Drift, the makers of Sens Lab.")
        e.add_field(name="Uptime", value=f"{h} h {m} min"); e.add_field(name="Servers", value=str(len(self.bot.guilds))); e.add_field(name="Commands", value=str(n))
        if self.bot.user: e.set_thumbnail(url=self.bot.user.display_avatar.url)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="serverinfo", description="Info about this server")
    @app_commands.guild_only()
    async def serverinfo(self, interaction: discord.Interaction):
        g = interaction.guild
        e = ui.embed(g.name, g.description or None, ui.BONE)
        if g.icon: e.set_thumbnail(url=g.icon.url)
        e.add_field(name="Members", value=str(g.member_count))
        e.add_field(name="Created", value=discord.utils.format_dt(g.created_at, "R"))
        e.add_field(name="Owner", value=f"<@{g.owner_id}>")
        e.add_field(name="Channels", value=f"{len(g.text_channels)} text · {len(g.voice_channels)} voice · {len(g.forums)} forum")
        e.add_field(name="Roles", value=str(len(g.roles) - 1))
        e.add_field(name="Emojis", value=str(len(g.emojis)))
        e.add_field(name="Boosts", value=f"{g.premium_subscription_count or 0} (level {g.premium_tier})")
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="userinfo", description="Info about a member")
    @app_commands.describe(member="Who (you, if left empty)")
    @app_commands.guild_only()
    async def userinfo(self, interaction: discord.Interaction, member: discord.Member = None):
        member = member or interaction.user
        e = ui.embed(member.display_name, f"{member.mention}", member.color.value or ui.BONE)
        e.set_thumbnail(url=member.display_avatar.url)
        e.add_field(name="Joined server", value=discord.utils.format_dt(member.joined_at, "R") if member.joined_at else "?")
        e.add_field(name="Account created", value=discord.utils.format_dt(member.created_at, "R"))
        roles = [r.mention for r in reversed(member.roles) if not r.is_default()]
        e.add_field(name=f"Roles ({len(roles)})", value=" ".join(roles[:15]) or "None", inline=False)
        u = self.bot.store.user(interaction.guild_id, member.id)
        if u.get("sens"):
            p = u["sens"]; e.add_field(name="Saved sens", value=f"{core.GAMES[p['game']][0]} {core.fmt_sens(p['sens'])} @ {p['dpi']} DPI", inline=False)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="avatar", description="Show someone's avatar in full size")
    @app_commands.describe(member="Whose avatar (yours, if left empty)")
    async def avatar(self, interaction: discord.Interaction, member: discord.Member = None):
        member = member or interaction.user
        e = ui.embed(f"{member.display_name}'s avatar", color=ui.BONE)
        e.set_image(url=member.display_avatar.with_size(1024).url)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="poll", description="Start a poll (answers separated by commas)")
    @app_commands.describe(question="The question", answers="2 to 10 answers, separated by commas", hours="How long it runs (1 to 168 hours)")
    async def poll(self, interaction: discord.Interaction, question: app_commands.Range[str, 1, 300], answers: str,
                   hours: app_commands.Range[int, 1, 168] = 24):
        opts = [a.strip() for a in answers.split(",") if a.strip()]
        if not 2 <= len(opts) <= 10:
            return await interaction.response.send_message("A poll needs 2 to 10 answers, separated by commas.", ephemeral=True)
        p = discord.Poll(question=question, duration=datetime.timedelta(hours=hours))
        for a in opts: p.add_answer(text=a[:55])
        await interaction.response.send_message(poll=p)

    @app_commands.command(name="remind", description="Remind you about something in this channel")
    @app_commands.describe(minutes="In how many minutes (1 to 1440)", text="What to remind you about")
    async def remind(self, interaction: discord.Interaction, minutes: app_commands.Range[int, 1, 1440], text: app_commands.Range[str, 1, 300]):
        when = discord.utils.utcnow() + datetime.timedelta(minutes=minutes)
        await interaction.response.send_message(f"⏰ I'll remind you {discord.utils.format_dt(when, 'R')}. (Reminders are lost if the bot restarts.)", ephemeral=True)
        channel, user = interaction.channel, interaction.user

        async def later():
            await asyncio.sleep(minutes * 60)
            try: await channel.send(f"⏰ {user.mention}, reminder: {text}", allowed_mentions=discord.AllowedMentions(users=[user]))
            except discord.HTTPException: pass
        task = asyncio.create_task(later()); self.tasks.add(task); task.add_done_callback(self.tasks.discard)


async def setup(bot):
    await bot.add_cog(Utility(bot))
