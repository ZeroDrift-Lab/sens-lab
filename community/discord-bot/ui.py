"""Shared look for the bot's messages: brand colours, embeds and server emojis."""
import discord

RED, BONE, TEAL, YELLOW, SLATE = 0xFF4655, 0xECE8E1, 0x3FD6C4, 0xFFD64A, 0x0F1923


def embed(title=None, description=None, color=RED, footer=None):
    e = discord.Embed(title=title, description=description, color=color)
    if footer: e.set_footer(text=footer)
    return e


def emo(guild, name, fallback=""):
    """A Zero Drift custom emoji from this server (uploaded by the server builder), or a fallback."""
    if guild is not None:
        e = discord.utils.get(guild.emojis, name=name)
        if e is not None: return str(e)
    return fallback


def mention_list(rows, fmt):
    """Numbered leaderboard lines; mentions inside embeds don't ping anyone."""
    medals = ["\U0001F947", "\U0001F948", "\U0001F949"]
    return "\n".join(f"{medals[i] if i < 3 else f'`{i + 1:>2}`'} <@{uid}>  {fmt(v)}" for i, (uid, v) in enumerate(rows))
