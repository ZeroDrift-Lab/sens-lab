"""Fun commands: 8ball, coinflip, dice, rock paper scissors, roasts, hype, excuses, crosshairs, warm-ups, clutches."""
import random

import discord
from discord import app_commands
from discord.ext import commands

import core, ui

RPS_EMOJI = {"rock": "\U0001FAA8", "paper": "\U0001F4C4", "scissors": "✂️"}


class Fun(commands.Cog):
    def __init__(self, bot):
        self.bot = bot

    @app_commands.command(name="8ball", description="Ask the magic 8-ball a yes-or-no question")
    @app_commands.describe(question="Your question")
    async def eightball(self, interaction: discord.Interaction, question: app_commands.Range[str, 1, 200]):
        e = ui.embed(None, f"**{interaction.user.display_name} asks:** {question}\n\U0001F3B1 {random.choice(core.EIGHTBALL)}", ui.SLATE)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="coinflip", description="Flip a coin")
    async def coinflip(self, interaction: discord.Interaction):
        side = random.choice(["Heads", "Tails"])
        await interaction.response.send_message(embed=ui.embed(f"\U0001FA99 {side}!", color=ui.YELLOW))

    @app_commands.command(name="roll", description="Roll dice")
    @app_commands.describe(sides="Sides on each die (default 6)", count="How many dice (default 1)")
    async def roll(self, interaction: discord.Interaction, sides: app_commands.Range[int, 2, 1000] = 6, count: app_commands.Range[int, 1, 20] = 1):
        rolls = [random.randint(1, sides) for _ in range(count)]
        desc = f"**{rolls[0]}**" if count == 1 else f"{' + '.join(map(str, rolls))} = **{sum(rolls)}**"
        await interaction.response.send_message(embed=ui.embed(f"\U0001F3B2 {count}d{sides}", desc, ui.BONE))

    @app_commands.command(name="rps", description="Rock, paper, scissors against the bot")
    @app_commands.describe(choice="Your pick")
    @app_commands.choices(choice=[app_commands.Choice(name=k.title(), value=k) for k in core.RPS])
    async def rps(self, interaction: discord.Interaction, choice: app_commands.Choice[str]):
        bot_pick, result = core.rps(choice.value)
        title = {"win": "You win!", "lose": "You lose!", "draw": "Draw!"}[result]
        e = ui.embed(title, f"You: {RPS_EMOJI[choice.value]} {choice.name}\nMe: {RPS_EMOJI[bot_pick]} {bot_pick.title()}",
                     {"win": ui.TEAL, "lose": ui.RED, "draw": ui.BONE}[result])
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="roast", description="Roast someone's aim (all in good fun)")
    @app_commands.describe(member="Who to roast (you, if left empty)")
    async def roast(self, interaction: discord.Interaction, member: discord.Member = None):
        member = member or interaction.user
        line = random.choice(core.ROASTS).format(name=f"**{member.display_name}**")
        await interaction.response.send_message(embed=ui.embed(None, f"\U0001F525 {line}"))

    @app_commands.command(name="hype", description="Hype someone up")
    @app_commands.describe(member="Who to hype (you, if left empty)")
    async def hype(self, interaction: discord.Interaction, member: discord.Member = None):
        member = member or interaction.user
        line = random.choice(core.HYPES).format(name=f"**{member.display_name}**")
        await interaction.response.send_message(embed=ui.embed(None, f"{ui.emo(interaction.guild, 'zd_gg', chr(0x1F525))} {line}", ui.TEAL))

    @app_commands.command(name="excuse", description="Get an excuse for that last round")
    async def excuse(self, interaction: discord.Interaction):
        await interaction.response.send_message(embed=ui.embed(None, f"\U0001F937 *\"{random.choice(core.EXCUSES)}\"*", ui.BONE))

    @app_commands.command(name="crosshair", description="Roll a random crosshair to try")
    async def crosshair(self, interaction: discord.Interaction):
        c = core.random_crosshair()
        vibe = c.pop("Vibe")
        e = ui.embed(f"{ui.emo(interaction.guild, 'zd_crosshair', chr(0x2795))} Your new crosshair".strip(), f"Vibe: **{vibe}**", ui.BONE)
        for k, v in c.items(): e.add_field(name=k, value=str(v))
        e.set_footer(text="Set these in your game's crosshair settings.")
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="warmup", description="Get a random aim warm-up routine")
    @app_commands.describe(minutes="How long you have (5 to 60 minutes)")
    async def warmup(self, interaction: discord.Interaction, minutes: app_commands.Range[int, 5, 60] = 15):
        plan = core.warmup(minutes)
        e = ui.embed(f"{minutes}-minute warm-up", color=ui.TEAL)
        for i, (name, desc, t) in enumerate(plan, 1):
            e.add_field(name=f"{i}. {name}  ·  {t} min", value=desc, inline=False)
        await interaction.response.send_message(embed=e)

    @app_commands.command(name="clutch", description="Simulate a 1vX clutch")
    @app_commands.describe(enemies="How many enemies are left (1 to 5)")
    async def clutch(self, interaction: discord.Interaction, enemies: app_commands.Range[int, 1, 5] = 3):
        won, kills, chance, beats = core.clutch(enemies)
        name = interaction.user.display_name
        story = "\n".join(f"• {name} {b}" for b in beats) or f"• {name} peeks... and gets traded instantly."
        title = f"1v{enemies} {'CLUTCHED' if won else 'lost'}!"
        e = ui.embed(title, f"{story}\n\n{'The crowd goes wild.' if won else f'{kills} of {enemies} down. So close.'}",
                     ui.TEAL if won else ui.RED, footer=f"Odds of a 1v{enemies}: about {chance * 100:.0f}%")
        await interaction.response.send_message(embed=e)


async def setup(bot):
    await bot.add_cog(Fun(bot))
