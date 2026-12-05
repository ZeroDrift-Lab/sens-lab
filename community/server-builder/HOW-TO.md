# Build the Zero Drift Discord server

Discord can't import a server from a file, so this folder builds it for you with a bot.
It takes about 10 minutes, and most of that is creating the bot.

**What gets built:** 10 custom emojis, 7 roles, 6 categories and 22 channels with
symbol names (like `📜┃rules`), all permissions, the rules and info posts, 4 AutoMod
rules, Onboarding questions, and a permanent invite link.

## 1. Install Python (once)
Open Terminal and run `winget install Python.Python.3.12`. Or download it from
https://www.python.org/downloads/ and tick **Add python.exe to PATH** in the installer.

## 2. Make an empty server
In Discord: **+** (Add a Server) → **Create My Own** → **For me and my friends**.
Call it anything. The script renames it and replaces its channels.

## 3. Create the bot
1. Go to https://discord.com/developers/applications → **New Application**. Name it *Zero Drift Builder*.
2. Open the **Bot** tab → **Reset Token** → **Copy**. This token is a password:
   never post it anywhere, including in chat.
3. Open **OAuth2** → **URL Generator**. Tick **bot**, then under Bot Permissions tick
   **Administrator**. Open the link at the bottom, choose your new server, click **Authorize**.

## 4. (Optional) Set your links
Open `server.json` in Notepad and change the four `links` at the top to your website
and GitHub. You can also edit any channel name, topic or post there.
To preview the layout without changing anything: `py build_server.py --dry-run`

## 5. Build it
Double-click **run.bat**. Paste the token when it asks (nothing shows as you paste,
which is normal), press Enter, then type **BUILD**.

**If pasting doesn't work:** in this folder, make a text file called `token.txt`
(in Notepad: paste the token, then **File → Save as**, file name `token.txt`).
Run **run.bat** again: it reads the token from the file and deletes the file when it's done.

The script only works on an empty server, so it can't wreck an existing one.

## 6. Afterwards
- Copy the invite link it prints, and send it to Claude to add to the website.
- For safety, go back to the Developer Portal → **Bot** → **Reset Token**, or kick the bot.
- Server banner: upload `zerodrift-discord-banner.png` from the logo kit once you reach Boost level 2.
- To reuse this layout: **Server Settings → Server Template → Generate Template**.
  That gives you a link that creates a copy of the server, without its posts and emojis.

## If something fails
The script shows a ✘ next to any step Discord refused, then carries on. Onboarding is
the step most likely to need finishing by hand, in **Server Settings → Onboarding**.
If an early step fails, delete the server, make a new empty one, and run the script again.
