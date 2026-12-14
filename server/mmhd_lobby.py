#!/usr/bin/env python3
"""
Midnight Mansion HD lobby server: lets two to four computers find each other over the internet
and carries their game between them.

Both computers connect *out* to this server (so it works behind home routers with no port
forwarding). A connection starts in lobby mode, one JSON object per line:

    -> {"op": "hello", "proto": 1, "id": "ABCD-EFGH-JKLM", "name": "Ann", "machine": "7K2Q-X90B-MM4Z"}
    <- {"op": "welcome", "motd": "..."}
    <- {"op": "error", "msg": "..."}                 (banned, or through a VPN: then it hangs up)

    -> {"op": "list", "friends": ["WXYZ-...", ...]}
    <- {"op": "games", "games": [...], "friends": [{"id", "name", "online", "code", "pv", "level",
        "beaten"}...]}

Players' pictures and cards (the welcome says "pictures": 1 when this lobby has them). A hello may
carry "card": {"level": 7, "beaten": 3}; "pv" names the version of someone's picture ("" none):

    -> {"op": "picture_set", "jpeg": "<base64>"}   (100x100, at most PICTURE_MAX_BYTES)
    <- {"op": "picture_saved", "pv": "3f9a..."}  or  {"op": "picture_refused", "msg": "..."}
    -> {"op": "picture_remove"}
    -> {"op": "pictures_get", "ids": ["WXYZ-...", ...]}
    <- {"op": "picture", "id": "WXYZ-...", "pv": "3f9a...", "jpeg": "<base64>"}   (one each; "pv": "" none)

    -> {"op": "host", "mode": 0, "public": true, "character": 0}
    <- {"op": "hosted", "code": "RAVEN-4821"}

    -> {"op": "invite", "to": "WXYZ-...", "save": "Hint House"}   (the host: a player to ask in)
    (the invited player's "games" then also has "invites": [{"code", "host", "host_id", "mode",
     "save"}...], for as long as the game can be joined)

    -> {"op": "join", "code": "RAVEN-4821"}          (or "host_id": a friend's ID)
    <- {"op": "error", "msg": "..."}                 (no such game, game full...)

The host's game is the hub: each guest gets a connection of their own to it. When someone
joins, the host is told

    <- {"op": "incoming", "ticket": "...", "peer": {"id": ..., "name": ...}}

and opens a new connection to the server for that guest:

    -> {"op": "attach", "ticket": "..."}

Both ends then get

    <- {"op": "paired", "role": "host"|"joiner", "peer": {"id": ..., "name": ...}, "code": ...}

and from then on the server only relays bytes between that guest and the host, unchanged, until
one side hangs up. The game stays listed (with how many have joined) until the host starts it

    -> {"op": "start"}

or four are in. Public games are listed to everyone; private ones only to the host's friends
(whoever lists the host's ID among their friends) and to whoever has the code.

The hello may also carry "machine": an ID for the computer (shown to the server's owner only).

Looking after it: `mmhd_admin.py` (installed as `mmhd-admin`) shows who's on and lets the
server's owner disconnect or ban players. It talks to this server over a Unix socket that only
root (or the server's own user) can open. Bans, players let in despite the VPN check, and the
settings are kept in the state folder (server.json), with the downloaded VPN lists.

The dashboard (dashboard.html, next to this file) is the same in a web browser, with the player
book (players.json in the state folder: every player seen, their names, friends and who they
played with), recent activity and a day of player counts. It's served on 127.0.0.1 only
(--web-port, 47481 by default; 0 turns it off): the owner reaches it through an SSH tunnel
(ssh -L 47481:127.0.0.1:47481 ...; server/mac/make_shortcuts.sh makes a shortcut for it).

VPN blocking (on by default): a player is turned away when their address is in the VPN or
data-centre lists of github.com/X4BNet/lists_vpn (downloaded once a day), or when ip-api.com
says the address is a proxy, VPN or hosting company (asked once a day per address; this also
gives the country shown in mmhd-admin). If either can't be reached, players are let in.

Run:  python3 mmhd_lobby.py [--port 47480] [--host 0.0.0.0] [--state DIR] [--admin-socket PATH]
                            [--web-port 47481]
"""

import argparse
import asyncio
import base64
import bisect
import collections
import hashlib
import ipaddress
import json
import logging
import os
import random
import re
import signal
import socket
import time
import urllib.request

PROTO = 1
MAX_LINE = 16384                    # (a player's picture is the longest line: a small JPEG in base64)
MAX_CONNECTIONS_PER_IP = 16
MAX_CONNECTIONS = 2000              # everyone at once (the service allows the open files for it)
MAX_NEW_CONNECTIONS_PER_MINUTE = 40 # from one address
MAX_MESSAGES_PER_10S = 40           # lobby messages from one connection (the game sends one every 3 s)
MAX_GAMES_PER_IP = 4                # games waiting for players, hosted from one address
RELAY_MAX_BYTES_PER_10S = 8 * 1024 * 1024   # a game sends a few kB a second; this is a runaway
STATS_SECONDS = 60 * 60             # how often the log says how busy it is
LOBBY_IDLE_SECONDS = 15 * 60        # a lobby connection that says nothing for this long goes
RELAY_IDLE_SECONDS = 20 * 60        # a game where neither side sends anything for this long ends
HOST_WAIT_SECONDS = 3 * 60 * 60     # a hosted game that never starts expires
ATTACH_SECONDS = 20                 # how long a joiner waits for the host to let them in
MAX_PLAYERS = 4
RECENT_TURNED_AWAY = 100            # kept for mmhd-admin
EVENTS_KEPT = 300                   # recent activity, for the dashboard
HISTORY_SECONDS = 60                # how often the dashboard's player count is sampled
HISTORY_POINTS = 24 * 60            # (a day of them)
BOOK_MAX_PLAYERS = 20000            # the player book forgets the longest-unseen past this
BOOK_SAVE_SECONDS = 30
MODE_NAMES = {0: "Co-op", 1: "Ghost Race", 2: "Arcade"}
ASSET_PATTERN = re.compile(r"^[a-z0-9_]{1,40}\.(png|jpg|ttf)$")
LEADERBOARD_KEEP = 50               # records kept per board (one mansion, difficulty and way of playing)
LEADERBOARD_SHOWN = 10              # sent per board
RECORDS_PER_ID_10MIN = 6            # a player can't send more than this...
RECORDS_PER_IP_HOUR = 30            # ...nor one address
RECORD_MODES = ("solo", "coop", "arcade", "race")
MKEY_PATTERN = re.compile(r"^[0-9a-f]{16}$")
PICTURE_MAX_BYTES = 9000            # a 100x100 JPEG (the game makes them about 4 kB)
PICTURES_PER_ID_HOUR = 12           # changes of picture a player can make...
PICTURES_PER_IP_HOUR = 40           # ...and from one address
PICTURES_PER_REQUEST = 8            # pictures asked for in one message

VPN_LISTS = [
    "https://raw.githubusercontent.com/X4BNet/lists_vpn/main/output/vpn/ipv4.txt",
    "https://raw.githubusercontent.com/X4BNet/lists_vpn/main/output/datacenter/ipv4.txt",
]
VPN_LISTS_REFRESH_SECONDS = 24 * 60 * 60
LOOKUP_URL = "http://ip-api.com/json/%s?fields=status,countryCode,proxy,hosting"
LOOKUPS_PER_MINUTE = 40             # ip-api.com's free service allows 45
LOOKUP_CACHE_SECONDS = 24 * 60 * 60
ACCOUNTS_MAX = 200000               # computers remembered (the longest unseen are forgotten first)
ACCOUNT_PROFILES_MAX = 24           # friend codes one computer can hold
ACCOUNT_FORGOTTEN_DAYS = 365        # a computer unseen this long lets its friend codes go
NEW_ACCOUNTS_PER_IP_HOUR = 10       # computers one address can introduce in an hour
TAKEN_MESSAGE = ("This friend code belongs to another computer. Moved computers? In Players & Friends, "
                 "under This computer's ID, use your old computer's ID.")
UPDATE_MESSAGE = "This friend code is kept for the computer it was first used on: update the game to use it."
VPN_MESSAGE = "Playing through a VPN or proxy isn't allowed on this server. Turn it off and try again."
BANNED_MESSAGE = "You're banned from this server."

CODE_WORDS = [
    "RAVEN", "MANOR", "TOWER", "CRYPT", "GHOST", "SKULL", "CANDLE", "SPIDER", "LANTERN", "MEDUSA",
    "BELFRY", "TORCH", "GABLE", "ATTIC", "CELLAR", "VAULT", "ORGAN", "COBWEB", "GOBLET", "TURRET",
]
ID_PATTERN = re.compile(r"^[0-9A-Z]{4}-[0-9A-Z]{4}-[0-9A-Z]{4}$")
# A hello's "machine": the computer's own random ID, the same for every profile on it. Only the
# server's owner sees it (mmhd-admin); it's never sent to other players.
MACHINE_PATTERN = re.compile(r"^[A-Za-z0-9_.:-]{1,64}$")

log = logging.getLogger("mmhd-lobby")


def clean_name(name):
    """Profile names are shown to strangers: printable, short."""
    name = "".join(ch for ch in str(name) if ch.isprintable())
    name = name.strip()[:24]
    return name or "Player"


def is_local_address(ip):
    """Home network and this computer: never checked (testing, a LAN party next to the server)."""
    try:
        addr = ipaddress.ip_address(ip)
    except ValueError:
        return False
    if getattr(addr, "ipv4_mapped", None) is not None:
        addr = addr.ipv4_mapped
    return addr.is_private or addr.is_loopback or addr.is_link_local


class Leaderboard:
    """Online records (leaderboard.json in the state folder). A board is one mansion (by a hash
    of its data, so a changed copy of a mansion has a board of its own), one difficulty and one
    way of playing; it keeps the best LEADERBOARD_KEEP: highest score first, then fastest time.
    The game only sends a record when nothing was changed or switched on (no cheats, no testing
    aids, the mansion's data as shipped); here every value is checked and players are limited
    in how many they send."""

    def __init__(self, folder):
        self.path = os.path.join(folder, "leaderboard.json")
        self.boards = {}            # "mkey|difficulty|mode" -> {"mansion": name, "records": [...]}
        self.sent_by_id = collections.defaultdict(collections.deque)
        self.sent_by_ip = collections.defaultdict(collections.deque)
        try:
            with open(self.path, encoding="utf-8") as f:
                data = json.load(f)
            if isinstance(data, dict) and isinstance(data.get("boards"), dict):
                self.boards = data["boards"]
        except (OSError, ValueError):
            pass

    def save(self):
        try:
            with open(self.path + ".tmp", "w", encoding="utf-8") as f:
                json.dump({"boards": self.boards}, f, separators=(",", ":"))
            os.replace(self.path + ".tmp", self.path)
        except OSError as e:
            log.warning("couldn't save %s: %s", self.path, e)

    @staticmethod
    def _int(msg, key, low, high):
        value = msg.get(key)
        if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
            raise ValueError(key)
        return value

    @staticmethod
    def _limited(times, most, seconds, now):
        while times and now - times[0] > seconds:
            times.popleft()
        return len(times) >= most

    def add(self, client, msg):
        """A finished game's record. Returns (place, or 0 if it didn't make the board; error)."""
        now = time.time()
        try:
            mansion = clean_name(msg.get("mansion", ""))[:60]
            mkey = str(msg.get("mkey", "")).lower()
            mode = str(msg.get("mode", ""))
            difficulty = self._int(msg, "difficulty", 0, 2)
            score = self._int(msg, "score", 0, 9999999)
            seconds = self._int(msg, "seconds", 5, 100 * 60 * 60)
            secrets = self._int(msg, "secrets", 0, 100)
            players = msg.get("players")
            if not MKEY_PATTERN.match(mkey) or mode not in RECORD_MODES or not mansion:
                raise ValueError("mansion")
            if not isinstance(players, list) or not 1 <= len(players) <= MAX_PLAYERS:
                raise ValueError("players")
            players = [clean_name(p) for p in players]
            if (mode == "solo") != (len(players) == 1):
                raise ValueError("players")
        except ValueError as e:
            return 0, "That record doesn't look right (%s)." % e
        if self._limited(self.sent_by_id[client.id], RECORDS_PER_ID_10MIN, 600, now) or \
                self._limited(self.sent_by_ip[client.ip], RECORDS_PER_IP_HOUR, 3600, now):
            return 0, "Too many records sent; try again later."
        self.sent_by_id[client.id].append(now)
        self.sent_by_ip[client.ip].append(now)
        key = "%s|%d|%s" % (mkey, difficulty, mode)
        board = self.boards.setdefault(key, {"mansion": mansion, "records": []})
        record = {"players": players, "score": score, "seconds": seconds, "secrets": secrets,
                  "id": client.id, "when": int(now)}
        records = board["records"]
        records.append(record)
        records.sort(key=lambda r: (-r["score"], r["seconds"], r["when"]))
        del records[LEADERBOARD_KEEP:]
        place = records.index(record) + 1 if record in records else 0
        self.save()
        log.info("record: %s (%s) %s %s d%d score %d time %ds secrets %d%% -> place %d", " & ".join(players),
                 client.id, mansion, mode, difficulty, score, seconds, secrets, place)
        return place, None

    def top(self, mkey, mansion=None, difficulty=None):
        """One mansion's boards (one difficulty, or all): their best records, players' IDs left
        out. Asked by the key of the mansion's data; without one, or with one nobody has sent
        records for, by name: the key most records were sent with (the mansion as shipped)."""
        mkey = str(mkey or "").lower()
        if not any(k.startswith(mkey + "|") for k in self.boards) and mansion:
            name = clean_name(mansion)[:60].lower()
            counts = collections.Counter()
            for key, board in self.boards.items():
                if board.get("mansion", "").lower() == name:
                    counts[key.split("|")[0]] += len(board["records"])
            mkey = counts.most_common(1)[0][0] if counts else ""
        if not MKEY_PATTERN.match(mkey):
            return "", []
        boards = []
        for key, board in sorted(self.boards.items()):
            k, d, mode = key.split("|")
            if k != mkey or (difficulty is not None and int(d) != difficulty):
                continue
            boards.append({"difficulty": int(d), "mode": mode, "mansion": board["mansion"],
                           "records": [{x: r[x] for x in ("players", "score", "seconds", "secrets", "when")}
                                       for r in board["records"][:LEADERBOARD_SHOWN]]})
        return mkey, boards

    def remove_id(self, ident):
        """mmhd-admin: take a player's records off every board."""
        removed = 0
        for board in self.boards.values():
            before = len(board["records"])
            board["records"] = [r for r in board["records"] if r.get("id") != ident]
            removed += before - len(board["records"])
        if removed:
            self.save()
        return removed


class Store:
    """What's kept between restarts (server.json in the state folder): bans, players let in
    despite the VPN check, and the settings."""

    def __init__(self, folder):
        self.folder = folder
        self.bans = []              # {"ip", "id", "name", "when", "reason"}
        self.allowed = []           # the same, for players let in although they look like a VPN
        self.settings = {"block_vpns": True, "ip_lookup": True}
        try:
            os.makedirs(folder, exist_ok=True)
        except OSError:
            pass
        try:
            with open(os.path.join(folder, "server.json"), encoding="utf-8") as f:
                data = json.load(f)
        except (OSError, ValueError):
            data = None
        if isinstance(data, dict):
            self.bans = [b for b in data.get("bans", []) if isinstance(b, dict)]
            self.allowed = [a for a in data.get("allowed", []) if isinstance(a, dict)]
            for key, value in dict(data.get("settings", {})).items():
                if key in self.settings:
                    self.settings[key] = bool(value)

    def save(self):
        path = os.path.join(self.folder, "server.json")
        try:
            with open(path + ".tmp", "w", encoding="utf-8") as f:
                json.dump({"bans": self.bans, "allowed": self.allowed, "settings": self.settings}, f, indent=1)
            os.replace(path + ".tmp", path)
        except OSError as e:
            log.warning("couldn't save %s: %s", path, e)

    @staticmethod
    def find(entries, ip, ident, machine=None):
        for entry in entries:
            if (ip and entry.get("ip") == ip) or (ident and entry.get("id") == ident) or \
                    (machine and entry.get("machine") == machine):
                return entry
        return None


class PlayerBook:
    """Every player seen (players.json in the state folder), for the dashboard: their names,
    address, country, computer, the friends their game lists, who they played with."""

    def __init__(self, folder):
        self.path = os.path.join(folder, "players.json")
        self.players = {}
        self.dirty = False
        try:
            with open(self.path, encoding="utf-8") as f:
                data = json.load(f)
        except (OSError, ValueError):
            data = None
        if isinstance(data, dict):
            for p in data.get("players", []):
                if isinstance(p, dict) and ID_PATTERN.match(str(p.get("id", ""))):
                    self.players[p["id"]] = p

    def entry(self, ident):
        p = self.players.get(ident)
        if p is None:
            now = int(time.time())
            p = self.players[ident] = {"id": ident, "name": "", "names": [], "first": now, "last": now,
                                       "ip": "", "country": "", "machine": "", "friends": [],
                                       "played": {}, "games": 0, "visits": 0, "note": ""}
            if len(self.players) > BOOK_MAX_PLAYERS:
                oldest = sorted(self.players.values(), key=lambda q: q.get("last", 0))
                for q in oldest[:len(self.players) - BOOK_MAX_PLAYERS]:
                    self.players.pop(q["id"], None)
        self.dirty = True
        return p

    def seen(self, client):
        """A player said hello and was let in."""
        p = self.entry(client.id)
        p["name"] = client.name
        names = [n for n in p.get("names", []) if n != client.name]
        p["names"] = (names + [client.name])[-12:]
        p["last"] = int(time.time())
        p["ip"] = client.ip
        p["country"] = client.country or p.get("country", "")
        if client.machine:
            p["machine"] = client.machine
        p["visits"] = p.get("visits", 0) + 1

    def set_friends(self, ident, friends):
        p = self.players.get(ident)
        friends = sorted(f for f in friends if ID_PATTERN.match(f) and f != ident)[:200]
        if p is not None and p.get("friends") != friends:
            p["friends"] = friends
            self.dirty = True

    def touch(self, ident):
        p = self.players.get(ident)
        if p is not None:
            p["last"] = int(time.time())
            self.dirty = True

    def played_together(self, a, b):
        if not a or not b or a == b:
            return
        for x, y in ((a, b), (b, a)):
            p = self.players.get(x)
            if p is not None:
                played = p.setdefault("played", {})
                played[y] = played.get(y, 0) + 1
                if len(played) > 100:
                    del played[min(played, key=played.get)]
        self.dirty = True

    def game_started(self, idents):
        for ident in idents:
            p = self.players.get(ident)
            if p is not None:
                p["games"] = p.get("games", 0) + 1
        self.dirty = True

    def save(self):
        if not self.dirty:
            return
        self.dirty = False
        try:
            with open(self.path + ".tmp", "w", encoding="utf-8") as f:
                json.dump({"players": list(self.players.values())}, f, separators=(",", ":"))
            os.replace(self.path + ".tmp", self.path)
        except OSError as e:
            log.warning("couldn't save %s: %s", self.path, e)

    async def keep_saved(self):
        while True:
            await asyncio.sleep(BOOK_SAVE_SECONDS)
            self.save()


class VpnCheck:
    """Whether an address belongs to a VPN, proxy or data centre (see the top of the file)."""

    def __init__(self, folder):
        self.folder = folder
        self.starts = []
        self.ends = []
        self.ranges = 0
        self.updated = 0            # when the lists were last downloaded (time.time())
        self.cache = {}             # ip -> (when, ip-api.com's answer)
        self.recent_lookups = collections.deque()
        self.lookup_failures = 0
        cached = []
        for i in range(len(VPN_LISTS)):
            try:
                with open(self.list_path(i), encoding="utf-8") as f:
                    cached += self.parse(f.read())
            except OSError:
                pass
        self.use(cached)

    def list_path(self, i):
        return os.path.join(self.folder, "vpn-list-%d.txt" % i)

    @staticmethod
    def parse(text):
        ranges = []
        for line in text.splitlines():
            line = line.split("#")[0].strip()
            if not line:
                continue
            try:
                net = ipaddress.ip_network(line, strict=False)
            except ValueError:
                continue
            if net.version == 4:
                ranges.append((int(net.network_address), int(net.broadcast_address)))
        return ranges

    def use(self, ranges):
        ranges.sort()
        merged = []
        for start, end in ranges:
            if merged and start <= merged[-1][1] + 1:
                merged[-1][1] = max(merged[-1][1], end)
            else:
                merged.append([start, end])
        self.starts = [m[0] for m in merged]
        self.ends = [m[1] for m in merged]
        self.ranges = len(ranges)

    def listed(self, ip):
        try:
            addr = ipaddress.ip_address(ip)
        except ValueError:
            return False
        if getattr(addr, "ipv4_mapped", None) is not None:
            addr = addr.ipv4_mapped
        if addr.version != 4:
            return False
        n = int(addr)
        i = bisect.bisect_right(self.starts, n) - 1
        return i >= 0 and n <= self.ends[i]

    def download(self):
        """(In a thread.) Fetches the lists; keeps the old copy of one that can't be fetched."""
        ranges, fetched = [], 0
        for i, url in enumerate(VPN_LISTS):
            try:
                with urllib.request.urlopen(url, timeout=60) as response:
                    text = response.read(50 * 1024 * 1024).decode("utf-8", "replace")
                part = self.parse(text)
                if len(part) < 100:
                    raise ValueError("the list is nearly empty")
                with open(self.list_path(i) + ".tmp", "w", encoding="utf-8") as f:
                    f.write(text)
                os.replace(self.list_path(i) + ".tmp", self.list_path(i))
                ranges += part
                fetched += 1
            except Exception as e:
                log.warning("couldn't download %s (%s); using the last copy", url, e)
                try:
                    with open(self.list_path(i), encoding="utf-8") as f:
                        ranges += self.parse(f.read())
                except OSError:
                    pass
        return ranges, fetched

    async def keep_fresh(self):
        loop = asyncio.get_running_loop()
        while True:
            ranges, fetched = await loop.run_in_executor(None, self.download)
            if ranges:
                self.use(ranges)
            if fetched:
                self.updated = time.time()
            log.info("VPN lists: %d address ranges (%d of %d downloaded)", self.ranges, fetched, len(VPN_LISTS))
            await asyncio.sleep(VPN_LISTS_REFRESH_SECONDS if fetched == len(VPN_LISTS) else 60 * 60)

    @staticmethod
    def ask_ip_api(ip):
        with urllib.request.urlopen(LOOKUP_URL % ip, timeout=4) as response:
            answer = json.loads(response.read(4096).decode("utf-8", "replace"))
        return answer if isinstance(answer, dict) and answer.get("status") == "success" else None

    async def lookup(self, ip):
        """ip-api.com's answer for the address ({"countryCode", "proxy", "hosting"}), or None when
        it can't be asked just now. Kept for a day."""
        now = time.time()
        hit = self.cache.get(ip)
        if hit is not None and now - hit[0] < LOOKUP_CACHE_SECONDS:
            return hit[1]
        while self.recent_lookups and now - self.recent_lookups[0] > 60:
            self.recent_lookups.popleft()
        if len(self.recent_lookups) >= LOOKUPS_PER_MINUTE:
            return None
        self.recent_lookups.append(now)
        try:
            answer = await asyncio.wait_for(asyncio.get_running_loop().run_in_executor(None, self.ask_ip_api, ip), 5)
        except Exception:
            answer = None
        if answer is None:
            self.lookup_failures += 1
            return None
        if len(self.cache) > 50000:
            self.cache = {k: v for k, v in self.cache.items() if now - v[0] < LOOKUP_CACHE_SECONDS}
        self.cache[ip] = (now, answer)
        return answer


class Client:
    def __init__(self, reader, writer):
        self.reader = reader
        self.writer = writer
        peer = writer.get_extra_info("peername")
        self.ip = peer[0] if peer else "?"
        self.id = None
        self.name = "Player"
        self.country = ""
        self.machine = ""           # the computer's ID from the hello ("" none)
        self.since = time.time()
        self.hosting = None         # the Game it's hosting, until it starts
        self.game = None            # the Game it plays in, once paired
        self.last_seen = time.monotonic()
        self.messages = collections.deque()
        self.closed = False
        self.role = None            # "host" or "joiner" once paired
        self.welcomed = False       # said hello and was let in

    def send(self, obj):
        if self.closed:
            return
        try:
            self.writer.write((json.dumps(obj, separators=(",", ":")) + "\n").encode("utf-8"))
        except Exception:
            self.closed = True

    def close(self):
        if not self.closed:
            self.closed = True
            try:
                self.writer.close()
            except Exception:
                pass


class Game:
    def __init__(self, host, code, mode, public, character):
        self.host = host
        self.code = code
        self.mode = mode
        self.public = public
        self.character = character
        self.created = time.monotonic()
        self.players = 1            # the host, and the guests let in so far
        self.tickets = {}           # ticket -> (joiner, future) waiting for the host's connection
        self.started = False
        self.guests = []            # the guests let in: (id, name)
        self.invited = {}           # player ID -> the saved game they're asked to continue ("" for a new one)

    def open_places(self):
        return MAX_PLAYERS - self.players - len(self.tickets)

    def summary(self, friend):
        return {
            "code": self.code if (self.public or friend) else "",
            "host": self.host.name,
            "host_id": self.host.id,
            "mode": self.mode,
            "public": self.public,
            "friend": friend,
            "character": self.character,
            "players": self.players,
            "age": int(time.monotonic() - self.created),
        }


class Accounts:
    """What the server remembers about each computer (accounts.json in the state folder), by the
    computer's own random ID from the hello ("machine"; only the server's owner ever sees it):
    when it was first and last seen, how often it came, and the profiles played on it. A friend
    code (player ID) belongs to the first computer that used it, so nobody else can play as that
    player, change their picture or send records under their name. A computer that gets a new ID
    names its old one ("forget"), and that account is erased; one that moved can use its old
    computer's ID. The server's owner can forget a computer (mmhd-admin), letting its codes go."""

    def __init__(self, folder):
        self.path = os.path.join(folder, "accounts.json")
        self.accounts = {}          # machine -> {"first", "last", "visits", "ip", "country", "profiles": {id: name}}
        self.owner = {}             # player ID -> machine
        self.new_by_ip = collections.defaultdict(collections.deque)
        self.dirty_since = None
        try:
            with open(self.path, encoding="utf-8") as f:
                data = json.load(f)
            if isinstance(data, dict):
                for machine, a in data.items():
                    if MACHINE_PATTERN.match(machine) and isinstance(a, dict) and isinstance(a.get("profiles"), dict):
                        a["profiles"] = {k: str(v)[:40] for k, v in a["profiles"].items() if ID_PATTERN.match(k)}
                        self.accounts[machine] = a
        except (OSError, ValueError):
            pass
        for machine, a in self.accounts.items():
            for ident in a["profiles"]:
                self.owner[ident] = machine

    def save(self):
        try:
            with open(self.path + ".tmp", "w", encoding="utf-8") as f:
                json.dump(self.accounts, f, separators=(",", ":"))
            os.replace(self.path + ".tmp", self.path)
            self.dirty_since = None
        except OSError as e:
            log.warning("couldn't save %s: %s", self.path, e)

    def touched(self, now):
        """Saves every minute or so while only times and counts change."""
        if self.dirty_since is None:
            self.dirty_since = now
        elif now - self.dirty_since > 60:
            self.save()

    def forget(self, machine):
        """Erases a computer's account (its friend codes are free again). True if there was one."""
        a = self.accounts.pop(machine, None)
        if a is None:
            return False
        for ident in a["profiles"]:
            if self.owner.get(ident) == machine:
                del self.owner[ident]
        self.save()
        log.info("account %s forgotten (%s)", machine, ", ".join(a["profiles"].values()) or "no profiles")
        return True

    def hello(self, client, forget):
        """Notes the computer and its profile. Returns why it can't play (a message), or None."""
        now = time.time()
        if client.machine and isinstance(forget, str) and MACHINE_PATTERN.match(forget) and forget != client.machine:
            self.forget(forget)
        ident, machine = client.id, client.machine
        holder = self.owner.get(ident) if ident else None
        if holder is not None and holder != machine:
            other = self.accounts.get(holder)
            if other is not None and now - other.get("last", 0) < ACCOUNT_FORGOTTEN_DAYS * 86400:
                return TAKEN_MESSAGE if machine else UPDATE_MESSAGE
            if other is not None:           # (unseen for a year: the code is free)
                other["profiles"].pop(ident, None)
            del self.owner[ident]
            holder = None
        if not machine:
            return None                     # (an older game: nothing to remember it by)
        a = self.accounts.get(machine)
        if a is None:
            times = self.new_by_ip[client.ip]
            while times and now - times[0] > 3600:
                times.popleft()
            if len(times) >= NEW_ACCOUNTS_PER_IP_HOUR:
                return None                 # (plays, but isn't remembered)
            times.append(now)
            if len(self.accounts) >= ACCOUNTS_MAX:
                self.forget(min(self.accounts, key=lambda m: self.accounts[m].get("last", 0)))
            a = self.accounts[machine] = {"first": int(now), "last": int(now), "visits": 0, "profiles": {}}
            self.dirty_since = 0            # (saved below)
        a["last"] = int(now)
        a["visits"] = a.get("visits", 0) + 1
        a["ip"] = client.ip
        a["country"] = client.country
        if ident and (ident in a["profiles"] or len(a["profiles"]) < ACCOUNT_PROFILES_MAX):
            if a["profiles"].get(ident) != client.name:
                a["profiles"][ident] = client.name
                self.dirty_since = 0
            self.owner[ident] = machine
        if self.dirty_since == 0:
            self.save()
        else:
            self.touched(now)
        return None

    def rows(self):
        out = []
        for machine, a in self.accounts.items():
            out.append({"machine": machine, "first": a.get("first", 0), "last": a.get("last", 0),
                        "visits": a.get("visits", 0), "ip": a.get("ip", ""), "country": a.get("country", ""),
                        "profiles": [{"id": k, "name": v} for k, v in a["profiles"].items()]})
        out.sort(key=lambda r: -r["last"])
        return out


class Pictures:
    """Players' pictures (state/pictures/<ID>.jpg) and their last cards (level, mansions beaten),
    so friends see them even while they're offline."""

    def __init__(self, folder):
        self.folder = os.path.join(folder, "pictures")
        self.path = os.path.join(folder, "pictures.json")
        self.index = {}             # ID -> {"pv": "...", "card": {...}, "when": t}
        self.set_by_id = collections.defaultdict(collections.deque)
        self.set_by_ip = collections.defaultdict(collections.deque)
        self.dirty = False
        os.makedirs(self.folder, exist_ok=True)
        try:
            with open(self.path, encoding="utf-8") as f:
                data = json.load(f)
            if isinstance(data, dict):
                self.index = {k: v for k, v in data.items() if ID_PATTERN.match(k) and isinstance(v, dict)}
        except (OSError, ValueError):
            pass

    def save(self):
        try:
            with open(self.path + ".tmp", "w", encoding="utf-8") as f:
                json.dump(self.index, f, separators=(",", ":"))
            os.replace(self.path + ".tmp", self.path)
            self.dirty = False
        except OSError as e:
            log.warning("couldn't save %s: %s", self.path, e)

    def file(self, ident):
        return os.path.join(self.folder, ident + ".jpg")

    def pv(self, ident):
        return self.index.get(ident, {}).get("pv", "")

    def card(self, ident):
        return self.index.get(ident, {}).get("card", {})

    def note_card(self, ident, card):
        if not isinstance(card, dict):
            return
        clean = {}
        for key, high in (("level", 999), ("beaten", 100000)):
            value = card.get(key)
            if isinstance(value, int) and not isinstance(value, bool) and 0 <= value <= high:
                clean[key] = value
        entry = self.index.setdefault(ident, {})
        if entry.get("card") != clean:
            entry["card"] = clean
            entry["when"] = int(time.time())
            self.save()

    def set(self, client, b64):
        """A player's new picture. Returns (pv, error)."""
        now = time.time()
        try:
            data = base64.b64decode(str(b64), validate=True)
        except (ValueError, TypeError):
            return None, "That picture didn't arrive whole."
        if not 100 < len(data) <= PICTURE_MAX_BYTES or data[:3] != b"\xff\xd8\xff" or data[-2:] != b"\xff\xd9":
            return None, "That isn't a picture the game made."
        if Leaderboard._limited(self.set_by_id[client.id], PICTURES_PER_ID_HOUR, 3600, now) or \
                Leaderboard._limited(self.set_by_ip[client.ip], PICTURES_PER_IP_HOUR, 3600, now):
            return None, "Too many new pictures; try again later."
        self.set_by_id[client.id].append(now)
        self.set_by_ip[client.ip].append(now)
        pv = hashlib.sha1(data).hexdigest()[:10]
        try:
            with open(self.file(client.id) + ".tmp", "wb") as f:
                f.write(data)
            os.replace(self.file(client.id) + ".tmp", self.file(client.id))
        except OSError as e:
            log.warning("couldn't save a picture: %s", e)
            return None, "The server couldn't keep it; try again later."
        entry = self.index.setdefault(client.id, {})
        entry["pv"] = pv
        entry["when"] = int(now)
        self.save()
        log.info("picture: %s (%s) has a new one (%d bytes)", client.name, client.id, len(data))
        return pv, None

    def remove(self, ident):
        entry = self.index.get(ident)
        if entry is None or not entry.get("pv"):
            return False
        entry["pv"] = ""
        try:
            os.remove(self.file(ident))
        except OSError:
            pass
        self.save()
        return True

    def get(self, ident):
        """(pv, base64) of a player's picture; ("", "") when they have none."""
        pv = self.pv(ident)
        if not pv:
            return "", ""
        try:
            with open(self.file(ident), "rb") as f:
                return pv, base64.b64encode(f.read()).decode("ascii")
        except OSError:
            return "", ""



class Lobby:
    def __init__(self, motd="", state="."):
        self.games = {}             # code -> Game, while it can be joined
        self.tickets = {}           # ticket -> Game
        self.clients = set()        # everyone in lobby mode
        self.everyone = set()       # every connection, lobby or game
        self.per_ip = {}
        self.new_per_ip = {}        # ip -> when it connected, over the last minute
        self.connections = 0
        self.relays = 0
        self.games_started = 0
        self.started_at = time.time()
        self.turned_away = collections.deque(maxlen=RECENT_TURNED_AWAY)
        self.motd = motd
        self.store = Store(state)
        self.leaderboard = Leaderboard(state)
        self.pictures = Pictures(state)
        self.accounts = Accounts(state)
        self.vpn = VpnCheck(state)
        self.book = PlayerBook(state)
        self.events = collections.deque(maxlen=EVENTS_KEPT)
        self.history = collections.deque(maxlen=HISTORY_POINTS)
        self.web_page = os.path.join(os.path.dirname(os.path.abspath(__file__)), "dashboard.html")
        self.web_assets = os.path.join(os.path.dirname(os.path.abspath(__file__)), "dashboard")

    def event(self, kind, text, ident="", name=""):
        """Something for the dashboard's activity feed."""
        self.events.append({"when": int(time.time()), "kind": kind, "text": text, "id": ident or "",
                            "name": name or ""})

    def new_code(self):
        for _ in range(1000):
            code = "%s-%04d" % (random.choice(CODE_WORDS), random.randint(0, 9999))
            if code not in self.games:
                return code
        raise RuntimeError("out of codes")

    def online_ids(self):
        ids = {}
        for c in self.clients:
            if c.id:
                ids[c.id] = c
        return ids

    def note_turned_away(self, client, why):
        self.turned_away.append({"when": int(time.time()), "ip": client.ip, "id": client.id or "",
                                 "name": client.name, "country": client.country, "machine": client.machine,
                                 "why": why})
        log.info("turned away %s (%s, %s): %s", client.name, client.id or "no ID", client.ip, why)
        self.event("refused", "was turned away: %s" % why, client.id, client.name)

    def connection_allowed(self, ip):
        """Too many connections too quickly from one address: turned away quietly."""
        now = time.monotonic()
        recent = self.new_per_ip.setdefault(ip, collections.deque())
        while recent and now - recent[0] > 60:
            recent.popleft()
        recent.append(now)
        if len(self.new_per_ip) > 10000:
            self.new_per_ip = {k: v for k, v in self.new_per_ip.items() if v and now - v[-1] < 60}
        return len(recent) <= MAX_NEW_CONNECTIONS_PER_MINUTE

    async def check_player(self, client):
        """Why this player can't play here (a message for them), or None."""
        if Store.find(self.store.bans, client.ip, client.id, client.machine) is not None:
            self.note_turned_away(client, "banned (address)" if Store.find(self.store.bans, client.ip, None) is not None
                                  else "banned (player ID)" if Store.find(self.store.bans, None, client.id) is not None
                                  else "banned (computer)")
            return BANNED_MESSAGE
        if is_local_address(client.ip):
            return None
        answer = await self.vpn.lookup(client.ip) if self.store.settings["ip_lookup"] else None
        if answer is not None:
            client.country = str(answer.get("countryCode", ""))[:3]
        if not self.store.settings["block_vpns"] or Store.find(self.store.allowed, client.ip, client.id) is not None:
            return None
        if self.vpn.listed(client.ip):
            self.note_turned_away(client, "VPN (on the VPN lists)")
            return VPN_MESSAGE
        if answer is not None and (answer.get("proxy") or answer.get("hosting")):
            self.note_turned_away(client, "VPN (ip-api.com: %s)" % (
                "proxy or VPN" if answer.get("proxy") else "hosting company"))
            return VPN_MESSAGE
        return None

    async def handle(self, reader, writer):
        client = Client(reader, writer)
        count = self.per_ip.get(client.ip, 0)
        if not self.connection_allowed(client.ip):
            client.close()
            return
        ban = Store.find(self.store.bans, client.ip, None)
        if ban is not None:
            client.name = ban.get("name") or "?"
            self.note_turned_away(client, "banned (address)")
            client.send({"op": "error", "msg": BANNED_MESSAGE})
            await self.hang_up(client)
            return
        if count >= MAX_CONNECTIONS_PER_IP or self.connections >= MAX_CONNECTIONS:
            client.send({"op": "error", "msg": "Too many connections from your address."
                         if count >= MAX_CONNECTIONS_PER_IP else "The lobby is full; try again soon."})
            await self.hang_up(client)
            return
        sock = writer.get_extra_info("socket")
        if sock is not None:
            try:        # notice a computer that vanished (a dropped home connection) in minutes
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                if hasattr(socket, "TCP_KEEPIDLE"):
                    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPIDLE, 120)
                    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPINTVL, 30)
                    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPCNT, 4)
            except OSError:
                pass
        self.per_ip[client.ip] = count + 1
        self.connections += 1
        self.clients.add(client)
        self.everyone.add(client)
        try:
            relay_with = None
            try:
                relay_with = await self.lobby_loop(client)
            except (asyncio.IncompleteReadError, ConnectionError, asyncio.TimeoutError, OSError,
                    ValueError, TypeError, AttributeError):
                pass        # hung up, went quiet, or isn't the game (a port scanner, a web browser...)
            except Exception:
                log.exception("client %s", client.ip)
            finally:
                self.clients.discard(client)
                if client.hosting is not None:
                    self.end_hosting(client.hosting)
                    client.hosting = None
            if relay_with is not None:
                await self.relay(client, relay_with)
        finally:
            await self.hang_up(client)
            self.everyone.discard(client)
            if client.id and (client.welcomed or client.role is not None):
                self.book.touch(client.id)
                if not any(c.id == client.id for c in self.everyone):
                    self.event("left", "went offline", client.id, client.name)
            self.connections -= 1
            self.per_ip[client.ip] = self.per_ip.get(client.ip, 1) - 1
            if self.per_ip[client.ip] <= 0:
                self.per_ip.pop(client.ip, None)

    @staticmethod
    async def hang_up(client):
        """Closes the connection so that a last message (why: banned, a VPN...) reaches the game.
        Closing with the game's next request still unread would reset the connection, and the
        game would lose the message."""
        if client.closed:
            return
        try:
            await asyncio.wait_for(client.writer.drain(), 2)
            if client.writer.can_write_eof():
                client.writer.write_eof()

            async def until_closed():
                while await client.reader.read(4096):
                    pass
            await asyncio.wait_for(until_closed(), 3)
        except Exception:
            pass
        client.close()

    def end_hosting(self, game):
        """The host started, or went: no more joining (guests still waiting are told)."""
        self.games.pop(game.code, None)
        for ticket, (joiner, future) in list(game.tickets.items()):
            self.tickets.pop(ticket, None)
            if not future.done():
                future.set_exception(ConnectionError("host gone"))
        game.tickets.clear()

    async def read_line(self, client, timeout):
        line = await asyncio.wait_for(client.reader.readline(), timeout)
        if not line:
            raise ConnectionError("closed")
        if len(line) > MAX_LINE:
            raise ConnectionError("line too long")
        now = time.monotonic()
        client.last_seen = now
        client.messages.append(now)
        while client.messages and now - client.messages[0] > 10:
            client.messages.popleft()
        if len(client.messages) > MAX_MESSAGES_PER_10S:
            raise ConnectionError("too many messages")
        return json.loads(line.decode("utf-8", "replace"))

    async def lobby_loop(self, client):
        """Lobby messages until the client's connection carries a game (returns the other side)
        or it leaves."""
        while True:
            timeout = HOST_WAIT_SECONDS if client.hosting is not None else LOBBY_IDLE_SECONDS
            try:
                msg = await self.read_line(client, timeout)
            except asyncio.TimeoutError:
                if client.hosting is not None:
                    client.send({"op": "error", "msg": "The game didn't start for a long time."})
                raise
            if client.closed:
                return None         # disconnected with mmhd-admin
            if not isinstance(msg, dict):
                continue
            op = msg.get("op")
            if op == "hello":
                if int(msg.get("proto", 0)) != PROTO:
                    client.send({"op": "error", "msg": "This lobby is for a different version of the game."})
                    return None
                ident = str(msg.get("id", "")).upper()
                client.id = ident if ID_PATTERN.match(ident) else None
                client.name = clean_name(msg.get("name", "Player"))
                machine = msg.get("machine", "")
                client.machine = machine if isinstance(machine, str) and MACHINE_PATTERN.match(machine) else ""
                refusal = await self.check_player(client)
                if refusal is None:
                    refusal = self.accounts.hello(client, msg.get("forget"))
                    if refusal is not None:
                        self.note_turned_away(client, "friend code of another computer")
                if refusal is not None:
                    client.send({"op": "error", "msg": refusal})
                    return None
                if client.id is not None:
                    self.pictures.note_card(client.id, msg.get("card"))
                client.send({"op": "welcome", "motd": self.motd, "pictures": 1})
                if client.id is not None and not client.welcomed:
                    client.welcomed = True
                    self.book.seen(client)
                    if not any(c.id == client.id and c is not client for c in self.everyone):
                        self.event("arrived", "came online", client.id, client.name)
            elif op == "ping":
                client.send({"op": "pong"})
            elif op == "picture_set":
                if client.id is None:
                    client.send({"op": "error", "msg": "Say hello first."})
                    continue
                pv, why = self.pictures.set(client, msg.get("jpeg", ""))
                client.send({"op": "picture_saved", "pv": pv} if why is None else
                            {"op": "picture_refused", "msg": why})
            elif op == "picture_remove":
                if client.id is not None:
                    self.pictures.remove(client.id)
                    client.send({"op": "picture_saved", "pv": ""})
            elif op == "pictures_get":
                ids = msg.get("ids", [])
                for ident in (ids if isinstance(ids, list) else [])[:PICTURES_PER_REQUEST]:
                    ident = str(ident).upper()
                    if ID_PATTERN.match(ident):
                        pv, jpeg = self.pictures.get(ident)
                        client.send({"op": "picture", "id": ident, "pv": pv, "jpeg": jpeg})
            elif op == "record":
                if client.id is None:
                    client.send({"op": "error", "msg": "Say hello first."})
                    continue
                place, why = self.leaderboard.add(client, msg)
                client.send({"op": "recorded", "place": place} if why is None else
                            {"op": "record_refused", "msg": why})
            elif op == "top":
                difficulty = msg.get("difficulty")
                difficulty = difficulty if isinstance(difficulty, int) and 0 <= difficulty <= 2 else None
                mkey, boards = self.leaderboard.top(msg.get("mkey", ""), msg.get("mansion"), difficulty)
                client.send({"op": "top", "mkey": mkey, "boards": boards})
            elif op == "list":
                friends = [str(f).upper() for f in msg.get("friends", [])][:200]
                self.send_list(client, set(friends))
                if client.welcomed and client.id:
                    self.book.set_friends(client.id, friends)
            elif op == "host":
                if client.id is None:
                    client.send({"op": "error", "msg": "Say hello first."})
                    continue
                if client.hosting is not None:
                    self.end_hosting(client.hosting)
                    client.hosting = None
                if sum(1 for g in self.games.values() if g.host.ip == client.ip) >= MAX_GAMES_PER_IP:
                    client.send({"op": "error", "msg": "Too many games are being hosted from your address."})
                    continue
                code = self.new_code()
                game = Game(client, code, int(msg.get("mode", 0)), bool(msg.get("public", True)),
                            int(msg.get("character", 0)))
                self.games[code] = game
                client.hosting = game
                client.send({"op": "hosted", "code": code})
                log.info("%s (%s) hosts %s %s", client.name, client.ip, code,
                         "public" if game.public else "private")
                self.event("hosted", "hosts %s %s (%s)" % ("a public" if game.public else "a private",
                                                          MODE_NAMES.get(game.mode, "game"), code),
                           client.id, client.name)
            elif op in ("cancel", "start"):
                if client.hosting is not None:
                    game = client.hosting
                    game.started = op == "start"
                    self.end_hosting(game)
                    if op == "start":
                        self.games_started += 1
                        log.info("%s starts %s with %d players", client.name, game.code, game.players)
                        self.event("started", "started %s with %d players" % (game.code, game.players),
                                   client.id, client.name)
                        self.book.game_started([client.id] + [g[0] for g in game.guests])
                    client.hosting = None
                client.send({"op": "cancelled" if op == "cancel" else "started"})
            elif op == "invite":
                    # the host asks someone in (a friend, or a team save's other players)
                to = str(msg.get("to", "")).upper()
                if client.hosting is not None and ID_PATTERN.match(to) and to != client.id and \
                        len(client.hosting.invited) < 16:
                    client.hosting.invited[to] = clean_name(msg.get("save", ""))[:40] if msg.get("save") else ""
                    log.info("%s invites %s to %s", client.name, to, client.hosting.code)
            elif op == "join":
                if client.id is None:
                    client.send({"op": "error", "msg": "Say hello first."})
                    continue
                game = None
                code = str(msg.get("code", "")).strip().upper()
                if code:
                    game = self.games.get(code)
                elif msg.get("host_id"):
                    host_id = str(msg.get("host_id")).upper()
                    game = next((g for g in self.games.values() if g.host.id == host_id), None)
                if game is None:
                    client.send({"op": "error", "msg": "That game isn't there any more (or the code is wrong)."})
                    continue
                if game.host is client:
                    client.send({"op": "error", "msg": "That's your own game."})
                    continue
                if game.open_places() <= 0:
                    client.send({"op": "error", "msg": "That game is full."})
                    continue
                    # the host opens a connection for this guest; wait for it
                ticket = "%016x" % random.getrandbits(64)
                future = asyncio.get_running_loop().create_future()
                game.tickets[ticket] = (client, future)
                self.tickets[ticket] = game
                game.host.send({"op": "incoming", "ticket": ticket,
                                "peer": {"id": client.id, "name": client.name}})
                try:
                    attached = await asyncio.wait_for(future, ATTACH_SECONDS)
                except (asyncio.TimeoutError, ConnectionError):
                    game.tickets.pop(ticket, None)
                    self.tickets.pop(ticket, None)
                    client.send({"op": "error", "msg": "The host didn't let you in (the game may have started)."})
                    continue
                client.role = "joiner"
                client.game = game
                return attached
            elif op == "attach":
                    # the host's connection for one guest
                ticket = str(msg.get("ticket", ""))
                game = self.tickets.pop(ticket, None)
                entry = game.tickets.pop(ticket, None) if game is not None else None
                if entry is None or entry[1].done():
                    client.send({"op": "error", "msg": "No one is waiting with that ticket."})
                    return None
                joiner, future = entry
                game.players += 1                       # (once full it's no longer listed)
                host_info = {"id": game.host.id, "name": game.host.name}
                client.send({"op": "paired", "role": "host", "peer": {"id": joiner.id, "name": joiner.name},
                             "code": game.code})
                joiner.send({"op": "paired", "role": "joiner", "peer": host_info, "code": game.code,
                             "mode": game.mode})
                log.info("%s joins %s's game %s (%d players)", joiner.name, game.host.name, game.code,
                         game.players)
                self.event("joined", "joined %s's game %s" % (game.host.name, game.code), joiner.id, joiner.name)
                for other in [game.host.id] + [g[0] for g in game.guests]:
                    self.book.played_together(joiner.id, other)
                game.guests.append((joiner.id, joiner.name))
                client.role = "host"
                    # this connection is the host's (mmhd-admin shows and disconnects it as theirs)
                client.id, client.name, client.country = game.host.id, game.host.name, game.host.country
                client.game = game
                future.set_result(client)
                return joiner
            else:
                client.send({"op": "error", "msg": "Unknown request."})

    def send_list(self, client, friends):
        games = []
        for game in self.games.values():
            if game.host is client or game.open_places() <= 0:
                continue
            friend = game.host.id in friends
            if game.public or friend:
                games.append(game.summary(friend))
        games.sort(key=lambda g: (not g["friend"], g["age"]))
        online = self.online_ids()
        status = []
        for fid in friends:
            c = online.get(fid)
            status.append({
                "id": fid,
                "name": c.name if c else "",
                "online": c is not None,
                "code": c.hosting.code if c is not None and c.hosting is not None and c.hosting.open_places() > 0
                else "",
                "pv": self.pictures.pv(fid),
                "level": self.pictures.card(fid).get("level", 0),
                "beaten": self.pictures.card(fid).get("beaten", 0),
            })
        invites = []
        if client.id:
            for game in self.games.values():
                if client.id in game.invited and game.open_places() > 0 and game.host is not client:
                    invites.append({"code": game.code, "host": game.host.name, "host_id": game.host.id,
                                    "mode": game.mode, "save": game.invited[client.id]})
        client.send({"op": "games", "games": games[:50], "friends": status, "invites": invites[:4]})

    async def relay(self, a, b):
        """Both sides of a game: bytes one way and the other until either hangs up. Each side's
        task comes here; the host's does the pumping both ways (it has stopped reading its own
        connection by then), the joiner's waits for the game to end."""
        if a.role != "host":
            while not (a.closed or b.closed):
                await asyncio.sleep(1)
            return

        last = [time.monotonic()]
        self.relays += 1

        async def pump(src, dst):
            window_start, window_bytes = time.monotonic(), 0
            try:
                while True:
                    data = await src.reader.read(65536)
                    if not data:
                        break
                    now = time.monotonic()
                    last[0] = now
                    if now - window_start > 10:
                        window_start, window_bytes = now, 0
                    window_bytes += len(data)
                    if window_bytes > RELAY_MAX_BYTES_PER_10S:
                        log.info("ended a game of %s: far more data than a game sends", src.name)
                        break
                    dst.writer.write(data)
                    await dst.writer.drain()
            except Exception:
                pass

        async def watchdog():
                # (one side may be quiet for a long time: a player watching someone else's turn;
                # it also notices mmhd-admin disconnecting either side)
            while time.monotonic() - last[0] < RELAY_IDLE_SECONDS and not (a.closed or b.closed):
                await asyncio.sleep(1)

        tasks = {asyncio.ensure_future(pump(a, b)), asyncio.ensure_future(pump(b, a)),
                 asyncio.ensure_future(watchdog())}
        await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
        for t in tasks:
            t.cancel()
        self.relays -= 1
        if a.game is not None and not a.game.started:
            a.game.players = max(1, a.game.players - 1)     # a guest left before the start: a place again
            a.game.guests = [g for g in a.game.guests if g[0] != b.id]
        a.close()
        b.close()

    async def report(self):
        """Now and then, how busy it is (in the log)."""
        while True:
            await asyncio.sleep(STATS_SECONDS)
            log.info("status: %d connected, %d in the lobby, %d games waiting, %d guests playing, "
                     "%d games started since the server started", self.connections, len(self.clients),
                     len(self.games), self.relays, self.games_started)

    def online_count(self):
        return len({c.id for c in self.everyone if c.id and not c.closed})

    async def sample(self):
        """The dashboard's day of player counts."""
        while True:
            self.history.append([int(time.time()), self.online_count(), len(self.games), self.relays])
            await asyncio.sleep(HISTORY_SECONDS)

    # -----------------------------------------------------------------------------------------
    # mmhd-admin

    def players(self):
        """Everyone connected, one row per player (a host has a connection per guest too)."""
        rows = {}
        for c in self.everyone:
            if c.closed or not c.id:
                continue
            row = rows.get(c.id)
            if row is None:
                row = rows[c.id] = {"id": c.id, "name": c.name, "ip": c.ip, "country": c.country,
                                    "machine": c.machine, "since": c.since, "doing": "in the lobby", "rank": 0}
            row["since"] = min(row["since"], c.since)
            row["machine"] = row["machine"] or c.machine
            row["country"] = row["country"] or c.country
            if c.hosting is not None and row["rank"] < 2:
                row["doing"], row["rank"] = "hosting %s, %d of %d in" % (
                    c.hosting.code, c.hosting.players, MAX_PLAYERS), 2
            elif c.role is not None and c.game is not None and row["rank"] < 1:
                row["doing"], row["rank"] = ("playing %s, %d players" % (c.game.code, c.game.players)
                                             if c.game.started else "joined %s" % c.game.code), 1
        out = sorted(rows.values(), key=lambda r: r["since"])
        for r in out:
            del r["rank"]
            r["since"] = int(r["since"])
        return out

    def disconnect(self, ident=None, ip=None, machine=None):
        """Hangs up on every connection of that player (by ID, address or computer). Returns how many."""
        n = 0
        for c in list(self.everyone):
            if (ident and c.id == ident) or (ip and c.ip == ip) or (machine and c.machine == machine):
                if not c.closed:
                    n += 1
                c.close()
        return n

    def admin(self, req):
        op = req.get("op")
        if op == "unpicture":
            ident = str(req.get("id", "")).upper()
            return {"ok": True, "removed": self.pictures.remove(ident)}
        if op == "unrecord":
            ident = str(req.get("id", "")).upper()
            return {"ok": True, "removed": self.leaderboard.remove_id(ident)}
        if op == "accounts":
            rows = self.accounts.rows()
            limit = req.get("limit")
            return {"ok": True, "total": len(rows),
                    "accounts": rows[:limit] if isinstance(limit, int) and limit > 0 else rows}
        if op == "forget":
            machine = str(req.get("machine", ""))
            if self.accounts.forget(machine):
                log.info("admin: forgot computer %s", machine)
                return {"ok": True, "msg": "Forgot that computer: its friend codes are free again."}
            return {"ok": True, "msg": "No such computer."}
        if op == "status":
            return {"ok": True, "players": self.players(), "bans": self.store.bans, "allowed": self.store.allowed,
                    "turned_away": list(self.turned_away)[::-1], "settings": self.store.settings,
                    "uptime": int(time.time() - self.started_at), "connections": self.connections,
                    "games_waiting": len(self.games), "games_started": self.games_started,
                    "vpn_ranges": self.vpn.ranges, "vpn_updated": int(self.vpn.updated),
                    "lookup_failures": self.vpn.lookup_failures}
        ident = str(req.get("id") or "").upper() or None
        ip = str(req.get("ip") or "") or None
        machine = str(req.get("machine") or "") or None
        name = clean_name(req.get("name") or ident or ip or "")
        if op == "disconnect":
            n = self.disconnect(ident, None if ident else ip)
            log.info("admin: disconnected %s (%s, %s)", name, ident, ip)
            self.event("admin", "was disconnected by the server's owner", ident, name)
            return {"ok": True, "msg": "Disconnected %s." % name if n else "%s wasn't connected." % name}
        if op == "ban":
            if not ident and not ip and not machine:
                return {"ok": False, "msg": "Nothing to ban."}
            if Store.find(self.store.bans, ip, ident, machine) is None:
                self.store.bans.append({"ip": ip or "", "id": ident or "", "machine": machine or "", "name": name,
                                        "when": int(time.time()), "reason": str(req.get("reason", ""))[:100]})
                self.store.allowed = [a for a in self.store.allowed if Store.find([a], ip, ident) is None]
                self.store.save()
            self.disconnect(ident, ip, machine)
            log.info("admin: banned %s (%s, %s, %s)", name, ident, ip, machine)
            self.event("admin", "was banned", ident, name)
            return {"ok": True, "msg": "Banned %s." % name}
        if op == "unban":
            before = len(self.store.bans)
            self.store.bans = [b for b in self.store.bans      # (an ID may name a computer too)
                               if Store.find([b], ip, ident, machine or ident) is None]
            self.store.save()
            log.info("admin: unbanned %s", name)
            self.event("admin", "was unbanned", ident, name)
            return {"ok": True, "msg": "Unbanned %s." % name if len(self.store.bans) < before
                    else "%s wasn't banned." % name}
        if op == "allow":
            if Store.find(self.store.allowed, ip, ident) is None:
                self.store.allowed.append({"ip": ip or "", "id": ident or "", "name": name, "when": int(time.time())})
                self.store.save()
            log.info("admin: let in %s (%s, %s) despite the VPN check", name, ident, ip)
            self.event("admin", "may play despite the VPN check", ident, name)
            return {"ok": True, "msg": "%s can play now, VPN or not." % name}
        if op == "unallow":
            self.store.allowed = [a for a in self.store.allowed if Store.find([a], ip, ident) is None]
            self.store.save()
            return {"ok": True, "msg": "%s goes through the VPN check again." % name}
        if op == "note":
            p = self.book.players.get(ident or "")
            if p is None:
                return {"ok": False, "msg": "No such player."}
            p["note"] = "".join(ch for ch in str(req.get("note", "")) if ch.isprintable() or ch == "\n")[:500]
            self.book.dirty = True
            return {"ok": True, "msg": "Note saved."}
        if op == "forget_player":
            if self.book.players.pop(ident or "", None) is None:
                return {"ok": False, "msg": "No such player."}
            self.book.dirty = True
            log.info("admin: forgot %s", ident)
            return {"ok": True, "msg": "Forgot %s." % name}
        if op == "set":
            for key in self.store.settings:
                if key in req:
                    self.store.settings[key] = bool(req[key])
                    log.info("admin: %s = %s", key, self.store.settings[key])
            self.store.save()
            return {"ok": True, "settings": self.store.settings}
        return {"ok": False, "msg": "Unknown request."}

    async def admin_handle(self, reader, writer):
        try:
            while True:
                line = await reader.readline()
                if not line:
                    break
                try:
                    reply = self.admin(json.loads(line.decode("utf-8", "replace")))
                except Exception as e:
                    reply = {"ok": False, "msg": "Bad request: %s" % e}
                writer.write((json.dumps(reply) + "\n").encode("utf-8"))
                await writer.drain()
        except Exception:
            pass
        finally:
            writer.close()

    # -----------------------------------------------------------------------------------------
    # The dashboard (a web page on 127.0.0.1, reached through an SSH tunnel)

    def games_now(self):
        """Games waiting for players and games being played."""
        games = {}
        for game in self.games.values():
            games[id(game)] = game
        for c in self.everyone:
            if c.game is not None and not c.closed:
                games[id(c.game)] = c.game
        out = []
        for game in games.values():
            out.append({"code": game.code, "mode": MODE_NAMES.get(game.mode, "?"), "public": game.public,
                        "started": game.started, "players": game.players,
                        "age": int(time.monotonic() - game.created),
                        "host": {"id": game.host.id, "name": game.host.name},
                        "guests": [{"id": g[0], "name": g[1]} for g in game.guests]})
        out.sort(key=lambda g: g["age"])
        return out

    def dashboard(self):
        status = self.admin({"op": "status"})
        online = {}
        for c in self.everyone:
            if c.id and not c.closed and c.machine:
                online[c.id] = c.machine
        status["online_machines"] = online
        status["games"] = self.games_now()
        status["book"] = list(self.book.players.values())
        status["events"] = list(self.events)[::-1]
        status["history"] = list(self.history)
        status["now"] = int(time.time())
        status["accounts"] = self.accounts.rows()[:2000]
        ids = set(self.book.players) | {c.id for c in self.everyone if c.id}
        status["pictures"] = {i: self.pictures.pv(i) for i in ids if self.pictures.pv(i)}
        status["cards"] = {i: self.pictures.card(i) for i in ids if self.pictures.card(i)}
        boards = []
        for key, board in self.leaderboard.boards.items():
            mkey, difficulty, mode = key.split("|")
            boards.append({"key": key, "mansion": board.get("mansion", ""), "difficulty": int(difficulty),
                           "mode": mode, "count": len(board["records"]), "records": board["records"][:5]})
        boards.sort(key=lambda b: -max([r.get("when", 0) for r in b["records"]] or [0]))
        status["boards"] = boards[:60]
        return status

    WEB_OPS = ("disconnect", "ban", "unban", "allow", "unallow", "set", "note", "forget_player",
               "forget", "unpicture", "unrecord")

    async def web_handle(self, reader, writer):
        """One request per connection. Only for pages asked for as localhost (so a web page
        elsewhere can't reach it through the owner's browser), and changes only with the
        dashboard's own header (which a page elsewhere can't send without asking first)."""

        def answer(code, kind, body, extra="", cache="no-store"):
            if isinstance(body, str):
                body = body.encode("utf-8")
            head = ("HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nCache-Control: %s\r\n"
                    "X-Frame-Options: DENY\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
                    "Connection: close\r\n%s\r\n" % (code, kind, len(body), cache, extra))
            writer.write(head.encode("latin-1") + body)

        try:
            head = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), 10)
            lines = head.decode("latin-1").split("\r\n")
            method, path = lines[0].split(" ")[:2]
            headers = {}
            for line in lines[1:]:
                key, _, value = line.partition(":")
                headers[key.strip().lower()] = value.strip()
            host = headers.get("host", "")
            host = host[1:host.find("]")] if host.startswith("[") else host.split(":")[0]
            if host not in ("localhost", "127.0.0.1", "::1"):
                answer("403 Forbidden", "text/plain", "Open it as http://localhost:<port>/")
                return
            length = int(headers.get("content-length", "0") or 0)
            if length > 65536:
                answer("413 Payload Too Large", "text/plain", "Too big")
                return
            body = await asyncio.wait_for(reader.readexactly(length), 10) if length else b""
            path = path.split("?")[0]
            if method == "GET" and path in ("/", "/index.html"):
                try:
                    with open(self.web_page, "rb") as f:
                        page = f.read()
                except OSError:
                    page = ("<!DOCTYPE html><meta charset=utf-8><title>Dashboard</title><body style='font:16px "
                            "sans-serif;background:#111;color:#eee;padding:40px'>The dashboard page isn't on the "
                            "server yet. Run the <b>Update Midnight Mansion Server</b> shortcut once more.")
                answer("200 OK", "text/html; charset=utf-8", page,
                       "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; font-src 'self'; "
                       "style-src 'unsafe-inline'; img-src 'self' data:; connect-src 'self'\r\n")
            elif method == "GET" and path.startswith("/assets/"):
                    # the game's pictures and fonts for the page (server/dashboard/)
                name = path[len("/assets/"):]
                kinds = {"png": "image/png", "jpg": "image/jpeg", "ttf": "font/ttf"}
                kind = kinds.get(name.rsplit(".", 1)[-1]) if ASSET_PATTERN.match(name) else None
                try:
                    with open(os.path.join(self.web_assets, name), "rb") as f:
                        data = f.read() if kind else None
                except OSError:
                    data = None
                if data is None:
                    answer("404 Not Found", "text/plain", "Not found")
                else:
                    answer("200 OK", kind, data, cache="max-age=86400")
            elif method == "GET" and path.startswith("/api/picture/"):
                ident = path[len("/api/picture/"):].upper()
                pv, jpeg = self.pictures.get(ident) if ID_PATTERN.match(ident) else ("", "")
                if jpeg:
                    answer("200 OK", "image/jpeg", base64.b64decode(jpeg))
                else:
                    answer("404 Not Found", "text/plain", "No picture")
            elif method == "GET" and path == "/api/dashboard":
                answer("200 OK", "application/json", json.dumps(self.dashboard(), separators=(",", ":")))
            elif method == "POST" and path == "/api/admin":
                if headers.get("x-mmhd") != "1":
                    answer("403 Forbidden", "text/plain", "Missing header")
                    return
                req = json.loads(body.decode("utf-8", "replace"))
                if not isinstance(req, dict) or req.get("op") not in self.WEB_OPS:
                    reply = {"ok": False, "msg": "Unknown request."}
                else:
                    reply = self.admin(req)
                answer("200 OK", "application/json", json.dumps(reply))
            else:
                answer("404 Not Found", "text/plain", "Not found")
        except Exception:
            pass
        finally:
            try:
                await asyncio.wait_for(writer.drain(), 5)
            except Exception:
                pass
            writer.close()


async def main():
    parser = argparse.ArgumentParser(description="Midnight Mansion HD lobby server")
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=47480)
    parser.add_argument("--motd", default="", help="message shown to players who connect")
    parser.add_argument("--state", default=os.environ.get("STATE_DIRECTORY", "mmhd-state"),
                        help="folder for bans, settings and the VPN lists")
    parser.add_argument("--admin-socket",
                        default=os.path.join(os.environ.get("RUNTIME_DIRECTORY", "."), "admin.sock"),
                        help="where mmhd-admin finds the server")
    parser.add_argument("--web-port", type=int, default=47481,
                        help="the dashboard's port on 127.0.0.1 (0: no dashboard)")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(message)s")
    lobby = Lobby(args.motd, args.state)
    try:        # systemd stops it with SIGTERM: save the player book first
        asyncio.get_running_loop().add_signal_handler(signal.SIGTERM, asyncio.current_task().cancel)
    except (NotImplementedError, RuntimeError):
        pass
    server = await asyncio.start_server(lobby.handle, args.host, args.port, limit=MAX_LINE * 2)
    try:
        os.unlink(args.admin_socket)
    except OSError:
        pass
    old_mask = os.umask(0o077)      # only root and the server's own user may open it
    admin = await asyncio.start_unix_server(lobby.admin_handle, args.admin_socket)
    os.umask(old_mask)
    log.info("Midnight Mansion HD lobby on %s:%d (admin: %s)", args.host, args.port, args.admin_socket)
    web = None
    if args.web_port:
        try:
            web = await asyncio.start_server(lobby.web_handle, "127.0.0.1", args.web_port)
            log.info("dashboard on http://127.0.0.1:%d/ (from a Mac: the Midnight Mansion Dashboard shortcut)",
                     args.web_port)
        except OSError as e:
            log.warning("no dashboard: port %d: %s", args.web_port, e)
    background = [asyncio.ensure_future(lobby.report()), asyncio.ensure_future(lobby.vpn.keep_fresh()),
                  asyncio.ensure_future(lobby.sample()), asyncio.ensure_future(lobby.book.keep_saved())]
    try:
        async with server, admin:
            await server.serve_forever()
    finally:
        lobby.book.save()
        if web is not None:
            web.close()
    del background


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except (KeyboardInterrupt, asyncio.CancelledError):
        pass
