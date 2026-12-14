# Playing over the internet

Computers on the same network find each other with UDP broadcasts and connect directly
(see EXTRAS.md, Several computers). Over the internet neither works: broadcasts don't leave the
home network, and home routers don't accept connections from outside. So every computer
connects *out* to a small lobby server, which introduces them and then carries their game
(2 to 4 players).

## The lobby server

`server/mmhd_lobby.py`: Python 3.8 or later, no other dependencies, one file.

    python3 server/mmhd_lobby.py --port 47480 --motd "Welcome!"

It needs one TCP port open to the internet (47480 by default). The smallest cloud instance is
plenty: a game sends a few dozen bytes a frame each way, so one server carries many games at
once (each has its own code and its own connections). It keeps only bans, settings and the player book (for the dashboard) on disk; a game
disappears when its host leaves or after three hours without starting.

Players point the game at it in Multiplayer → a game type → Play online... → Lobby server
(saved in `Online.txt` next to the preferences), or with `MM_LOBBY=host:port`. The built-in
default is `kDefaultLobby` in `src/game/MMOnline.c` (the project's server, `129.158.224.129:47480`);
for testing on one computer use `MM_LOBBY=127.0.0.1:47480`.

`server/install.sh` runs it as a systemd service (below): it starts when the machine boots,
restarts three seconds after it stops for any reason (it never gives up), runs as a throwaway
user that can't write anywhere, and may hold 8192 open connections.

## Setting it up on Oracle Cloud (free)

1. Sign up at cloud.oracle.com (a card is asked for to verify you; Always Free resources
   aren't charged). Pick a home region near your players: it can't be changed later.
2. **Compute → Instances → Create instance.** Image: Canonical Ubuntu (22.04 or 24.04). Shape:
   *VM.Standard.E2.1.Micro* (AMD, Always Free) or *VM.Standard.A1.Flex* with 1 OCPU and 6 GB
   (Arm, Always Free; if it says "out of capacity", try again later or use the E2 Micro). Keep
   "Assign a public IPv4 address" on, and download the SSH private key it offers.
3. **Open the port in Oracle's firewall:** on the instance's page click the subnet → its
   *Default Security List* → *Add Ingress Rules*: source CIDR `0.0.0.0/0`, IP protocol TCP,
   destination port `47480`.
4. **Install the server** (from the repository folder on your computer; the instance's public
   IP is on its page):

       scp -i <key file> server/mmhd_lobby.py server/mmhd_admin.py server/dashboard.html server/install.sh ubuntu@<public IP>:
       ssh -i <key file> ubuntu@<public IP> sudo bash install.sh

   (On Windows, `scp` and `ssh` work in PowerShell; on macOS/Linux first `chmod 600 <key file>`.)
   `install.sh` installs it as a service that starts with the server and restarts if it stops,
   and opens the port in the server's own firewall: Oracle's Ubuntu images block every port but
   SSH even when the security list allows it.
5. **Check it from your computer:** `python3 server/check_lobby.py <public IP>`.
6. **Point the game at it:** set `kDefaultLobby` in `src/game/MMOnline.c` to `"<public IP>:47480"`
   and rebuild (or type it in Play online... → Lobby server). A free name from duckdns.org
   pointing at the IP lets you move the server later without a new build.

## Looking after it: mmhd-admin

**From a Mac, with no typing:** run `bash server/mac/make_shortcuts.sh` once from the game's
folder. It makes the shortcuts, in the folder holding the game's folder if that's a folder on
the Desktop, otherwise on the Desktop (`--into <folder>` for elsewhere; they can be moved
later). It remembers the server and the folder in `~/.mmhd-server.conf`, and the shortcuts
find the SSH key by themselves if it moves (on the Desktop, in a folder on it, in Downloads
or Documents):

- **Midnight Mansion Server**: double-click to open the control screen below.
- **Midnight Mansion Dashboard**: double-click to open the dashboard (below) in the web browser.
  Keep its Terminal window open while you use it; closing the window ends the connection.
- **Update Midnight Mansion Server**: double-click after getting a new version of the game's
  folder: it copies the newest server files to the server and reinstalls (bans and settings
  are kept), then refreshes the shortcuts. It uses the newest copy of the folder on the
  Desktop, in Downloads or Documents (and `git pull`s it first if it's a git checkout and git is installed; it never asks for Xcode).

Otherwise, on the server (in the SSH window) type `mmhd-admin`. It's a plain screen that updates every
second:

- **1 Players**: everyone connected: name, player ID, address, country, how long they've been
  on and what they're doing (in the lobby, hosting, waiting for the start, playing).
  **D** disconnects the chosen player (they can come back; their game ends for everyone in it),
  **B** bans them.
- **2 Turned away**: who the server refused lately and why (banned, or a VPN).
  **L** lets a player in anyway (for when the VPN check is wrong about someone), **B** bans.
- **3 Banned**: **U** unbans.
- **4 Let in**: players let in despite the VPN check; **R** puts them through it again.
- **V** turns VPN blocking on or off, **Q** quits. Every action asks "are you sure?" first.

Left/Right (or 1-4) switch lists, Up/Down choose. A ban blocks both the player's address and
their player ID, so a new address or a new profile alone doesn't get them back in. For
scripts: `mmhd-admin list`, `mmhd-admin ban <address or ID>`, `mmhd-admin unban ...`,
`mmhd-admin vpn on|off`, `mmhd-admin unrecord <ID>` (online records). Under the Players list
(and Turned away) is the chosen player's computer ID, with how many profiles are connected from
that computer; `mmhd-admin list` shows it as a column. A ban from these lists bans the computer
too. **5 Computers** lists every computer remembered (newest first): **F** forgets one (erases
its account; its friend codes can be used from any computer again, e.g. for a player whose
computer died), **B** bans it whatever profile or address it uses. From scripts:
`mmhd-admin computers`, `mmhd-admin forget <computer ID>`, `mmhd-admin ban-computer <computer ID>`
(`mmhd-admin unban <computer ID>` lifts it). Bans and settings are kept in `/var/lib/mmhd-lobby/server.json`
across restarts.

### The dashboard

The same in a web browser, with more to see: tiles with how many are online, waiting, playing;
a graph of players online over the last 24 hours; everyone online as cards; the games
waiting and being played, with who's in them; the **friends network** (a graph of who has
whom as a friend: gold lines both ways, dashed one way; drag players around, scroll to zoom,
tick "who played together" for those links too); the **player book**, every player the
server has seen (search by name, ID, address or computer); recent activity; and the Turned
away / Banned / Let in lists. Click any player for their page: every name they've used, ID,
address, country, first and last seen, visits, games played, friends (★ both ways), who
added them, who they played with, other profiles from the same address or computer, your
own notes, and Disconnect / Ban / Let in / Forget (from the player book only). Everything asks "are you sure?" first.

It's dressed in the game's own art: the title screen's sky, moon and logo, the wooden dialog
boards and the game's fonts (`server/dashboard/`, made from the game data by
`tools/make_dashboard_assets.py`). Players show with the picture they chose in the game; those
without one get the same default picture the game gives them (Jack, Clover, Ember or Frost). A player's page also has
their computer (its ID, first and last seen, the other profiles on it), their level and
mansions beaten, and their leaderboard places, with **Ban computer**, **Remove picture** (one
that isn't fit to show) and **Remove records**. Two more panels list every **computer** the
server remembers (Ban, Forget: its friend codes are free again) and the **online
leaderboard**, newest boards first. Games older than the computer ID show "not sent" there.

The player book is kept in `/var/lib/mmhd-lobby/players.json` (up to 20,000 players; the
longest-unseen are forgotten past that). It holds addresses and who's friends with whom:
keep it private. The activity feed and the 24-hour graph start again when the server
restarts.

The dashboard listens on `127.0.0.1:47481` on the server only, so it isn't open to the
internet: the shortcut reaches it through SSH with your key
(`ssh -i <key> -N -L 47481:127.0.0.1:47481 ubuntu@<server>`, then open
`http://localhost:47481/`). It only answers pages opened as localhost, and changes need a
header only the dashboard sends, so other websites can't use it through your browser.
`--web-port 0` turns it off.

### VPN blocking

On by default. A player is turned away, with "Playing through a VPN or proxy isn't allowed
on this server", when their address is:

- in the VPN or data-centre lists of [X4BNet/lists_vpn](https://github.com/X4BNet/lists_vpn)
  (about 55,000 address ranges, downloaded again every day), or
- one that [ip-api.com](https://ip-api.com) says belongs to a proxy, VPN or hosting company
  (asked once a day per address; it also gives the country shown in mmhd-admin; free, up to
  45 questions a minute, which the server stays under).

No VPN check is perfect: a VPN on home-broadband addresses ("residential proxies") gets
through, and once in a while a real player is flagged (some phone networks, iCloud Private
Relay, work networks). They show in **Turned away**; **L** lets them in. If the lists or
ip-api.com can't be reached, players are let in rather than locked out. Addresses on a home
network (192.168..., 10...) are never checked.

### Other protection

Anything that isn't the game (port scanners, web browsers, bots) is dropped without filling
the log. From one address: at most 16 connections at once, 40 new ones a minute, and 4 games
waiting for players; at most 2000 connections in all. A connection sending more than 40
lobby messages in 10 seconds, or a game passing far more data than a game sends, is cut off.
A connection that says nothing goes after 15 minutes (a hosted game after three hours); TCP
keepalives notice a vanished computer within a few minutes, and a game where nobody has sent
anything for 20 minutes ends. The admin socket (`/run/mmhd-lobby/admin.sock`) can only be
opened by root, so only someone logged in to the server with sudo can use mmhd-admin.

The server itself: Oracle's Ubuntu images only accept SSH logins with your key (no
passwords), and only ports 22 and 47480 are open. Keep the key file private.

## Keeping it running

- **Logs:** `journalctl -u mmhd-lobby -f` (games hosted, joined and started; once an hour a
  `status:` line with how many are connected, waiting and playing). journald rotates them.
- **State:** `systemctl status mmhd-lobby`. Restart: `sudo systemctl restart mmhd-lobby`
  (games in progress end; players just host again).
- **Updating:** the **Update Midnight Mansion Server** shortcut, or by hand: copy the new
  `mmhd_lobby.py`, `mmhd_admin.py`, `dashboard.html` and `install.sh` over and run `sudo bash install.sh` again
  (bans and settings are kept).
- **Reboots:** safe at any time; the service and the firewall rule come back by themselves.
  Ubuntu installs security updates on its own (unattended-upgrades) but doesn't reboot for
  them: `sudo reboot` now and then when the login message says one is required.
- **Idle reclamation:** Oracle may reclaim (stop) an Always Free instance whose CPU, network
  and memory stay nearly idle for 7 days, which a quiet lobby is. Upgrade the account to
  **Pay As You Go** (Billing → Upgrade and Manage Payment): Always Free resources stay free,
  and idle instances aren't reclaimed. Set a budget alert (Billing → Budgets, e.g. $1) to be
  told if anything ever costs money.
- **Protocol changes:** the `hello` carries a protocol number (`PROTO` in the server, sent by
  `MMOnline.c`); an older game connecting to a newer lobby is told it's for a different version.

## How it works

A connection starts in lobby mode: one JSON object per line.

| From the game | From the server |
|---|---|
| `hello` (protocol version, the player's ID and name, the computer's ID, after a new ID the old one to forget) | `welcome` (message of the day) |
| `list` (the player's friends' IDs), every 3 s while the list is shown | `games` (public games and friends' private ones, and each friend's status) |
| `host` (game type, public or private, character) | `hosted` (the game's code, `RAVEN-4821`) |
| `join` (a code, or a friend's ID) | to the host: `incoming` (a ticket and who it is) |
| `attach` (the host, on a new connection: the ticket) | `paired` to both sides, or `error` |
| `start` / `cancel` (the host) | `started` / `cancelled` |
| `invite` (the host: a player's ID, and the team save it continues) | in that player's `games`: `invites` (while the game has room) |
| `record` (a beaten mansion: name, its key, difficulty, way of playing, score, time, secrets, players) | `recorded` (its place, 0 if not on the board) or `record_refused` |
| `top` (a mansion's name and key, a difficulty) | `top` (its boards: the best 10 of each way of playing) |

The host's game is the hub, as on a local network: each guest gets a connection of its own to
it. For every joiner the host opens one more connection to the server and `attach`es it with
the ticket; from `paired` on the server only relays bytes between that guest and the host,
unchanged, until one side hangs up. The game stays listed (with how many have joined) until
the host starts it or four are in. The game's own messages (`MMNet.c`: hello, roster, start,
frames, ghost positions, chat...) then run exactly as over a local network, the host passing
each guest's messages on to the others, so relay co-op, ghost races, chat and continuing a
saved game all work online with no special cases.

Private games are listed only to the host's friends (whoever has the host's ID among their
friends); anyone else needs the code. Profile names are shown to strangers, so the server
strips anything unprintable and cuts them to 24 characters. It refuses more than 16
connections from one address and drops a connection that sends an over-long line.

## The online leaderboard

The server keeps the records in `leaderboard.json` in its state folder
(`/var/lib/mmhd-lobby/`): a board for each mansion, difficulty and way of playing (`solo`,
`coop`, `arcade`; `race` is accepted but the game doesn't send races yet), the best 50 of each,
highest score first, then the fastest time. A mansion is known by a key the game makes from its
rooms (16 hex digits), so a changed copy of a mansion has a board of its own; asked by name
without a key, the server shows the key most records were sent with (the mansion as shipped).
Every value is checked (score, time from 5 seconds to 100 hours, secrets 0-100%, 1 to 4
players, "solo" with exactly one), and a player can send at most 6 records in 10 minutes, an
address 30 an hour. The game only sends records from games played as shipped, but a changed
program could send anything: `mmhd-admin unrecord <ID>` takes a player's records off every
board. In the game the records show from the High Scores screen and Choose a Mansion
(`docs/EXTRAS.md`, "Online records"). To try it with a lobby on your own computer,
`MM_DEBUG_LEADERBOARD=1` sends records even with testing aids on.

## Player IDs and friends

Every player profile gets an ID the first time it's needed: 12 characters from an alphabet
without look-alikes, `ABCD-EFGH-JKLM` (`Player IDs.txt`). It's the profile's friend code, and
what multiplayer saves are filed under. Typing a code is forgiving: spaces, dashes, O for 0 and
I or L for 1 are all accepted. Friends and recent players are per profile, in
`Friends/<ID>.txt`. Adding a friend is one-sided (like following): they see your private games
once they add you back. Multiplayer > Online > Friends opens the Players & Friends screen
(`MMFriendsScreen.c`): a friend who hosts has a Join button there, which goes straight into
their game.

**Moving to another computer.** The ID belongs to the profile, so a player keeps theirs: on the
new computer, the "Moved from another computer?" link on the Players & Friends profile card
(Options > Players & Friends, or Multiplayer > Online > Friends) takes the old code. The profile's friends file and team saves are renamed to it; copy the old computer's
`Multiplayer Saves` folder (next to the preferences) across too, and the team's saves carry on
there.

**The computer's ID and accounts.** Each computer also makes a random ID of its own, once
(`XXXX-XXXX-XXXX` from 0-9 and A-Z, in `Machine ID.txt` next to the preferences; on the PS3 in
the game's save folder). It isn't based on any hardware serial number. Every profile on that
computer sends the same one in its hello as `"machine"`: `{"op":"hello","proto":1,"id":"...",
"name":"...","machine":"..."}`. The protocol number stays 1 (an older server ignores the extra
field, an older game just doesn't send it). The server accepts 1-64 characters from letters,
digits and `_ . : -` (anything else counts as none). Only the server's owner sees it, in
`mmhd-admin`; it's never sent to other players, so it works like a password for the computer.

The server remembers each computer as an **account** (`accounts.json` in its state folder):
first and last seen, visits, address and country, and the profiles played on it. **A friend
code belongs to the first computer that uses it**: from any other computer the hello is refused
("This friend code belongs to another computer. Moved computers? ..."), and from an older game
that sends no computer ID, "update the game". So nobody can play as someone else, change their
picture or send records under their name by typing their friend code. A computer unseen for a
year lets its friend codes go. Limits: 24 friend codes per computer, 10 new computers per
address an hour (more still play, but aren't remembered), 200,000 computers (the longest unseen
are forgotten first).

"This computer's ID" on the Players & Friends profile card shows the ID, with:
- **Get a New ID**: it warns first that the lobby then no longer knows the computer and its
  account there is erased (friend codes and saves on the computer stay). The next hello carries
  `"forget":"<the old ID>"` and the server erases that account; the profiles are then remembered
  under the new ID. (The game keeps asking until the lobby has welcomed it.)
- **Use My Old Computer's ID**: for someone who moved computers (with "Moved from another
  computer?" for their friend code): the new computer takes the old one's ID, and both share
  one account. The new computer's own ID is forgotten the same way.

Another copy of the game already running keeps sending the old ID until it restarts. The
server's owner can forget a computer (its friend codes are then free for any computer) or ban
it: see mmhd-admin above.

**Invitations.** A host online invites friends who are online from the waiting screen (each
one's number). When the host has a team save of that game type, its players are invited at
once, so once they're in the host can continue it. An invitation shows on the invited
player's main menu (the title screen listens to the lobby while the profile has friends or
recent players): "Ann invited you to continue "Hint House" together. Join?" Joining goes
straight into the host's game.

## Not done (ideas for later)

- Direct connections (UDP hole punching) to save the relay's round trip; the relay is simple and
  always works, and turn-based co-op doesn't mind the latency.
- Mansion fingerprints in the game list, so games whose mansion you don't have are greyed out
  (today joining one says which mansion to install, as on a local network).
- Downloading a missing custom mansion from the host.
- Reporting/hiding players, an online name separate from the profile name.
- Split screen online (two players on one computer racing two on another).
- Carrying on without a player who left: today, when someone leaves a game on several
  computers, everyone is told who left and the game ends.
