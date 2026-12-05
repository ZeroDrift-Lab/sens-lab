# Zero Drift bot

A Discord bot for the Zero Drift server: 34 slash commands for sens maths, Sens Lab info,
reaction games, trivia, chat levels and fun.

## Commands
| Category | Commands |
| --- | --- |
| Sens tools | `/sens convert` · `/sens cm360` · `/sens target` · `/sens edpi` · `/sens set` · `/sens show` · `/sens compare` |
| Sens Lab | `/senslab` · `/download` · `/howto` · `/faq` |
| Games | `/flick` reaction test · `/duel` 1v1 reaction duel · `/trivia` (25 questions) · `/leaderboard` · `/rank` |
| Fun | `/8ball` · `/coinflip` · `/roll` · `/rps` · `/roast` · `/hype` · `/excuse` · `/crosshair` · `/warmup` · `/clutch` |
| Utility | `/poll` · `/remind` · `/serverinfo` · `/userinfo` · `/avatar` · `/ping` · `/about` · `/help` |

Sens conversions cover Valorant, CS2, Apex Legends and Overwatch 2. Members earn XP for
chatting (once a minute) and the bot congratulates level-ups. Scores and saved sens live in `data.json`.
It uses the Zero Drift custom emojis when the server has them.

## Run it (Windows)
1. Use the same bot you added for the server builder. Re-invite it once with this link so it
   can add slash commands (it keeps everything else):
   https://discord.com/oauth2/authorize?client_id=1578457635798122626&scope=bot+applications.commands&permissions=8
2. Put the bot token in a file called `token.txt` in this folder. If you reset the token after
   building the server, use the new one.
3. Double-click **start.bat**. The first run installs discord.py, then shows
   `34 slash commands ready`. Type `/` in Discord to see them.

The bot only runs while this window is open. To keep it online all the time, run it on an
always-on PC or a small cloud server.

## Settings
Edit `config.json`: your website, download and GitHub links, the bot's status text, and
whether level-up messages are posted.

## Developing
`python tests/test_core.py` tests the sens maths, levels, trivia bank and storage.
Each command group lives in `cogs/`.
