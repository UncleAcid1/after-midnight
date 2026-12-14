# Changelog

## After Midnight 1.2

Controllers and multiplayer: a Controllers menu, each player's own controls, and Arcade Split
Screen kept in step, on the network and with team saves you can trust. Players & Friends with
pictures, invitations, a picture-card mansion chooser, characters for players 2-4, and an online
leaderboard.

### Players and friends
- **Players & Friends** (Options, or Multiplayer → Online → Friends): your profile card with your
  own picture (a photo cropped to a square, shared through the lobby), level and mansions
  beaten; friends with their pictures, online or hosting, with a **Join** button that goes
  straight into their game; the people you played with; adding a friend by code. Works with the
  mouse, keys and controllers, and during a game.
- **Invitations**: a host online invites friends from the waiting screen; the invitation shows
  on their main menu. A host with a team save invites its players at once.
- **Moving computers**: "Moved from another computer?" takes your old friend code, with your
  friends and team saves.
- **This computer's ID and online accounts**: a random ID made once per computer (not from
  hardware serial numbers), sent to the lobby with every profile's hello; only the server's
  owner sees it. The lobby remembers each computer as an account, and a friend code can only be
  used online from its own computer, so nobody can pretend to be you. "This computer's ID" on
  the profile card shows it, makes a new one (after warning that the lobby's account is erased)
  or takes your old computer's ID when you move. `mmhd-admin` lists computers, forgets and bans
  them.
- **Characters**: players 2-4 are Clover, Ember and Frost (recoloured Jacks), on every screen
  and computer. In 2-player games player 2 can play Henry instead.

### Choose a Mansion
- The host of a game on the network or online chooses from **cards with a picture of each
  mansion's first room**: the game's 11 mansions (with the difficulty), the custom mansions, and
  first, this group's own saves (with a picture of where they were left off, who played and
  when). Only saves made by exactly these players are shown. It scrolls with the mouse wheel,
  keys and controllers. Pictures of the bundled mansions come with the game; a new custom
  mansion's picture is taken the first time it's played.

### Online leaderboard
- A beaten mansion's record (score, time, secrets, players) goes to the lobby server, and the
  Mansion Complete screen says the place you got, or why it wasn't sent: only games played as
  shipped count (no cheats, testing aids or Fun settings that change how the game plays). Alone,
  together and Arcade each have a board, per mansion and difficulty; in a game on several
  computers the host sends it.
- **Online records** on the High Scores screen (the line under the table, R, or Triangle / Y)
  and on Choose a Mansion (R, or Square / X, on a card): the top 10 of each board.

### Controllers
- **Controllers menu** (Options → Controls → Controllers..., and in the Multiplayer lobby): every
  controller plugged in, by name, lighting up while it's used so you can tell them apart; which
  one runs the menus and plays alone (controller 1 unless you choose another, or any); the
  buttons for jump, action, map, jump left and jump right; rumble.
- The other controllers no longer move the menus.
- Multiplayer lobby: **Add a player** asks for their controls (the keyboard, or a controller by
  name), then their profile; each player's controls can be changed in every kind of game. A
  spare controller pressing A no longer adds a player.

### Multiplayer
- **Co-op on one computer**: only the controls of the player whose turn it is play (and
  rumble); players can pass one controller round.
- **Arcade Split Screen**: everyone in a room sees the same room. Platforms, falling blocks,
  trap doors, enemies and zappers no longer drift apart between the players' views (a player
  stood on a platform in their view and floated in another's): the player who has been in the
  room longest keeps it for the others.
- **Arcade Split Screen on the local network and online**, one player per computer, like Co-op
  and Ghost Race: the team's progress, score and items are shared, and so are the rooms. Save
  statues save the team's game on every computer, and the host can continue it later (Choose a
  mansion lists the group's saves): everyone comes back where they were. The host makes each
  save from everyone's part and every computer checks and keeps a copy; if a computer doesn't
  answer, the message says whose part or copy is missing.
- **Team saves are one checked file** (`.mmteam`), on one computer too: written whole or not at
  all, and a damaged one isn't offered. Older Arcade Split Screen saves still load.
- Joining with a player profile that's already in the game (one copied from another computer)
  is refused with a message, instead of the two players' saves overwriting each other.
- Saved games read the same on a PS3 and a computer (three room lists were written in the
  computer's own byte order). A PS3's saved games from 1.1 keep everything except which rooms
  the map had shown.
- A game saved after loading a saved game could record no mansion, so it couldn't be loaded
  again (the mansion's name was copied onto itself).
- Split screen: a player on a controller can close a sign (it stayed open).
- Ghost Race and Arcade Split Screen: save statues work (lives back, and you come back there),
  instead of cutting the animation short; they no longer restart the music.
- Ghost Race between a PS3 and a computer: the ghosts were drawn in the wrong places (the
  computers wrote numbers in different byte orders). Network version 5: everyone needs this
  version to play together.
- Online Arcade Split Screen: no more freezing (sprite times from the other computer's clock);
  moving blocks, enemies and wall platforms stay in step instead of jittering and
  rubber-banding at doorways. Network version 7: everyone needs this version to play together.
- Multiplayer: a direction held when Escape opened the pause menu no longer stays held.
- Multiplayer Options: Music off stays off, and Softer music is heard at once.

## After Midnight 1.1

The PlayStation 3 version: *After Midnight* now also runs on a PS3 with custom firmware (and in
the RPCS3 emulator), and plays together with the Mac and Linux versions.

### PS3
- An installable `.pkg`, built by GitHub Actions on every push, with its own XMB icon, background
  and sound by Thom Yorke. Each mansion is packed into one file, so it installs quickly.
- All the game: the 11 mansions, the 89 bundled custom mansions, Random Mansion, Trophy Room,
  high scores, the on-screen keyboard, the Fun and Extras options. Quit returns to the XMB.
- **Your own custom mansions** from a USB flash drive: a folder named
  `Midnight Mansion HD Custom Mansions` at the top of the drive.
- **Multiplayer**: Arcade Split Screen and Ghost Race for 2–4 players (one controller each), and
  Co-op and Ghost Race on the local network and online, with Macs and PCs too.
- **Picture size** (Options → Extras): Cross makes the picture smaller step by step (3% to 20%),
  for TVs that cut off the edges; a TV set to 4:3 gets the picture across its whole width, and
  **Stretch to fit** (Options) fills the screen. L1 / R1 switch the Options tabs.
- Watching a computer play in relay co-op, the PS3 keeps up instead of falling behind.
- The menus name the PS3's buttons (Cross, Circle, Square, Triangle).
- A log on the USB flash drive (`After Midnight log.txt`) for reporting problems.
- The log shows where each frame's time goes (the game, waiting for the RSX, the swap), and a
  test setting (`MM_PS3_PIPELINE=1`) lets the PS3 make the next frame while the RSX draws.
- See [docs/PS3.md](docs/PS3.md) for installing it, in RPCS3 and on a PS3.

### Windows (first test version)
- A Windows version, built by GitHub Actions on every push (a `.zip` to unzip and run), with
  the whole game, split screen, and LAN and online play with the other versions. Its log is
  `After Midnight log.txt` next to the saves. See [docs/BUILDING.md](docs/BUILDING.md).

### Everywhere
- Relay co-op computes the same game on every computer (the game's own sine, cosine and random
  numbers, the same floating-point rules), and checks once a second that the computers agree:
  if they ever don't, it stops with a message instead of playing on in two different games.
- Controllers: signs close with any button; the map's mansions can be chosen; the Multiplayer
  screen and the Extras checkboxes can be reached; B goes back everywhere; lists start on Okay;
  Y deletes in the player list.
- **Larger text** (Options → Extras): bigger small print on the title and Multiplayer screens and
  for whose turn it is, and signs whose text fills the board.
- Random Mansion: a long name is drawn smaller to stay on the sign.
- Less memory: pictures are no longer kept twice once they are on the graphics card.
- Custom mansions: nine signs in Catacombs, A Deserted Holiday Village and the two Faces
  mansions showed "the text for this sign could not be found" (their files had the text's name
  in quotes after the number); they now show their text, and the files can exist on Windows.
- Network games: once a game has started, a guest ignores a second start or player list from
  the network (found by sending a guest random and broken messages).

## After Midnight 1.0

The first release of *Midnight Mansion HD: After Midnight*, Vern Jensen's *Midnight Mansion HD*
(ActionSoft, 2011) rebuilt to run natively on today's Macs (Apple Silicon and Intel) and on
Linux. With the new options off, it plays exactly as the original did.

### Play together (2–4 players)
- **Co-op**: take turns and share the lives, on one computer, the local network or online.
- **Arcade Split Screen**: everyone at once in their own view of one mansion. Actions count
  for everyone, and every player has their own lives.
- **Ghost Race**: each player gets their own copy of the mansion, and the others show as ghosts.
  Fastest out wins. Playable on one computer, the local network or online.
- **Online**: public and private games through a lobby server, friend codes and friends lists,
  and chat (**T**) logged to `Chat Log.txt`.
- **Saves for the group**: a multiplayer save belongs to exactly the people who played it, and is
  offered when they're together again.
- The multiplayer smoke effect can be turned on or off.

### Play your way
- Game controllers everywhere: menus, play, an on-screen keyboard and rumble.
- **Fun** options: moon gravity, *Oops! All Spiders*, *Pitch Black*, *Jack on Espresso* and more.
- **Extras**: smooth room transitions, a centred main menu.
- **Trophy Room** of lifetime stats, 89 community **custom mansions** included, and
  **Random Mansion**.

### The lobby server
- One Python file that installs as a 24/7 service with `server/install.sh`.
- `mmhd-admin` control screen: who's on, disconnect, ban, and VPN blocking.
- Desktop shortcuts for Mac that open the control screen and update the server.
- See [docs/ONLINE.md](docs/ONLINE.md).

### For Mac
- A disk image to share the game: drag to Applications, over the original game's night sky.
  `platform/macos/make_dmg.sh` (or the **Make After Midnight DMG** shortcut) builds the newest
  code into a fresh one.

### Fixes
- The original's Black Chancery headings (map, high scores) show as intended. A font-cache bug
  had drawn every font in the game's folder as the first one loaded.
- Split screen: signs no longer hide the other players or draw over them, and the map (M) works.
  State no longer goes stale when leaving and re-entering rooms.
- A custom mansion's name no longer stays stuck on screen afterwards, and M no longer
  freezes the game after one.

### Credits
*Midnight Mansion* was created by **Vern Jensen**. *After Midnight* is a project by
**Thom Yorke** ([@UncleAcid1](https://github.com/UncleAcid1)), made possible using
Claude Opus 5.5 and strictly vibe coded. Full credits are in the [README](README.md#credits).
