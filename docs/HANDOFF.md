# Handoff: where the work stands (2026-12-14)

For the next Claude session on this repository. Read `CLAUDE.md` first (rules: never the owner's
real name, credit Thom Yorke / UncleAcid1 and Vern Jensen, commits as `Claude <noreply@anthropic.com>`,
"with the new options off the game plays exactly as the original").

**Branch:** `claude/sweet-bell-85o86u` (everything from `claude/sharp-pasteur-at2grn` plus the
session below). All of it is pushed. The owner's priority is **Arcade Split Screen online**.

## Latest session (2026-12-14, fifth part)

Done, newest first (all pushed on `claude/sweet-bell-85o86u`):

- **A first Windows version** (`18b488ce`): MinGW-w64 cross-build
  (`platform/windows/mingw-w64.cmake`), a GitHub Actions job that uploads a zip (exe, SDL2.dll,
  Game Data, Game Data Extras). Winsock shims in `src/windows/WinNet.{h,c}` (macros over
  `socket`/`connect`/`select`/`getifaddrs`...; `windows.h` is never included in game files, its
  names clash: `GetObject`, `DrawText`, `FillRect`...), Fibers in `MMCoroutine.c`, MinGW's
  `__data_start__`/`__bss_end__` in `MMSplit.c`, `MMIsFileInFolder` where `d_type` is missing,
  sign texts named `00128 "Name".txt` renamed `00128.txt` (quotes are illegal on Windows,
  and the game never found them anyway), a log + crash handler in `%APPDATA%\ActionSoft\Midnight Mansion\`. **Never run**: Wine
  crashes in wineserver in cloud containers. The owner tests it in CrossOver.
- **PS3 speed** (`dcf359f4`): a desktop profile shows the game itself is cheap (~0.3 ms a
  split-screen frame); the PS3 can't be measured here, so its log now has a per-frame timing
  line, and `MM_PS3_PIPELINE=1` (opt-in) overlaps the PPU and RSX by a frame. Ask the owner for
  a log with and without it before making it the default.
- **Host-to-guest fuzzing**: a proxy mutating and injecting messages between a real host and an
  ASan/UBSan guest, 10 sessions (seeds 1-10) in all three modes: no sanitizer reports. It found that a guest
  accepted a new start or player list mid-game; now ignored after the start.
- **Online accounts by computer ID** (`Accounts` in `server/mmhd_lobby.py`, `accounts.json`):
  a friend code belongs to the first computer that used it (others are refused, older games
  told to update); Get a New ID sends `"forget"` with the old ID (kept in `Machine ID.txt` until
  welcomed) and the account is erased; "Use My Old Computer's ID" (`OnlineUseMachineID`) for a
  move; mmhd-admin's 5 Computers list (F forget, B ban), `computers`/`forget`/`ban-computer`,
  bans by computer. Tested with a local lobby and two game homes: refusal shown on Players &
  Friends, the move by typing the old ID, Get a New ID erasing the old account, restart
  persistence, bans. Known gap: a friend code that was never used from 1.2 can be claimed first
  by whoever types it (the owner can `forget` that computer).
- **The computer's ID** (`OnlineMachineID` / `OnlineNewMachineID` in `MMOnline.c`): random
  `XXXX-XXXX-XXXX` (0-9, A-Z), made once, kept in `Machine ID.txt` (PS3: the save folder, since
  `SDL_GetPrefPath` is the Saves folder there). Both hellos send `"machine"` (protocol stays 1).
  The server keeps it per connection (`MACHINE_PATTERN`, 1-64 of `A-Za-z0-9_.:-`) and shows it
  only in `mmhd-admin` (a line under the Players and Turned away lists, a column in
  `mmhd-admin list`). "This computer's ID" on the Players & Friends profile card shows it, with
  **Get a New ID** after a warning. Tested with a local lobby: two profiles on one computer send
  the same ID, another computer its own, a new ID reaches the lobby at once, bad/missing values
  are treated as none, the dashboard line shows. The server doesn't yet *use* the ID to remember
  players (accounts): that's the next step the owner asked for.
- **Hardening**: names, IDs and file names from the network are checked (`CopyText`/`CopyID`
  in `MMNet.c`, team-save file names, save folders), the continued-save block is bounds-checked;
  fuzzed guest -> host for 90 s under ASan with no finding (`netfuzz.py` in an old scratchpad).
- **Leaving mid-game** (network Arcade and Ghost Race): the others play on; notices go in the
  chat bar ("Ann (the host) left the game", "Cat is out of reach: the host linked you"); a save
  statue after the host left saves on this computer. Tested on LAN with 2 and 3 players.
- **Custom Mansions** (File > Open Custom Mansion) uses the picture cards (beaten / not yet).

Still not tested: RPCS3 (its hosts are blocked here), host -> guest fuzzing, the older list below.

## Previous session (2026-12-14, fourth part)

Done, newest first (all pushed on `claude/sweet-bell-85o86u`):

- **Online records in the game** (`MMRecordsScreen.c`, `LeaderboardShowRecords`): from the High
  Scores screen (line under the table / R / Triangle-Y) and Choose a Mansion (R / Square-X on a
  card). Asks the lobby on a thread (the PS3 asks in the loop once "Asking..." was drawn).
  Sending fixes: the guest's "the host sends it" and Arcade's "arcade" board are remembered at
  game start (the session and split screen have ended by Mansion Complete); a continued save
  can send again. Tested with a local lobby: boards/tabs/difficulties/no lobby, a LAN co-op win
  (host sent, guest's line right) and an Arcade Split Screen win (filed as arcade). Ghost Race
  doesn't send records yet (its tab shows only when the lobby has some).
- **Mansion pictures** for all 11 mansions and 88 bundled custom mansions in
  `extras/Mansion Pictures/` (1.8 MB), made by `tools/make_mansion_pictures.sh [only-missing]`
  (testing aids `MM_DEBUG_CUSTOM=<name>`, `MM_DEBUG_MANSION_PICTURES=<dir>`,
  `MM_DEBUG_QUIT_AFTER_PICTURE=1`). The PS3 package includes them.
- **Choose a Mansion** (`MMMansionChooser.c`): picture cards, the group's saves first, wheel /
  keys / controller scrolling. Tested on LAN (choose Falcon Manor Easy: both computers start).
- **Multiplayer > Online > Friends** opens Players & Friends; Join there joins (tested online).
- **Players & Friends polish**: focus ring for keys/controllers, page arrows, "Moved from
  another computer?" link, Played With messages. The drawing kit moved to `MMUIKit.inc`.
- Characters tested online: player 2 is green Clover on both screens.

Not done / not tested:
- **RPCS3**: this session's network blocks the RPCS3 and PS3 firmware hosts, so the PS3 screens
  (Players & Friends, USB photo picker, Choose a Mansion, Online records) were only built, not
  run. The `.pkg` builds. The owner (or a session with those hosts allowed) should check them.
- **Save pictures** (a picture of the room next to each multiplayer save, `MansionPicturesSaveMade`):
  not seen yet (needs a save statue in a network game).
- The older "Not yet tested" list below still stands.

## Previous session (2026-12-14, third part)

Done, newest first (commits on `claude/sweet-bell-85o86u`):

- **Online room sync** (`MMRoomSync.c`), the owner's reports "extending/wall platforms way out of
  sync" and "blocks/enemies jitter back and forth and rubber-band when entering and leaving a
  room". Three causes, each measured with a lag proxy (60±40 ms):
  - The "in step" check (`InHistory`) ignored which way a sprite was going: a platform sliding
    out of a wall and back passes every spot twice, so one half a trip off was never corrected.
    Idle test, Falcon Manor room 18694: platforms 19-25 px apart -> 3.7 px (what's left is the
    network delay: the guest runs a few frames behind the keeper).
  - A remote player's time in a room was re-estimated from every message, and the delay varies:
    with two players who came in about a second apart (`kSameKeeperMs`) the room changed hands
    every frame or two on the guest (187 changes in one minute), and each handover corrected the
    room back and forth. The first estimate now stays (`kResinceMs`).
  - Tried and taken back: letting a player who steps out and straight back in keep their time
    in the room. Their game reloads the room from its start, so their copy then ruled the room
    and pulled the player who stayed back to the start positions (measured: eyeballs 234 px
    apart). The player who stayed keeps the room, as before.
  - Testing aid `MM_DEBUG_ROOMSYNC_TRACE=<file>` writes, every frame, the wall-clock time and each
    synced sprite's place; two computers' files (same machine) compare at the same instants.
- **Players & Friends during a game** (split screen's pause menu > Options): it drew twice too big
  each way and the mouse missed (it assumed the menus' 1280x960 world; a game's is 640x480 below
  the score bar). Now fitted into what shows, centred; the mouse goes through the same transform.
  Testing aid `MM_DEBUG_SPLIT_FRIENDS=1`.
- **Music in multiplayer Options**: the split pause menu pauses the music, so the Music button
  turned it on instead of off, and closing the menu resumed music that was off. Softer music now
  changes the volume at once (Cancel puts it back). Not heard here (no audio in the cloud).
- **Held keys after the pause menu**: a direction held when Escape opened split screen's pause
  menu stayed held after it closed. Each local game now lets go of everything.
- **Characters**: players 2-4 are **Clover** (green), **Ember** (orange-red) and **Frost**
  (white), names, colours and trails to match. **Henry Malone** is optional for player 2 in a
  2-player game only (Multiplayer screen: click player 2's character); his work-in-progress art
  ships from `extras/Sprites/henry/` (poses not drawn yet still show Jack). The host's roster
  decides (`ResolvePlaceCharacter`), so every computer agrees; `PlaceCharacterChoices` is where
  the owner's planned extra characters go (he plans 3 more: 6 choices for players 2-4).
  Testing aid `MM_DEBUG_CHARACTER_2=4`.
- **Recolour fix**: the hats took Jack's bright hair tips and the shirts his eyes
  (`tools/recolor_players.py`).

## Previous session (2026-12-14, second part): what was done

Newest first. Commits on `claude/sharp-pasteur-at2grn`:

- **Players & Friends redesign + player pictures (WORK IN PROGRESS, compiles, NOT YET RUN).**
  Owner's request: "redo the UI for the friends list and make it actually interesting, add
  option for uploading 100x100 icons (any photo and crop; on PS3 select photos on a flash
  drive). Fitting for the game, high quality, early-2010s Facebook game vibe."
  - `src/game/MMFriendsScreen.c` (new): a GL-drawn modal screen (design space 1280x960, same
    approach as `MMMultiplayerScreen.c`). Pages:
    - Friends: a profile card (tilted "polaroid" picture, gold level star, stats, friend code
      ticket with Copy, Change/Remove Picture), tabs Friends / Played With, 4x2 grid of friend
      cards (picture, online dot, level, Join / Invite / Add Friend, an x to remove with an
      in-screen confirm), "+ Add a Friend" card (asks for a code with `DoTextEntryDialog`),
      pages, toasts.
    - Picker: newest-first grid of photos from ~/Pictures, Desktop, Downloads (PS3:
      `/dev_usb000-007` and `/dev_hdd0/photo`), thumbnails decoded on a thread (PS3: one a
      frame), a drop zone (SDL_DROPFILE).
    - Crop: drag the square, wheel/slider/+- zoom, Rotate, live 100x100 preview as a friend
      card, Save.
    - Input: mouse, keys, and the controller, which moves between targets by direction. Pad:
      A/Cross choose, B/Circle back, Y/Triangle tab or rotate, X/Square picture, L1/R1 pages
      or zoom.
    - `DoPlayersDialog` (Options > Players & Friends) now calls `DoFriendsScreen()`.
      `RunFriendsScreen(canJoin, code, size)` returns a friend's game code to join, for the
      Multiplayer screen. That hook-up is NOT done yet: its Friends view (`kViewFriends`) is
      still the old list.
  - `src/game/MMPictures.c` (new):
    - Loading uses stb_image with EXIF orientation, shrinks to 1600 px, and converts HEIC with
      `sips` on the Mac.
    - Crop does 4x4 supersampling; saving writes a JPEG of at most 7000 bytes with
      `third_party/stb/stb_image_write.h` (added, v1.19, public domain).
    - Storage: `<AppSupport>/Pictures/<ID>.jpg` plus `<ID>.pv` ("pending" / "remove" / the
      lobby's version).
    - Textures are cached per ID with rounded corners. Players without a picture get a default
      portrait (their character's head from sprite sheet 00128, frame 68, on a glow of its
      colour; the character is picked from a hash of the ID).
  - Lobby protocol (`MMOnline.c`, `server/mmhd_lobby.py`):
    - The welcome has `"pictures": 1`; the client only sends pictures when it's there.
    - The hello carries `"card": {"level", "beaten"}`.
    - New requests: `picture_set` (base64 JPEG), `picture_remove`, and `pictures_get`
      (up to 8 ids; one `picture` answer each).
    - The friend status in `games` gains `pv`, `level` and `beaten`.
    - The server keeps `state/pictures/<ID>.jpg` and `pictures.json`, rate-limits, and checks
      the JPEG markers. `MAX_LINE` is now 16384.
    - `mmhd-admin unpicture <ID>` takes a picture down.
  - `PlayerLevel()`: 1 + sqrt(xp/120), with xp from lifetime stats (coins, mansions x400, keys,
    doors, games, time).
- **Online Arcade room sync smoothed** (commit e2abfaee, tested). The guest's jitter, vine
  trouble and phantom fish hits had three causes:
  - **The keeper choice drifted.** It used frame counts, which drift between computers. It now
    uses milliseconds.
  - **Snapshots lacked speed.** They now carry sprite speed (`vertMoveDelta`) and frame range.
  - **Late snapshots dragged sprites back.** A sprite the guest had in exactly that state
    within the last 30 frames is now left alone, and a late snapshot never puts an enemy on
    the local hero.
  - Also: online fish keep one look; net version is now 7.
  - Measured in a fish room with 60±40 ms lag: corrections went from about 100 per 5 s
    (20–60 px) to 2–10, and the keeper no longer flips. Testing aids:
    `MM_DEBUG_ROOMSYNC_LOG`, `MM_DEBUG_ROOMSYNC_ALWAYS`.
  - Note: `MM_DEBUG_AUTOSTART=1` is **Falcon Manor**; its start room has no moving sprites;
    room 17899 has 6 fish.
- **Online leaderboard: sending works** (a55fd4ed). The records are not yet shown in the game
  (`LeaderboardShowRecords` is declared, not written).
- **Online Arcade freeze fixed** (97c731e0).

## Next work, in order

1. **Run and polish the Friends screen** under Xvfb:
   - Open it via Options > Players & Friends.
   - Check that the design coordinates match (mouse hit areas, layout at 1280x960).
   - Screenshot every page; check text fits; check default portraits look right (frame 68
     crop).
   - Test the picker with photos in `$HOME/Pictures`, the crop, the save, and the upload to a
     local lobby (`server/mmhd_lobby.py --state ...`).
   - Check that a second instance sees the picture as a friend.
   - Test drag-and-drop if possible, and controller navigation.
   - Fix what's broken; aim for high visual quality.
2. Make the Multiplayer screen's Friends view open `RunFriendsScreen(true, ...)` and join the
   returned code (see `FriendChosen` / `StartNetworkGame(kRowFriend, ...)`). Show pictures in
   other places too (lobby rows, Arcade name tags) if it fits.
3. **Redo the multiplayer "Choose a mansion" screen.** Owner's words: "super messed up and
   overlaps; refine it and make it pretty with imagery". Today it's a `DoSimpleChoiceDialog` text
   list in `StartNetworkGame` (`src/game/MMMultiplayerScreen.c`, ~line 795): "A mansion from the
   game", "A custom mansion", and "Continue <save> (<detail>)" lines that run over each other.
   Wanted:
   - A proper scrollable screen in the same style as the Friends screen (reuse its drawing kit).
   - Each mansion shown as a picture of its **first room**, taken like the in-game map takes
     room pictures (`UpdateCurRoomPreviewInMapCache` / `TakeSharedRoomPicture` in `GameMap.c`;
     render offscreen and cache to a file per mansion and difficulty).
   - A border around each picture and the mansion's name beside it.
   - Each **save** from these sessions listed with its own picture (the room it was saved in),
     name, players and date, and **only the saves made by this same set of players**
     (`MultiSaveListForCurrentGroup`; `MultiSaveInfo` has ids/names/characters).
   - Easy to read, nothing overlapping; mouse wheel, keys and controller scroll it.
4. PS3 build (`docker ... make -f platform/ps3/Makefile`) and RPCS3 check of the screen and the
   USB picker. The PS3's GL layer supports QUADS/TRIANGLES, RGBA textures, glTexSubImage2D and
   glRotatef.
5. Leaderboard: write `LeaderboardShowRecords` (e.g. on the High Scores screen), test sending
   from a co-op/Arcade game as host, and document it in docs/EXTRAS.md and ONLINE.md.
6. Untested handoff items below, then the old plan (leaving mid-game, hardening, custom mansion
   browser, speed).

(Items 1-6 are done; speed and Windows done as far as a cloud session can (see above); what's left: RPCS3 / real PS3 and CrossOver checks.)

## For the owner (Thom), when this is released

- Both computers need the new build (net version 7).
- **Update the lobby server** ("server update" shortcut) for invites, the leaderboard,
  pictures and the computer IDs on the dashboard.
- Pictures are visible to friends and fellow players. Remove an unfit one with
  `mmhd-admin unpicture <ID>`.

## Earlier sessions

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
  every computer), and 4-1, 4-2 too. **3-2 froze a computer, twice**: see the next section.

## A reproducible freeze in online Arcade (most important)

The 3-player Arcade trial on mansion 2 with random-key seed 232 froze one computer **twice**
(the host the first time, guest g1 the second; the others then saw it as having left). The
second time a gdb backtrace was taken while it was stuck, just after that player's 33rd death
(log: "Bob goes to room 16900", "Bob died in room 16900"):

```
#0 BlinkingSpriteFrameProc        SpriteFrameProcs.c:263
#1 SWProcessSpriteAt              swx/SpriteWorld.c:1075
#2 SWProcessSpriteLayer           swx/SpriteWorld.c:999
#3 SWProcessStartedFrame / SWProcessSpriteWorld
#5 RunAnimationCoreInFrame        MidnightMansion.c:1559
#8 PlayerMain                     MMSplit.c:1185 (a split-screen coroutine)
```

Nothing there loops by itself (`SWAddSprite` refuses a sprite that's already in a layer), so
the layer's sprite list probably loops: a sprite freed or re-linked while still in a layer
(dead-hero layer, the blinking respawned hero), so `nextSpriteP` never reaches NULL. Suspects:
the code added for Arcade that moves or rebuilds hero sprites (`MMRoomSync.c` room snapshots,
`RoomSyncIsHeroLayer`, the puppets of other players in `MMSplit.c`), deaths and respawns in a
room another player keeps. Next steps: a cycle check in `SWProcessSpriteLayer` (count past,
say, 10000 sprites: log the layer and break; test builds could abort with a backtrace), then
rerun the trial (`MODE=2 SEED=232 TOUR=150`, 3 players, mansion 2, 300 s, with the lag
proxies) until it happens, and find who links the sprite twice.

## Tested on 2026-12-14 (online Arcade Split Screen, 2 players, local lobby + 60±40 ms lag)

- High-score name keyboard: the results text is hidden behind it (fixed).
- Team time: one time on both computers (0:23, 0:29, 2:15 in three games), also when both
  players finished within a fraction of a second (each computer's log said "place 1" for its
  own player, but the results agree).
- Map open while the other player picks up a shield: the map's title stays clean; the shield
  shows in the status bar once the map closes.
- Not yet confirmed: Zzz kept out of map pictures (the hero didn't visibly fall asleep in the
  test), custom W/A/S/D key online, Players & Friends, shared save statue, auto-invite.
- The online leaderboard is not started yet.

## Not yet tested (do these)

- The `f14c98f5` fixes, one by one (high-score name keyboard, team time, map + item change on
  the other computer, Zzz, a custom key on W/A/S/D online).
- Players & Friends: open it in an online game (the in-game player should now be listed:
  the list uses `NetIsConnected()`); add a friend; status online/offline.
- The shared save statue with both players in the room.
- The team-save auto-invite (needs a real team save of that mode).
- Both players in the same room online (levers, enemies, platforms: `MMRoomSync.c`), controllers
  online, chat, continuing a team save online, more than two players on real networks.

## Next work (older list)

1. **Online leaderboard** (Thom's request): lightweight, through the lobby server
   (`server/mmhd_lobby.py`, JSON lines). A finished game's record (mansion, difficulty, score,
   time, secrets %, players) is sent and shown to all, e.g. on the High Scores screen.
   **Disabled when cheats were used** (`gDidCheat`, any `MM_DEBUG_*` testing aid such as
   `MM_DEBUG_CHEATS`/`MM_DEBUG_LIVES`) **or the game is tampered with** (e.g. a checksum of the
   mansion data and the program build; custom mansions keyed by a hash of their file). The
   server should validate ranges and rate-limit; store in its state directory.
2. (The freeze above comes first, before the leaderboard if time is short.)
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
