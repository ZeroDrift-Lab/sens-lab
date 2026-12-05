"""Zero Drift Discord bot: fun and informational slash commands for the Sens Lab community.

Run with start.bat (Windows) or:  python bot.py
The token comes from token.txt next to this file, or the DISCORD_TOKEN environment variable.
"""
import json, logging, os, sys, time

try:
    import discord
    from discord import app_commands
    from discord.ext import commands
except ImportError:
    sys.exit("discord.py isn't installed. Run:  py -m pip install -r requirements.txt")

from core import Store
import ui

HERE = os.path.dirname(os.path.abspath(__file__))
COGS = ("cogs.sens", "cogs.fun", "cogs.games", "cogs.levels", "cogs.utility")


def load_config():
    with open(os.path.join(HERE, "config.json"), encoding="utf-8") as f:
        return json.load(f)


def load_token():
    token = os.environ.get("DISCORD_TOKEN", "").strip()
    path = os.path.join(HERE, "token.txt")
    if not token and os.path.exists(path):
        with open(path, encoding="utf-8-sig") as f: token = f.read().strip()
    token = token.strip('"').strip("'")
    if token.lower().startswith("bot "): token = token[4:].strip()
    if not token:
        sys.exit("No token found. Put your bot token in a file called token.txt next to bot.py, then run again.")
    return token


class ZeroDriftBot(commands.Bot):
    def __init__(self, config):
        # Only non-privileged intents: nothing to switch on in the Developer Portal.
        super().__init__(command_prefix=commands.when_mentioned, intents=discord.Intents.default(), help_command=None)
        self.config = config
        self.store = Store(os.path.join(HERE, "data.json"))
        self.started = time.time()
        self._synced = set()

    async def setup_hook(self):
        for ext in COGS:
            await self.load_extension(ext)
        self.tree.error(self.on_tree_error)

    async def sync_guild(self, guild):
        # Guild-scoped commands show up instantly, unlike global ones.
        self.tree.copy_global_to(guild=guild)
        return await self.tree.sync(guild=guild)

    async def on_ready(self):
        print(f"Logged in as {self.user} in {len(self.guilds)} server(s).")
        for g in self.guilds:
            if g.id in self._synced: continue
            try:
                cmds = await self.sync_guild(g); self._synced.add(g.id)
                print(f"  {len(cmds)} slash commands ready in {g.name}")
            except discord.Forbidden:
                print(f"  Can't add slash commands to {g.name}. Re-invite the bot with this link (it keeps everything):\n"
                      f"  https://discord.com/oauth2/authorize?client_id={self.application_id}&scope=bot+applications.commands&permissions=8")
        await self.change_presence(activity=discord.Game(name=self.config.get("status", "Sens Lab | /help")))
        print("Bot is running. Keep this window open. Press Ctrl+C to stop.")

    async def on_guild_join(self, guild):
        try: await self.sync_guild(guild); self._synced.add(guild.id)
        except discord.HTTPException: pass

    async def on_tree_error(self, interaction, error):
        if isinstance(error, app_commands.CommandOnCooldown):
            msg = f"Slow down! Try again in {error.retry_after:.0f}s."
        elif isinstance(error, app_commands.MissingPermissions):
            msg = "You don't have permission to do that."
        else:
            msg = "Something went wrong with that command."
            logging.exception("command error", exc_info=error)
        try:
            if interaction.response.is_done(): await interaction.followup.send(msg, ephemeral=True)
            else: await interaction.response.send_message(msg, ephemeral=True)
        except discord.HTTPException:
            pass

    def link(self, key):
        return self.config.get("links", {}).get(key, "")


def main():
    os.chdir(HERE)
    if HERE not in sys.path: sys.path.insert(0, HERE)
    bot = ZeroDriftBot(load_config())
    try:
        bot.run(load_token(), log_level=logging.WARNING)
    except discord.LoginFailure:
        sys.exit("Discord rejected the token. Copy a fresh one from the Developer Portal (Bot -> Reset Token) into token.txt.")


if __name__ == "__main__":
    main()
