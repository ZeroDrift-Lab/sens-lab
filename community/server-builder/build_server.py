#!/usr/bin/env python3
"""Build the Zero Drift Discord server from server.json.

Run it against a NEW, EMPTY server that your bot has joined:
    python build_server.py              (asks for the bot token, hidden)
    python build_server.py --dry-run    (shows what it will build; no token needed)

It uploads the custom emojis, creates the roles, turns on Community, replaces the default
channels with the layout in server.json, posts the rules and info messages, sets up AutoMod
and Onboarding, and prints a permanent invite link. Standard library only.
"""
import argparse, base64, getpass, json, os, re, sys, time, urllib.error, urllib.parse, urllib.request

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

HERE = os.path.dirname(os.path.abspath(__file__))
API = os.environ.get("DISCORD_API", "https://discord.com/api/v10").rstrip("/")
UA = "DiscordBot (https://github.com/zerodrift/server-builder, 1.0)"

P = {  # permission bits
    "CREATE_INSTANT_INVITE": 1 << 0, "KICK_MEMBERS": 1 << 1, "ADMINISTRATOR": 1 << 3, "MANAGE_CHANNELS": 1 << 4,
    "MANAGE_GUILD": 1 << 5, "ADD_REACTIONS": 1 << 6, "VIEW_AUDIT_LOG": 1 << 7, "VIEW_CHANNEL": 1 << 10,
    "SEND_MESSAGES": 1 << 11, "MANAGE_MESSAGES": 1 << 13, "EMBED_LINKS": 1 << 14, "ATTACH_FILES": 1 << 15,
    "READ_MESSAGE_HISTORY": 1 << 16, "MENTION_EVERYONE": 1 << 17, "CONNECT": 1 << 20, "SPEAK": 1 << 21,
    "MANAGE_THREADS": 1 << 34, "CREATE_PUBLIC_THREADS": 1 << 35, "CREATE_PRIVATE_THREADS": 1 << 36,
    "SEND_MESSAGES_IN_THREADS": 1 << 38, "MODERATE_MEMBERS": 1 << 40,
}
TYPES = {"text": 0, "voice": 2, "category": 4, "announcement": 5, "stage": 13, "forum": 15}
NO_POST = P["SEND_MESSAGES"] | P["SEND_MESSAGES_IN_THREADS"] | P["CREATE_PUBLIC_THREADS"] | P["CREATE_PRIVATE_THREADS"]


class DiscordError(Exception):
    def __init__(self, status, body):
        super().__init__(f"HTTP {status}: {body[:400]}"); self.status = status; self.body = body


class Discord:
    def __init__(self, token):
        self.token = token

    def call(self, method, path, body=None, reason="Zero Drift server builder"):
        data = json.dumps(body).encode() if body is not None else None
        headers = {"Authorization": f"Bot {self.token}", "User-Agent": UA, "X-Audit-Log-Reason": urllib.parse.quote(reason)}
        if data is not None: headers["Content-Type"] = "application/json"
        for attempt in range(6):
            req = urllib.request.Request(API + path, data=data, method=method, headers=headers)
            try:
                with urllib.request.urlopen(req, timeout=30) as r:
                    raw = r.read(); time.sleep(0.3)
                    return json.loads(raw) if raw else None
            except urllib.error.HTTPError as e:
                text = e.read().decode("utf-8", "replace")
                if e.code == 429:                                   # rate limited: wait as told, then retry
                    try: wait = float(json.loads(text).get("retry_after", 1))
                    except Exception: wait = 2
                    print(f"   ...rate limited, waiting {wait:.1f}s"); time.sleep(wait + 0.2); continue
                if e.code >= 500 and attempt < 5: time.sleep(1 + attempt); continue
                raise DiscordError(e.code, text)
        raise DiscordError(429, "still rate limited after several retries")


def data_uri(path):
    with open(path, "rb") as f: return "data:image/png;base64," + base64.b64encode(f.read()).decode()


def color(c):
    return int(c.lstrip("#"), 16) if c else 0


_sf = [0]
def snowflake():   # ids for new onboarding prompts and options
    _sf[0] += 1
    return str(((int(time.time() * 1000) - 1420070400000) << 22) + _sf[0])


def ok(msg): print(f"  ✔ {msg}")
def bad(msg): print(f"  ✘ {msg}")
def step(msg): print(f"\n== {msg}")


def plan(cfg):
    print(f"Server: {cfg['server']['name']}")
    print(f"Custom emojis: {', '.join(cfg['emojis'])}")
    print("Roles (top to bottom): " + ", ".join(r["name"] for r in cfg["roles"]))
    for cat in cfg["categories"]:
        priv = f"  (private: {', '.join(cat['private_to'])})" if cat.get("private_to") else ""
        print(f"  {cat['name']}{priv}")
        for ch in cat["channels"]:
            extra = " read-only" if ch.get("read_only") else ""
            print(f"      {ch['name']}  [{ch['type']}{extra}]")
    print(f"Posts: {len(cfg['posts'])} channels  ·  AutoMod rules: {len(cfg['automod'])}  ·  Onboarding questions: {len(cfg['onboarding']['prompts'])}")


def main():
    ap = argparse.ArgumentParser(description="Build the Zero Drift Discord server from server.json")
    ap.add_argument("--config", default=os.path.join(HERE, "server.json"))
    ap.add_argument("--dry-run", action="store_true", help="show the layout and exit")
    ap.add_argument("--guild", help="server ID, if the bot is in more than one server")
    ap.add_argument("--yes", action="store_true", help="don't ask for confirmation")
    ap.add_argument("--force", action="store_true", help="build even if the server isn't empty (default channels are still deleted)")
    a = ap.parse_args()
    cfg = json.load(open(a.config, encoding="utf-8"))

    print("Zero Drift server builder\n")
    plan(cfg)
    if a.dry_run: return

    token_file = os.path.join(HERE, "token.txt")
    token = os.environ.get("DISCORD_TOKEN", "").strip()
    if not token and os.path.exists(token_file):
        token = open(token_file, encoding="utf-8-sig").read().strip()
        print("\nUsing the token from token.txt")
    if not token:
        print("\nPaste your bot token and press Enter. Nothing shows while you paste; that's normal.")
        print("(If pasting doesn't work, put the token in a file called token.txt next to this script and run again.)")
        token = getpass.getpass("Token: ").strip()
    token = token.strip().strip('"').strip("'")
    if token.lower().startswith("bot "): token = token[4:].strip()
    d = Discord(token)
    try:
        me = d.call("GET", "/users/@me")
    except DiscordError as e:
        sys.exit("That token didn't work. Copy it again from the Developer Portal (Bot → Reset Token). " + str(e))
    guilds = d.call("GET", "/users/@me/guilds")
    if not guilds:
        app = d.call("GET", "/oauth2/applications/@me")
        sys.exit(f"\nThe bot {me['username']} isn't in any server yet. Open this link, pick your new empty server, and click Authorize:\n"
                 f"https://discord.com/oauth2/authorize?client_id={app['id']}&scope=bot&permissions=8\nThen run this again.")
    if a.guild: gid = a.guild
    elif len(guilds) == 1: gid = guilds[0]["id"]
    else:
        for i, g in enumerate(guilds): print(f"  {i + 1}. {g['name']} ({g['id']})")
        gid = guilds[int(input("Which server? Number: ")) - 1]["id"]
    g = d.call("GET", f"/guilds/{gid}")
    old_channels = d.call("GET", f"/guilds/{gid}/channels")
    roles = d.call("GET", f"/guilds/{gid}/roles")
    user_roles = [r for r in roles if r["id"] != gid and not r.get("managed")]
    if (len(old_channels) > 6 or user_roles) and not a.force:
        sys.exit(f"\n'{g['name']}' isn't empty ({len(old_channels)} channels, {len(user_roles)} roles). To protect it, nothing was changed.\n"
                 "Create a new server for this, or run with --force if you're sure (its existing channels will be deleted).")
    print(f"\nBot: {me['username']}   Server: {g['name']} ({gid})")
    print(f"This deletes the server's {len(old_channels)} default channels and builds the layout above.")
    if not a.yes and input("Type BUILD to continue: ").strip() != "BUILD":
        sys.exit("Stopped. Nothing was changed.")

    links = cfg["links"]; ids = {"roles": {}, "channels": {}, "emojis": {}}

    # ---- emojis
    step("Custom emojis")
    existing = {e["name"]: e["id"] for e in d.call("GET", f"/guilds/{gid}/emojis")}
    for name in cfg["emojis"]:
        if name in existing: ids["emojis"][name] = existing[name]; ok(f":{name}: already there"); continue
        try:
            e = d.call("POST", f"/guilds/{gid}/emojis", {"name": name, "image": data_uri(os.path.join(HERE, "emojis", name + ".png")), "roles": []})
            ids["emojis"][name] = e["id"]; ok(f":{name}:")
        except Exception as ex: bad(f":{name}: {ex}")

    def emoji_ref(s):
        m = re.fullmatch(r":(\w+):", s or "")
        if m and m.group(1) in ids["emojis"]: return {"emoji_id": ids["emojis"][m.group(1)]}
        return {"emoji_name": s} if s and not m else {}

    def fill(text):
        text = re.sub(r":(\w+):", lambda m: f"<:{m.group(1)}:{ids['emojis'][m.group(1)]}>" if m.group(1) in ids["emojis"] else m.group(0), text)
        text = re.sub(r"\{#([\w-]+)\}", lambda m: f"<#{ids['channels'][m.group(1)]}>" if m.group(1) in ids["channels"] else f"#{m.group(1)}", text)
        text = re.sub(r"\{@([\w-]+)\}", lambda m: f"<@&{ids['roles'][m.group(1)]}>" if m.group(1) in ids["roles"] else f"@{m.group(1)}", text)
        return re.sub(r"\{(\w+)\}", lambda m: links.get(m.group(1), m.group(0)), text)

    # ---- roles
    step("Roles")
    for r in cfg["roles"]:
        perms = 0
        for p in r["permissions"]: perms |= P[p]
        new = d.call("POST", f"/guilds/{gid}/roles", {"name": r["name"], "color": color(r.get("color")), "hoist": r.get("hoist", False),
                                                       "mentionable": r.get("mentionable", False), "permissions": str(perms)})
        ids["roles"][r["key"]] = new["id"]; ok(r["name"])
    n = len(cfg["roles"])
    try:
        d.call("PATCH", f"/guilds/{gid}/roles", [{"id": ids["roles"][r["key"]], "position": n - i} for i, r in enumerate(cfg["roles"])])
        ok("ordered top to bottom")
    except Exception as ex: bad(f"couldn't reorder roles ({ex}); drag them into order in Server Settings → Roles")
    everyone = next(r for r in roles if r["id"] == gid)
    perms = int(everyone["permissions"])
    for p in cfg.get("everyone_remove", []): perms &= ~P[p]
    d.call("PATCH", f"/guilds/{gid}/roles/{gid}", {"permissions": str(perms)}); ok("@everyone: " + ", ".join(cfg.get("everyone_remove", [])) + " turned off")
    for r in cfg["roles"]:
        if r.get("give_to_owner"):
            try: d.call("PUT", f"/guilds/{gid}/members/{g['owner_id']}/roles/{ids['roles'][r['key']]}"); ok(f"gave you {r['name']}")
            except Exception as ex: bad(f"couldn't give you {r['name']} ({ex})")

    # ---- community (needs a rules channel to exist, so a temporary one stands in)
    step("Community features")
    s = cfg["server"]
    temp = d.call("POST", f"/guilds/{gid}/channels", {"name": "setup-temp", "type": 0})
    feats = sorted(set(g.get("features", [])) | {"COMMUNITY"})
    d.call("PATCH", f"/guilds/{gid}", {"verification_level": s["verification_level"], "explicit_content_filter": s["explicit_content_filter"],
                                        "default_message_notifications": s["default_message_notifications"], "features": feats,
                                        "rules_channel_id": temp["id"], "public_updates_channel_id": temp["id"]})
    ok("Community on, verification and content filter set")
    for ch in old_channels:
        try: d.call("DELETE", f"/channels/{ch['id']}")
        except Exception as ex: bad(f"couldn't delete {ch['name']} ({ex})")
    ok(f"removed {len(old_channels)} default channels")

    # ---- categories and channels
    step("Channels")
    def overwrites(base, extra):
        acc = {k: list(v) for k, v in base.items()}
        for k, (al, de) in extra.items():
            cur = acc.setdefault(k, [0, 0]); cur[0] |= al; cur[1] |= de
        return acc

    def ow_list(acc):
        return [{"id": k, "type": 0, "allow": str(al), "deny": str(de)} for k, (al, de) in acc.items()]

    team = ids["roles"].get("team")
    for cat in cfg["categories"]:
        base = {}
        if cat.get("private_to"):
            base[gid] = [0, P["VIEW_CHANNEL"]]
            for rk in cat["private_to"]: base[ids["roles"][rk]] = [P["VIEW_CHANNEL"] | P["CONNECT"], 0]
        c = d.call("POST", f"/guilds/{gid}/channels", {"name": cat["name"], "type": 4, "permission_overwrites": ow_list(base)})
        ok(cat["name"])
        for ch in cat["channels"]:
            acc = overwrites(base, {})
            if ch.get("read_only"):
                acc = overwrites(acc, {gid: (0, NO_POST)})
                if team: acc = overwrites(acc, {team: (P["VIEW_CHANNEL"] | P["SEND_MESSAGES"], 0)})
            t = ch["type"]
            body = {"name": ch["name"], "type": TYPES[t], "parent_id": c["id"], "permission_overwrites": ow_list(acc)}
            if ch.get("topic") and t in ("text", "announcement", "forum"): body["topic"] = ch["topic"]
            if ch.get("slowmode"): body["rate_limit_per_user"] = ch["slowmode"]
            if ch.get("user_limit"): body["user_limit"] = ch["user_limit"]
            if t == "forum":
                body["available_tags"] = [{"name": tg["name"], "moderated": tg.get("moderated", False), **emoji_ref(tg.get("emoji"))} for tg in ch.get("tags", [])]
                if ch.get("default_reaction"): body["default_reaction_emoji"] = emoji_ref(ch["default_reaction"])
            try:
                new = d.call("POST", f"/guilds/{gid}/channels", body); ids["channels"][ch["key"]] = new["id"]; ok("   " + ch["name"])
            except DiscordError as ex:
                bad(f"   {ch['name']}: {ex}")

    # ---- final server settings
    step("Server settings")
    upd = {"name": s["name"], "system_channel_id": None, "description": s.get("description")}
    if s.get("rules_channel") in ids["channels"]: upd["rules_channel_id"] = ids["channels"][s["rules_channel"]]
    if s.get("updates_channel") in ids["channels"]:
        upd["public_updates_channel_id"] = ids["channels"][s["updates_channel"]]; upd["safety_alerts_channel_id"] = ids["channels"][s["updates_channel"]]
    if s.get("icon") and os.path.exists(os.path.join(HERE, s["icon"])): upd["icon"] = data_uri(os.path.join(HERE, s["icon"]))
    try: d.call("PATCH", f"/guilds/{gid}", upd); ok("name, icon, description, rules and updates channels")
    except DiscordError as ex:
        bad(f"server settings: {ex}")
        upd.pop("safety_alerts_channel_id", None); upd.pop("description", None)
        d.call("PATCH", f"/guilds/{gid}", upd); ok("name, icon, rules and updates channels (without description)")
    try: d.call("DELETE", f"/channels/{temp['id']}"); ok("removed the temporary channel")
    except Exception as ex: bad(f"delete #setup-temp yourself ({ex})")

    # ---- posts
    step("Posts")
    for post in cfg["posts"]:
        cid = ids["channels"].get(post["channel"])
        if not cid: bad(f"no channel {post['channel']}"); continue
        embeds = []
        for e in post.get("embeds", []):
            em = {"title": fill(e.get("title", "")), "description": fill(e.get("description", "")), "color": color(e.get("color"))}
            if e.get("footer"): em["footer"] = {"text": fill(e["footer"])}
            embeds.append(em)
        try:
            m = d.call("POST", f"/channels/{cid}/messages", {"content": fill(post.get("content", "")), "embeds": embeds, "allowed_mentions": {"parse": []}})
            note = ""
            if post.get("pin"):
                try: d.call("PUT", f"/channels/{cid}/pins/{m['id']}"); note = ", pinned"
                except DiscordError:
                    try: d.call("PUT", f"/channels/{cid}/messages/pins/{m['id']}"); note = ", pinned"
                    except DiscordError: note = " (pin it yourself)"
            ok(f"#{post['channel']}{note}")
        except DiscordError as ex: bad(f"#{post['channel']}: {ex}")

    # ---- automod
    step("AutoMod")
    modlog = ids["channels"].get(s.get("updates_channel"))
    presets = {"profanity": 1, "sexual_content": 2, "slurs": 3}
    for rule in cfg["automod"]:
        actions = [{"type": 1, "metadata": {"custom_message": rule["block_message"]} if rule.get("block_message") else {}}]
        if modlog: actions.append({"type": 2, "metadata": {"channel_id": modlog}})
        body = {"name": rule["name"], "event_type": 1, "actions": actions, "enabled": True,
                "exempt_roles": [ids["roles"][k] for k in rule.get("exempt", []) if k in ids["roles"]]}
        t = rule["trigger"]
        if t == "keyword": body.update(trigger_type=1, trigger_metadata={"keyword_filter": rule.get("keywords", []), "regex_patterns": rule.get("regex", [])})
        elif t == "spam": body.update(trigger_type=3)
        elif t == "preset": body.update(trigger_type=4, trigger_metadata={"presets": [presets[p] for p in rule["presets"]]})
        elif t == "mention_spam":
            body.update(trigger_type=5, trigger_metadata={"mention_total_limit": rule.get("limit", 5), "mention_raid_protection_enabled": True})
            if rule.get("timeout_seconds"): actions.append({"type": 3, "metadata": {"duration_seconds": rule["timeout_seconds"]}})
        try: d.call("POST", f"/guilds/{gid}/auto-moderation/rules", body); ok(rule["name"])
        except DiscordError as ex: bad(f"{rule['name']}: {ex}")

    # ---- onboarding
    step("Onboarding")
    ob = cfg["onboarding"]
    try:
        prompts = []
        for pr in ob["prompts"]:
            opts = []
            for o in pr["options"]:
                opt = {"id": snowflake(), "title": o["title"], "description": o.get("description", ""),
                       "role_ids": [ids["roles"][k] for k in o.get("roles", []) if k in ids["roles"]],
                       "channel_ids": [ids["channels"][k] for k in o.get("channels", []) if k in ids["channels"]]}
                if o.get("emoji"): opt.update(emoji_ref(o["emoji"]))
                opts.append(opt)
            prompts.append({"id": snowflake(), "type": 0, "title": pr["title"], "single_select": pr.get("single_select", False),
                            "required": pr.get("required", False), "in_onboarding": True, "options": opts})
        d.call("PUT", f"/guilds/{gid}/onboarding", {"prompts": prompts, "enabled": True, "mode": 0,
                                                    "default_channel_ids": [ids["channels"][k] for k in ob["default_channels"] if k in ids["channels"]]})
        ok(f"{len(prompts)} questions, {len(ob['default_channels'])} default channels")
    except DiscordError as ex:
        bad(f"Onboarding: {ex}\n    Set it up in Server Settings → Onboarding (the questions are in server.json).")

    # ---- invite
    step("Invite")
    inv_ch = ids["channels"].get(s.get("invite_channel")) or next(iter(ids["channels"].values()))
    invite = None
    try:
        inv = d.call("POST", f"/channels/{inv_ch}/invites", {"max_age": 0, "max_uses": 0, "unique": True})
        invite = f"https://discord.gg/{inv['code']}"; ok(f"permanent invite: {invite}")
    except DiscordError as ex: bad(f"invite: {ex}")

    json.dump({"guild_id": gid, "invite": invite, **ids}, open(os.path.join(HERE, "build_result.json"), "w"), indent=2)
    print("\nDone. Open Discord and look around.")
    if invite: print(f"Your invite link: {invite}  (put it on the website as DISCORD_INVITE)")
    if os.path.exists(token_file):
        try: os.remove(token_file); print("Deleted token.txt so your token isn't left lying around.")
        except OSError: print("Delete token.txt now: it holds your bot token.")
    print("Then, for safety: Developer Portal → your app → Bot → Reset Token, or kick the bot from the server.")


if __name__ == "__main__":
    try: main()
    except KeyboardInterrupt: print("\nStopped.")
    except DiscordError as e: sys.exit(f"\nDiscord refused a step: {e}\nNothing after that step was built. Fix the cause, delete the server, and run again on a fresh one.")
