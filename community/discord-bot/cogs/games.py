"""Mini-games: reaction flick test, 1v1 reaction duels, trivia, and leaderboards."""
import asyncio, random, time

import discord
from discord import app_commands
from discord.ext import commands

import core, ui

TARGET = "\U0001F3AF"


class FlickView(discord.ui.View):
    """One button that turns red after a random wait. Measures the time to click it."""

    def __init__(self, players, timeout=20):
        super().__init__(timeout=timeout)
        self.players = {p.id for p in players}
        self.t0 = None; self.winner = None; self.ms = None
        self.done = asyncio.Event()
        self.button = discord.ui.Button(label="Wait for it...", style=discord.ButtonStyle.secondary, disabled=True)
        self.button.callback = self.clicked
        self.add_item(self.button)

    def arm(self):
        self.button.disabled = False; self.button.label = "FLICK!"; self.button.emoji = TARGET
        self.button.style = discord.ButtonStyle.danger

    async def clicked(self, interaction: discord.Interaction):
        if interaction.user.id not in self.players:
            return await interaction.response.send_message("This one isn't yours. Start your own with /flick.", ephemeral=True)
        if self.t0 is None or self.winner is not None:
            return await interaction.response.defer()
        self.ms = (time.perf_counter() - self.t0) * 1000
        self.winner = interaction.user
        self.button.disabled = True; self.button.label = f"{self.ms:.0f} ms"; self.button.style = discord.ButtonStyle.success
        await interaction.response.edit_message(view=self)
        self.done.set(); self.stop()

    async def run(self, interaction, wait_range=(1.5, 4.5)):
        await asyncio.sleep(random.uniform(*wait_range))
        self.arm()
        await interaction.edit_original_response(view=self)
        self.t0 = time.perf_counter()
        try:
            await asyncio.wait_for(self.done.wait(), timeout=8)
        except asyncio.TimeoutError:
            self.button.disabled = True; self.button.label = "Too slow"; self.button.style = discord.ButtonStyle.secondary
            self.stop()
        return self.winner


class AcceptView(discord.ui.View):
    def __init__(self, opponent):
        super().__init__(timeout=45)
        self.opponent = opponent; self.accepted = None

    async def interaction_check(self, interaction: discord.Interaction):
        if interaction.user.id != self.opponent.id:
            await interaction.response.send_message("Only the challenged player can answer.", ephemeral=True)
            return False
        return True

    @discord.ui.button(label="Accept", style=discord.ButtonStyle.success, emoji="⚔️")
    async def accept(self, interaction: discord.Interaction, button: discord.ui.Button):
        self.accepted = True; await interaction.response.defer(); self.stop()

    @discord.ui.button(label="Decline", style=discord.ButtonStyle.secondary)
    async def decline(self, interaction: discord.Interaction, button: discord.ui.Button):
        self.accepted = False; await interaction.response.defer(); self.stop()


class TriviaView(discord.ui.View):
    LETTERS = "ABCD"

    def __init__(self, cog, q):
        super().__init__(timeout=25)
        self.cog, self.q = cog, q
        self.tried = set(); self.winner = None; self.message = None
        for i, opt in enumerate(q["options"]):
            b = discord.ui.Button(label=f"{self.LETTERS[i]}: {opt}"[:80], style=discord.ButtonStyle.primary, row=i // 2)
            b.callback = self._make_cb(i)
            self.add_item(b)

    def _make_cb(self, i):
        async def cb(interaction: discord.Interaction):
            if self.winner is not None:
                return await interaction.response.defer()
            if interaction.user.id in self.tried:
                return await interaction.response.send_message("You already answered this one.", ephemeral=True)
            self.tried.add(interaction.user.id)
            if i != self.q["answer"]:
                return await interaction.response.send_message("Nope! You're out for this question.", ephemeral=True)
            self.winner = interaction.user
            u = self.cog.bot.store.user(interaction.guild_id, interaction.user.id)
            u["trivia"] = u.get("trivia", 0) + 10; self.cog.bot.store.save()
            await interaction.response.edit_message(embed=self.result_embed(interaction.guild), view=self.reveal())
            self.stop()
        return cb

    def reveal(self):
        for i, b in enumerate(self.children):
            b.disabled = True
            b.style = discord.ButtonStyle.success if i == self.q["answer"] else discord.ButtonStyle.secondary
        return self

    def result_embed(self, guild):
        right = self.q["options"][self.q["answer"]]
        if self.winner:
            head = f"{ui.emo(guild, 'zd_check', chr(0x2705))} **{self.winner.display_name}** got it! +10 points"
        else:
            head = f"{ui.emo(guild, 'zd_cross', chr(0x274C))} Time's up! Nobody got it."
        return ui.embed("Trivia", f"**{self.q['q']}**\n\n{head}\nAnswer: **{right}**\n*{self.q['why']}*", ui.TEAL if self.winner else ui.RED)

    async def on_timeout(self):
        if self.winner is None and self.message is not None:
            try: await self.message.edit(embed=self.result_embed(self.message.guild), view=self.reveal())
            except discord.HTTPException: pass


BOARDS = {
    "reaction": ("Fastest reactions", "reaction_best", False, lambda v: f"{v:.0f} ms"),
    "trivia": ("Trivia points", "trivia", True, lambda v: f"{v} pts"),
    "duels": ("Duel wins", "duels_won", True, lambda v: f"{v} wins"),
    "xp": ("Most active", "xp", True, lambda v: f"level {core.level_from_xp(v)[0]} · {v} XP"),
}


class Games(commands.Cog):
    def __init__(self, bot):
        self.bot = bot

    @app_commands.command(name="flick", description="Test your reaction time: click the moment the target turns red")
    @app_commands.checks.cooldown(1, 8, key=lambda i: (i.guild_id, i.user.id))
    async def flick(self, interaction: discord.Interaction):
        view = FlickView([interaction.user])
        await interaction.response.send_message(embed=ui.embed("Flick test", f"Get ready, **{interaction.user.display_name}**. Click the button the moment it turns red.", ui.BONE), view=view)
        winner = await view.run(interaction)
        if winner is None:
            return await interaction.edit_original_response(embed=ui.embed("Flick test", "Too slow! The target got away.", ui.SLATE), view=view)
        u = self.bot.store.user(interaction.guild_id, interaction.user.id)
        pb = core.record_reaction(u, view.ms); self.bot.store.save()
        e = ui.embed(f"{view.ms:.0f} ms  ·  {core.reaction_rank(view.ms)}",
                     ("**New personal best!** " if pb else f"Your best: {u['reaction_best']:.0f} ms. ") + f"Attempts: {u['reaction_tries']}",
                     ui.TEAL if pb else ui.RED, footer="Includes Discord's own delay, so compare with friends, not human benchmarks.")
        await interaction.edit_original_response(embed=e, view=view)

    @app_commands.command(name="duel", description="Challenge someone to a 1v1 reaction duel")
    @app_commands.describe(opponent="Who to challenge")
    async def duel(self, interaction: discord.Interaction, opponent: discord.Member):
        if opponent.bot or opponent.id == interaction.user.id:
            return await interaction.response.send_message("Pick a real opponent who isn't you.", ephemeral=True)
        accept = AcceptView(opponent)
        await interaction.response.send_message(
            content=opponent.mention,
            embed=ui.embed("⚔️ Reaction duel", f"**{interaction.user.display_name}** challenges **{opponent.display_name}**. First to click the red target wins."),
            view=accept, allowed_mentions=discord.AllowedMentions(users=[opponent]))
        await accept.wait()
        if not accept.accepted:
            return await interaction.edit_original_response(content=None, embed=ui.embed("Duel off", f"{opponent.display_name} {'declined' if accept.accepted is False else 'didn’t answer'}.", ui.SLATE), view=None)
        view = FlickView([interaction.user, opponent], timeout=20)
        await interaction.edit_original_response(content=None, embed=ui.embed("⚔️ Reaction duel", f"**{interaction.user.display_name}** vs **{opponent.display_name}**. Wait for red...", ui.BONE), view=view)
        winner = await view.run(interaction, (2.0, 5.0))
        if winner is None:
            return await interaction.edit_original_response(embed=ui.embed("Duel", "Neither of you clicked. Both AFK?", ui.SLATE), view=view)
        loser = opponent if winner.id == interaction.user.id else interaction.user
        s = self.bot.store
        s.user(interaction.guild_id, winner.id)["duels_won"] = s.user(interaction.guild_id, winner.id).get("duels_won", 0) + 1
        s.user(interaction.guild_id, loser.id)["duels_lost"] = s.user(interaction.guild_id, loser.id).get("duels_lost", 0) + 1
        s.save()
        await interaction.edit_original_response(embed=ui.embed(f"{winner.display_name} wins in {view.ms:.0f} ms!",
                                                                 f"{ui.emo(interaction.guild, 'zd_gg', chr(0x1F3C6))} GG {loser.display_name}.", ui.TEAL), view=view)

    @app_commands.command(name="trivia", description="Aim and FPS trivia: first correct answer wins 10 points")
    @app_commands.checks.cooldown(1, 20, key=lambda i: i.channel_id)
    async def trivia(self, interaction: discord.Interaction):
        q = core.trivia_question()
        view = TriviaView(self, q)
        await interaction.response.send_message(embed=ui.embed("Trivia", f"**{q['q']}**\n\nEveryone gets one answer. First correct answer wins **10 points**. 25 seconds!", ui.YELLOW), view=view)
        view.message = await interaction.original_response()

    @app_commands.command(name="leaderboard", description="Server leaderboards: reaction, trivia, duels or XP")
    @app_commands.describe(board="Which leaderboard")
    @app_commands.choices(board=[app_commands.Choice(name=v[0], value=k) for k, v in BOARDS.items()])
    async def leaderboard(self, interaction: discord.Interaction, board: app_commands.Choice[str]):
        title, key, high_first, fmt = BOARDS[board.value]
        rows = self.bot.store.top(interaction.guild_id, key, 10, reverse=high_first)
        desc = ui.mention_list(rows, fmt) if rows else "Nobody's on this board yet. Be the first!"
        await interaction.response.send_message(embed=ui.embed(f"\U0001F3C6 {title}", desc, ui.YELLOW))


async def setup(bot):
    await bot.add_cog(Games(bot))
