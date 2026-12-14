# Handoff: where the work stands (2026-12-14)

For the next Claude session on this repository. Read `CLAUDE.md` first (rules: never the owner's
real name, credit Thom Yorke / UncleAcid1 and Vern Jensen, commits as `Claude <noreply@anthropic.com>`,
"with the new options off the game plays exactly as the original").

**Branch:** `claude/sharp-pasteur-at2grn` (it holds everything from `claude/deterministic-netplay`
plus the work below). All of it is pushed. The owner's priority is **Arcade Split Screen online**.

## Done in the last session (newest first)

- `f14c98f5` Fixes from Thom's online Arcade test report: dialogs hide the results text (it
  covered the name keyboard); no death penalty in Arcade, one shared team time on a win; the
  status bar isn't rebuilt while the map is open; Zzz kept out of map pictures; online, keys the
  player bound themselves aren't remapped as left-keyboard controls. **Options > Options >
  "Players & Friends..."** (players in this game to add as friends; friends online/offline).
  `GameLog()` (in `MMNet.c`): timestamped lines for joins, leaves, rooms and keepers, team
  items/events, saves, deaths, finishes.
- `97f76d6d` Invitations and moving a player's code: Friends > "Use my code from another
  computer..."; hosting online lists online friends (press their number to invite); the
  host's newest team save's players are invited at once (`MultiSaveNewestWithPlayer`); the
  title screen listens to the lobby and asks "Ann invited you to ... Join?". Server op `invite`.
- `025131f8` Arcade Split Screen: a picked-up shield gives every player one, each uses their
  own (keys stay shared); the save statue is shared (local `SHARE`, network op `kOpPedestal`).
  Testing aid: with `MM_DEBUG_CHEATS`, Shift+F5/F6 (F7/F8...) picks up / uses up a shield.
- Earlier: Options in the Arcade pause menu, the test version with crash logs
  (`make_dmg.sh test`), net-play map pictures, guests' keys/controllers online.

## Tested

- Shields: local split (2 players) and online through a local lobby (Ann + Bob): counts right.
- Invites: Bob on the title screen saw Ann's invitation, accepted, and joined her online
  Arcade game.
- Arcade online series (lag proxy, random keys, tour): 2-1, 3-1, 4-0 clean (same team state on
  every computer). **3-2 was not**: the host's team log stopped at 210 s while the others went
  on (g1 then differed). Possibly the machine was overloaded (4 cores, up to 7 games running);
  rerun alone with `trial2.sh` (it takes a gdb backtrace of a computer whose team log stops).

## Not yet tested (do these)

- The `f14c98f5` fixes, one by one (high-score name keyboard, team time, map + item change on
  the other computer, Zzz, a custom key on W/A/S/D online).
- Players & Friends: open it in an online game (the in-game player should now be listed:
  the list uses `NetIsConnected()`); add a friend; status online/offline.
- The shared save statue with both players in the room.
- The team-save auto-invite (needs a real team save of that mode).
- Both players in the same room online (levers, enemies, platforms: `MMRoomSync.c`), controllers
  online, chat, continuing a team save online, more than two players on real networks.

## Next work, in order

1. **Online leaderboard** (Thom's request): lightweight, through the lobby server
   (`server/mmhd_lobby.py`, JSON lines). A finished game's record (mansion, difficulty, score,
   time, secrets %, players) is sent and shown to all, e.g. on the High Scores screen.
   **Disabled when cheats were used** (`gDidCheat`, any `MM_DEBUG_*` testing aid such as
   `MM_DEBUG_CHEATS`/`MM_DEBUG_LIVES`) **or the game is tampered with** (e.g. a checksum of the
   mansion data and the program build; custom mansions keyed by a hash of their file). The
   server should validate ranges and rate-limit; store in its state directory.
2. Rerun the 3-2 Arcade trial on an idle machine and find the host stall, if any.
3. The rest of the old plan: leaving mid-game (Arcade: a killed guest or host), hardening the
   online system, custom mansion browser, speed.

## For the owner (Thom)

- **Update the lobby server** (Mac shortcut "server update") so invitations work online.
- Open questions: should a window losing focus still pause its player in online Arcade games
  (the other Claude advised keeping it)?

## Testing harness notes

Scripts lived in the old session's scratchpad (gone with it): `run1.sh` (one game, own HOME and
Xvfb display), `trial.sh` (lag proxies, random keys, compare logs). Lessons: start Xvfb with
`9>&-` inside a `flock`ed script (else Xvfb holds the lock forever); `trial.sh` deletes
`home-*` and kills `pid-*` in its folder, so do manual tests in another folder; xdotool keys
right after a game starts can be lost; `xdotool key shift+F5` needs `windowfocus` first (not
`--window`); a local lobby: `python3 server/mmhd_lobby.py --port 47610 --state <dir>
--admin-socket <dir>/admin.sock`, games with `MM_LOBBY=127.0.0.1:47610`,
`MM_DEBUG_NET=host-online:2` / `join-online:<ID>`, IDs preset in `Player IDs.txt`
(`ID<TAB>profile`) and friends in `Friends/<ID>.txt` (`friend<TAB>ID<TAB>name`).
