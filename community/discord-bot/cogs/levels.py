"""Chat levels: XP for talking (once a minute), level-up messages and /rank."""
import time

import discord
from discord import app_commands
from discord.ext import commands

import core, ui


class Levels(commands.Cog):
    def __init__(self, bot):
        self.bot = bot
        cfg = bot.config.get("levels", {})
        self.enabled = cfg.get("enabled", True)
        self.announce = cfg.get("announce", True)
        self.cooldown = cfg.get("cooldown_seconds", 60)
        self.unsaved = 0

    @commands.Cog.listener()
    async def on_message(self, message: discord.Message):
        if not self.enabled or message.author.bot or message.guild is None:
            return
        u = self.bot.store.user(message.guild.id, message.author.id)
        level = core.award_xp(u, time.time(), self.cooldown)
        self.unsaved += 1
        if level or self.unsaved >= 10:
            self.bot.store.save(); self.unsaved = 0
        if level and self.announce:
            gg = ui.emo(message.guild, "zd_gg", "\U0001F389")
            try:
                await message.channel.send(f"{gg} GG **{message.author.display_name}**, you reached **level {level}**!",
                                           allowed_mentions=discord.AllowedMentions.none())
            except discord.HTTPException:
                pass

    def cog_unload(self):
        self.bot.store.save()

    @app_commands.command(name="rank", description="Show your chat level and XP")
    @app_commands.describe(member="Whose rank to show (you, if left empty)")
    async def rank(self, interaction: discord.Interaction, member: discord.Member = None):
        member = member or interaction.user
        u = self.bot.store.user(interaction.guild_id, member.id)
        level, into, need = core.level_from_xp(u.get("xp", 0))
        ranking = [uid for uid, _ in self.bot.store.top(interaction.guild_id, "xp", 10_000)]
        place = ranking.index(str(member.id)) + 1 if str(member.id) in ranking else None
        e = ui.embed(f"{member.display_name}  ·  level {level}",
                     f"`{core.progress_bar(into, need)}`  {into} / {need} XP\n" + (f"Rank **#{place}** in this server" if place else "No XP yet. Start chatting!"), ui.TEAL)
        e.set_thumbnail(url=member.display_avatar.url)
        if u.get("reaction_best"): e.add_field(name="Best reaction", value=f"{u['reaction_best']:.0f} ms")
        if u.get("trivia"): e.add_field(name="Trivia", value=f"{u['trivia']} pts")
        if u.get("duels_won") or u.get("duels_lost"): e.add_field(name="Duels", value=f"{u.get('duels_won', 0)} won, {u.get('duels_lost', 0)} lost")
        await interaction.response.send_message(embed=e)


async def setup(bot):
    await bot.add_cog(Levels(bot))
