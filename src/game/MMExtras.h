/*
 * MMExtras.h — what this version adds to the original game: the Fun and Extras settings,
 * lifetime statistics (the Trophy Room), the second player, and the artwork/sounds that
 * come with them (the "Game Data Extras" folder, see tools/make_extras.py).
 */
#ifndef MMEXTRAS_H
#define MMEXTRAS_H

#include "MMGame.h"

// ---------------------------------------------------------------------------
// Settings

typedef struct ExtrasSettings {
    // Extras tab
    Boolean arcadeMenu;         ///< title menu centered, arcade-cabinet style
    Boolean smoothRooms;        ///< slide between rooms instead of cutting
    Boolean largeText;          ///< bigger small print (menus, multiplayer, signs)
#ifdef MM_PS3
    Boolean tvSafe;             ///< the picture a little smaller, for a TV that crops its edges
#endif
    Boolean rumble;             ///< controller rumble
    Boolean multiplayerSmoke;   ///< multiplayer: a cloud of smoke where a player dies
    // Fun tab
    Boolean medusaLate;         ///< "Medusa's Late for Work": fast Medusa heads
    Boolean piracyMedusas;      ///< "You Wouldn't Download a Mansion"
    Boolean tooScared;          ///< "I'm Too S-S-Scared": no Medusas, eyeballs, spiders, skeletons
    Boolean myTuba;             ///< "My Tuba!" instead of the laugh when starting a game
    Boolean nineLives;          ///< "Nine-Lived Malone": infinite lives in beaten mansions
    Boolean espresso;           ///< "Jack on Espresso": faster Jack in beaten mansions
    Boolean pinata;             ///< "Jack's Pinata Party": confetti when Jack dies
    Boolean moonGravity;        ///< "Jackie, Watch the Stars": slow falls
    Boolean allSpiders;         ///< "Oops! All Spiders"
    Boolean pitchBlack;         ///< "Pitch Black": only a circle of light around Jack
} ExtrasSettings;

extern ExtrasSettings gExtras;

typedef struct ExtrasOption {
    const char *key;            ///< name in the settings file
    const char *label;          ///< checkbox text
    const char *description;    ///< shown in the box under the options while hovered
    Boolean    *valueP;
} ExtrasOption;

enum { kExtrasTabFun = 0, kExtrasTabExtras = 1 };

/// The options shown on a tab; returns how many.
int  GetExtrasOptions(int tab, const ExtrasOption **optionsP);
void LoadExtrasSettings(void);
void SaveExtrasSettings(void);
#ifdef MM_PS3
float PS3ExtrasTVShrink(void);
void PS3ExtrasTVSizeDialogOpened(void);
void PS3ExtrasTVSizeCancelled(void);
void PS3ExtrasTVSizeNext(SpriteLayerPtr layerP, short buttonIndex);
int  PS3ExtrasTVSizeOption(void);
#endif
void ExtrasSettingsChanged(void);

// MMExtrasUI.c
SpritePtr NewSolidBoxSprite(SpriteLayerPtr layerP, const SWRect *rectP, unsigned short red, unsigned short green,
                            unsigned short blue, unsigned long alpha);
void SetSolidBoxRect(SpritePtr boxP, const SWRect *rectP);
SpritePtr NewFramedBox(SpriteLayerPtr layerP, const SWRect *rectP, short border, unsigned long alpha,
                       SpritePtr *frameP);
short GetExtrasOptionButtonIndex(int tab, int option);
void AddExtrasItemsToOptionsDialog(SpriteLayerPtr layerP, SWRect *dialogRectP, int tab);
void UpdateExtrasOptionDescription(SpriteLayerPtr layerP, int tab);
void AddOptionsPaneTitle(SpriteLayerPtr layerP, SWRect *dialogRectP, const char *title, float scale);
void LayOutTitleScreenButtons(void);
void SmoothTransitionCaptureOldRoom(void);
void SmoothTransitionToNewRoom(int dirH, int dirV);

/// Rows in extras/Screens/titleScreen/buttons_extra.png: the original seven, then Custom
/// Mansions, Random Mansion, Trophy Room, Multiplayer.
#define kNumTitleButtonRows 11
extern Boolean gTitleScreenHasExtraButtons;

/// A file this version adds, e.g. "Sounds/my_tuba.ogg", or NULL if it isn't installed.
const char *GetExtrasFilePath(const char *relativePath);
/// The folder holding pre-installed custom mansions (may not exist).
const char *GetBundledCustomMansionsPath(void);

// ---------------------------------------------------------------------------
// Lifetime statistics (per player profile)

enum {
    kDeathByLava, kDeathByZapper, kDeathByMedusa, kDeathByFall, kDeathBySpider, kDeathBySkeleton,
    kDeathByEyeball, kDeathByCreature, kDeathByOther, kNumDeathCauses
};

typedef struct LifetimeStats {
    char        playerName[256];
    double      pixelsFallen;           ///< hero pixels fallen (room coordinates)
    long        keysTurned;
    long        doorsOpened;
    long        deaths[kNumDeathCauses];
    long        coinsCollected;
    long        gamesStarted;
    long        mansionsBeaten;
    long        secondsPlayed;
    unsigned char looted[3][16];        ///< base mansion n fully looted on difficulty d
    unsigned char beaten[3][16];        ///< base mansion n beaten on difficulty d (also in the profile)
    char        beatenCustom[2048];     ///< names of beaten custom mansions, separated by '\n'
} LifetimeStats;

/// One per player (relay co-op). gActivePlayer is whoever is playing now.
#define kMaxPlayers 4
extern LifetimeStats gStats[kMaxPlayers];
extern short gActivePlayer;

void LoadLifetimeStats(short player, const char *playerName);
void SaveLifetimeStats(short player);
LifetimeStats *ActiveStats(void);

const char *GetDeathCauseName(int cause);
double PixelsToMiles(double pixels);

/// Hooks called by the game.
void StatsNoteDeath(int cause);
void StatsNoteFall(float pixels);
void StatsNoteKeyTurned(void);
void StatsNoteCoin(void);
void StatsNoteGameStarted(void);
void StatsNoteMansionBeaten(void);
void StatsNoteSecondsPlayed(long seconds);
int  DeathCauseForEnemy(SpritePtr enemyP);

/// True if the current player has beaten the mansion being played (any difficulty).
Boolean HasBeatenCurrentMansion(void);
Boolean HasPlayerBeatenCustomMansion(const char *name);
Boolean HasPlayerBeatenCustomMansionStats(LifetimeStats *s, const char *name);
void SaveAllLifetimeStats(void);
/// The standard mansions (Episodes 1 and 2), not counting the Hint House.
#define kNumBaseMansions 10

// ---------------------------------------------------------------------------
// Fun tab hooks

/// Called for each sprite record as a room loads. Returns false to leave it out; may change it.
Boolean ExtrasFilterRoomSprite(SPRTRecord *recP);
/// Called once a room has finished loading.
void ExtrasRoomLoaded(void);
/// Called every game frame while playing.
void ExtrasGameFrame(void);
/// Called when the hero dies.
void ExtrasHeroDied(SpritePtr heroP);
/// Called when the hero is about to lose a life. Returns true if the life is kept.
Boolean ExtrasKeepLife(void);
float ExtrasWalkSpeedFactor(void);
float ExtrasFallGravityFactor(void);
Boolean ExtrasFallsAreSafe(void);
float ExtrasMedusaSpeedFactor(void);
/// The sound played when starting a new game from the title screen.
void ExtrasPlayNewGameSound(void);

// Extra sounds (indexes after the original sounds)
enum { kExtraSoundMyTuba = 0, kExtraSoundDice, kExtraSoundBell, kNumExtraSounds };
void MMPlayExtraSound(int which);
short GetExtraSoundIndex(int which);

// ---------------------------------------------------------------------------
// Controllers (MMController.c)

void InitControllers(void);
Boolean HandleControllerEvent(SDL_Event *event);
void ControllerFrame(void);
void ControllerReleaseAll(void);
Boolean IsControllerConnected(void);
int  GetNumControllers(void);
Boolean ControllerSlotConnected(int slot);     ///< controller slot (0 = controller 1) has one plugged in
/// Light tap, heavy door rumble, sharp jolt.
enum { kRumbleTap, kRumbleHeavy, kRumbleJolt };
void Rumble(int kind);
/// Virtual cursor for menus driven by a controller: true while it replaces the mouse.
Boolean ControllerOverridesMouse(SWPoint *pointP, Boolean *buttonP);
/// Keyboard-like menu input from the controller, for screens that read keys.
enum { kPadUp = 1, kPadDown = 2, kPadLeft = 4, kPadRight = 8, kPadAccept = 16, kPadBack = 32, kPadAlt = 64,
       kPadAlt2 = 128, kPadPageUp = 256, kPadPageDown = 512 };
/// Menu buttons pressed since the last call (each press reported once).
int  TakeControllerMenuPresses(void);
SpritePtr GetControllerFocusSprite(void);
void ControllerSetListMode(Boolean on);
void ExtrasPostDraw(SpriteWorldPtr w);
/// Set while the game renders something it keeps (a room's background texture).
extern Boolean gSuppressExtrasOverlay;
/// Set when X (Square) is pressed in a menu; screens with a secondary action clear it.
extern Boolean gControllerMenuAlt;
extern Boolean gControllerMenuAlt2;
extern int gControllerTabStep;     // Y (Triangle) in a menu

// Multiplayer (MMMultiplayer.c)
int  GetNumPlayers(void);
Boolean IsMultiplayerGame(void);
Boolean IsRelayGame(void);
void SetMultiplayerPlayers(int numPlayers, char profiles[][64], const int *characters, Boolean split);
/// Co-op on one computer: each player's controls (kSplitInput...); only theirs plays their turn.
void SetMultiplayerInputs(const int *inputs);
int  GetPlayerInput(int player);
Boolean IsLocalRelayGame(void);
void MultiplayerSplitPlayerStarting(int player);
void MultiplayerSplitEnded(void);
int  GetActivePlayer(void);
/// The characters. Each place has its own (player 1 Jack, 2 Clover, 3 Ember, 4 Frost: Jack's sprites
/// recoloured); some places may also choose an optional character (today: Henry, for player 2 in a
/// 2-player game). The numbers are saved and sent over the network: add new ones at the end.
enum { kCharacterJack, kCharacterClover, kCharacterEmber, kCharacterFrost, kCharacterHenry, kNumCharacters };
enum { kNumPlaceCharacters = 4 };       ///< one per place, in place order
int  PlaceCharacterChoices(int player, int numPlayers, int *choices);
int  ResolvePlaceCharacter(int player, int numPlayers, int wanted);
int  GetPreferredCharacter(void);
void SetPreferredCharacter(int character);
const char *GetCharacterSpriteFolder(int character);
const char *GetCharacterName(int player);
const char *GetCharacterNameByIndex(int character);
int  GetPlayerCharacter(int player);
void SetPlayerCharacter(int player, int character);
const char *GetPlayerProfileName(int player);
const char *GetPlayerDisplayName(int player);
const float *GetCharacterColor(int character);
void SetSinglePlayer(void);
enum { kMultiplayerCancelled = 0, kMultiplayerNewGame = 1, kMultiplayerJoined = 2, kMultiplayerNoMansion = 3 };
int  DoMultiplayerSetupDialog(void);
int  MultiplayerConnect(int netMode, Boolean host, const char *address);
int  MultiplayerConnectOnline(int netMode, Boolean host, Boolean isPublic, const char *code, const char *hostID);
void ShowMissingMansionMessage(void);
// The multiplayer screen (MMMultiplayerScreen.c)
void EnterMultiplayerScreen(void);
void TitleScreenWatchInvites(void);
void GameLog(const char *format, ...);    ///< a line in the log, with the time (multiplayer events)
void DoPlayersDialog(void);
void TitleScreenStopWatchingInvites(void);
void EnterMultiplayerScreenAgain(void);
void HandleMultiplayerScreenCallback(void);
Boolean IsMultiplayerScreenActive(void);
SDL_JoystickID ControllerLastPadID(void);
// The Controllers menu (MMController.c and MMDialogs.c): which controller runs the menus (and
// plays alone), and the buttons for play. Menus keep A / Cross to choose and B / Circle to go back;
// Start always pauses.
enum { kPadActionJump, kPadActionAction, kPadActionMap, kPadActionJumpLeft, kPadActionJumpRight,
       kNumPadActions };
void LoadControllerSettings(void);
void SaveControllerSettings(void);
void ControllerSettingsSnapshot(void *buffer, size_t size, Boolean restore);
size_t ControllerSettingsSize(void);
int  ControllerMenuPad(void);                   ///< 0 any controller, 1-4 that one
void ControllerSetMenuPad(int pad);
int  ControllerActionButton(int action, int which);     ///< SDL button, -1 none (which: 0 or 1)
void ControllerBindButton(int action, int button);
void ControllerResetButtons(void);
const char *ControllerButtonName(int button);
const char *ControllerPadName(int pad);          ///< "Xbox Wireless Controller", "" if none
Uint32 ControllerLastActivity(int pad);         ///< SDL_GetTicks of its last button or stick move
void ControllerIdentify(int pad);
void ControllerCaptureButtons(Boolean on);
int  ControllerTakeCapturedButton(void);        ///< -1 none yet
Boolean KeyboardDrivesHero(void);
void ControllerTurnChanged(void);
void DoControllersDialog(void);
SpritePtr AddKeyBoxButtonToLayer(SpriteLayerPtr layerP, const char *label, short index, short left, short top,
                                 short width, short height);
void MultiplayerGameStarted(void);
void MultiplayerGameEnded(void);
void MultiplayerNextTurn(void);
int  MultiplayerPlayersRemaining(void);
Boolean MultiplayerPlayerIsGone(int player);
void MultiplayerPlayerLeft(int player);     ///< every computer, at the same frame (MMNet.c)
void MultiplayerNoteWebVictim(SpritePtr spiderP);
SpritePtr NewWebTrappedHeroForSpider(SpritePtr spiderP);
void GetLootSplitText(char *text, size_t size);
void MultiplayerDrawStatusBar(SpriteWorldPtr w);
void MultiplayerDrawPlayArea(SpriteWorldPtr w);

// Split screen (MMSplit.c)
enum { kSplitModeNone, kSplitModeCoop, kSplitModeRace };
/// Who plays with what. Pads are counted in the order the controllers were connected.
enum { kSplitInputKeyboard, kSplitInputKeyboardLeft, kSplitInputPad1, kSplitInputPad2, kSplitInputPad3,
       kSplitInputPad4, kNumSplitInputs };
typedef struct SplitOtherPlayer {
    int     player;
    short   room;               ///< level number
    float   x, y;
    short   frame;
    Boolean flipped;
    float   scaleW, scaleH;
    Boolean visible;
} SplitOtherPlayer;
void SplitConfigure(int mode, int numPlayers, const int *inputs);
void SplitConfigureNetworkRace(int localPlayer, int numPlayers);
void SplitConfigureNetworkGame(int mode, int localPlayer, int numPlayers);
void SplitCancel(void);
Boolean SplitScreenPending(void);
Boolean SplitScreenActive(void);
int  SplitScreenMode(void);
int  SplitCurrentPlayer(void);
void SplitScreenBegin(short levelNumber);
void SplitRunFrame(void);
Boolean SplitPumpPlayerEvents(void);
Boolean SplitPauseMenuIsOpen(void);
Boolean SplitPostEvent(const SDL_Event *e);
Boolean SplitGiveOSTime(void);
Boolean SplitTakeGameEnd(void);
void SplitNoteDeath(void);
int  SplitGetOtherPlayers(SplitOtherPlayer *others, int max);
void SplitDrawOtherPlayers(SpriteWorldPtr w);
void SplitSaveTeam(void);
int  SplitContinueSave(const char *path);

// Split screen co-op: what one player does happens in everyone's game (MMCoopSync.c)
void CoopSyncShareState(void (*share)(void *, size_t));
void CoopSyncReset(void);
Boolean CoopShieldsPerPlayer(void);
void CoopShieldPickedUp(void);
void CoopGiveTeamShields(void);
void CoopShowSaveStatue(void);
void CoopSyncApply(void);
void CoopPostLeverPulled(SpritePtr leverP);
void CoopPostSwitchPressed(SpritePtr switchP);
void CoopPostDoorUnlocked(SpritePtr doorP);
void CoopPostEnemyKilled(SpritePtr enemyP);
void CoopPostPlatformFalling(SpritePtr platformP);
// Arcade Split Screen: everyone in a room sees the same room (MMRoomSync.c)
void RoomSyncShareState(void (*share)(void *, size_t));
void RoomSyncReset(void);
void RoomSyncFrameBegin(void);
void RoomSyncBeforeFrame(void);
void RoomSyncAfterFrame(void);
short GetMapPlayerLevel(void);
SpritePtr GetCharacterHeroMaster(int character);
int  ControllerIndexForInstanceID(SDL_JoystickID id);
Boolean DebugVirtualPadKey(const SDL_Event *event);

// Two computers (MMNet.c)
enum { kNetModeRelay = 0, kNetModeRace = 1, kNetModeArcade = 2 };
/// Split screen's machinery on several computers (the race, Arcade Split Screen): where a
/// player is and how they're doing (sent every frame).
typedef struct NetRaceState {
    short   room, mapRoom;
    float   x, y, scaleW, scaleH;
    short   frame;
    Boolean flipped, visible;
    Uint8   status;             ///< kSplitPlayer... (MMSplit.c): starting, playing, finished, out
    Uint8   deaths, place;
    Uint32  elapsedMs;
    short   runningRoom;        ///< Arcade: the room their game is running, -1 none
    Uint32  roomMs;             ///< Arcade: how long they've been running it
} NetRaceState;
Boolean NetArcadeActive(void);
/// Arcade Split Screen on several computers: what one player did to the team's game, and the
/// room snapshots (MMCoopSync.c, MMRoomSync.c).
void NetSendTeamOps(const Uint8 *ops, int length);
void NetSendRoomSnapshot(const Uint8 *data, int length);
void CoopSyncReceiveOps(int from, const Uint8 *ops, int length);
void RoomSyncReceive(int from, const Uint8 *data, int length);
void CoopSyncNetFrame(Boolean playing);
enum { kCoopOpObjectAdd = 1, kCoopOpObjectRemove, kCoopOpDoOnceAdd, kCoopOpDoOnceRemove, kCoopOpRoom,
       kCoopOpLitRoom, kCoopOpMapRoom };
void CoopNoteArrayChange(int op, long value);
void RoomSyncSetRemotePlayer(int player, short room, Uint32 roomMs);
void RoomSyncNetFrame(void);
Uint32 RoomSyncLocalRoomMs(int player);
short RoomSyncLocalRoom(int player);
/// Little-endian numbers in messages (the PS3 is big-endian).
void NetPutU16(Uint8 *p, Uint16 v);
void NetPutU32(Uint8 *p, Uint32 v);
void NetPutF32(Uint8 *p, float v);
void NetPutF64(Uint8 *p, double v);
Uint16 NetGetU16(const Uint8 *p);
Uint32 NetGetU32(const Uint8 *p);
float NetGetF32(const Uint8 *p);
double NetGetF64(const Uint8 *p);
/// A game found on the local network.
typedef struct NetFoundGame {
    char    hostName[64];
    char    address[64];
    int     mode;
    int     character;
    Uint32  token;
    Uint32  lastSeen;
    int     numPlayers;         ///< in the host's waiting room so far
} NetFoundGame;
Boolean NetRaceActive(void);
int  NetMode(void);
void NetSetMode(int mode);
Boolean NetJoinGameAt(const char *address);
void NetRaceSendState(const NetRaceState *st);
Boolean NetRaceGetState(int player, NetRaceState *st, Boolean *goneP);
void NetRacePump(void);
int  NetNumPlayers(void);
const char *NetPlayerName(int player);
const char *NetPlayerID(int player);
int  NetPlayerCharacter(int player);
Boolean NetPlayerLeft(int player);
int  NetMissingMansionPlayer(void);
void MultiplayerSetNetworkPlayers(void);
void NetBrowseStart(void);
void NetBrowseStop(void);
int  NetBrowseGames(NetFoundGame *games, int max);
Boolean NetBrowsing(void);
const char *NetMissingMansion(void);
const char *NetPeerMissingMansion(void);
void MultiplayerSetUpNetworkRace(void);      ///< the race or Arcade Split Screen (NetMode)
Boolean NetHostGameOnline(Boolean isPublic);
Boolean NetJoinGameOnline(const char *code, const char *hostID);
Boolean NetIsOnline(void);
void NetSendChat(const char *text);

// Playing over the internet: IDs, friends, the lobby server (MMOnline.c)
#define kMaxOnlineGames     24
#define kMaxOnlineFriends   64
typedef struct OnlineGame {
    char    code[32];
    char    hostName[64];
    char    hostID[16];
    int     mode;               ///< kNetModeRelay, kNetModeRace or kNetModeArcade
    Boolean isPublic, isFriend;
    int     character;
    int     numPlayers;         ///< in the host's waiting room so far
} OnlineGame;
typedef struct OnlineInvite {      ///< a host asking this player into their game
    char    code[32];
    char    hostName[64];
    char    hostID[16];
    int     mode;
    char    save[48];           ///< the team save it continues ("" for a new game)
} OnlineInvite;
typedef struct OnlineFriend {
    char    id[16];
    char    name[64];
    Uint32  lastPlayed;
} OnlineFriend;
typedef struct OnlineFriendStatus {
    char    id[16];
    char    name[64];
    char    code[32];           ///< the game they are hosting, if any
    Boolean online;
    char    pv[16];             ///< their picture's version on the lobby ("" none)
    int     level, beaten;      ///< their card (lobbies from before pictures: 0)
} OnlineFriendStatus;
const char *OnlineProfileID(const char *profile);
const char *OnlineMyID(void);
const char *OnlineMachineID(void);
const char *OnlineNewMachineID(void);
Boolean OnlineUseMachineID(const char *typed);
int  OnlineGetFriends(OnlineFriend *out, int max);
int  OnlineGetRecentPlayers(OnlineFriend *out, int max);
Boolean OnlineIsFriend(const char *id);
Boolean OnlineNormalizeID(const char *typed, char *out);
Boolean OnlineSetProfileID(const char *profile, const char *typed);  ///< moving to another computer: the ID it had there
Boolean OnlineAddFriend(const char *id, const char *name);
void OnlineRemoveFriend(const char *id);
void OnlineNoteRecentPlayer(const char *id, const char *name);
const char *OnlineLobbyAddress(void);
void OnlineSetLobbyAddress(const char *address);
void OnlineConnect(void);
void OnlineDisconnect(void);
void OnlinePoll(void);
void OnlineBrowse(Boolean on);
void OnlineHost(int mode, Boolean isPublic, int character);
void OnlineJoin(const char *code, const char *hostID);
int  OnlineTakePairedSocket(Uint8 *leftover, int *leftoverLen, int max);
Boolean OnlineNextIncoming(char *ticket, size_t size);
int  OnlineAttach(const char *ticket, Uint8 *leftover, int *leftoverLen, int max);
void OnlineStartHostedGame(void);
Boolean OnlineIsConnecting(void);
Boolean OnlineIsReady(void);
Boolean OnlineFailed(void);
Boolean OnlineIsPaired(void);
Boolean OnlineListArrived(void);
const char *OnlineError(void);
const char *OnlineMessageOfTheDay(void);
const char *OnlineHostedCode(void);
const char *OnlinePeerID(void);
const char *OnlinePeerName(void);
void OnlineClearError(void);
int  OnlineGetGames(OnlineGame *out, int max);
int  LiveWaitTypedDigit(void);                                   ///< a waiting dialog's poll: 1-9 typed (MMDialogs.c)
void OnlineInvitePlayer(const char *id, const char *saveName);  ///< hosting: ask them in
int  OnlineGetInvites(OnlineInvite *out, int max);              ///< who has asked this player in
Boolean OnlineFriendStatusFor(const char *id, OnlineFriendStatus *out);
void OnlineSendLine(const char *line);                          ///< to the lobby, when connected
Boolean OnlineLobbyHasPictures(void);

/// Players' pictures (MMPictures.c): 100x100, any photo cropped; shared through the lobby.
#define kPictureSize 100
typedef struct PictureImage {
    int     w, h;
    Uint8  *rgba;
} PictureImage;
Boolean PictureIsImageFile(const char *name);
Boolean PictureLoadFile(const char *path, PictureImage *img, char *why, size_t whySize);
void    PictureFree(PictureImage *img);
Boolean PictureRotate(PictureImage *img);
void    PictureCrop(const PictureImage *img, float left, float top, float side, Uint8 *out, int size);
Boolean PictureSaveOwn(const char *id, const Uint8 *rgba);
Boolean PictureWriteJPEG(const char *path, const Uint8 *rgba, int w, int h, int quality);
void    PictureRemoveOwn(const char *id);
Boolean PictureHasFile(const char *id);
Boolean PictureIsOwnPicture(const char *id);        ///< a picture of their own (not the character)
Boolean PictureUploadPending(const char *id);
unsigned int PictureTexture(const char *id);        ///< a GL texture: their picture or their character
unsigned int PictureMakeTexture(const Uint8 *rgba, int w, int h);
int     PictureDefaultCharacter(const char *id);
void    PictureNoteVersion(const char *id, const char *pv);
void    PicturesLobbyWelcome(Boolean hasPictures);
void    PicturesPoll(const char *myID, void (*send)(const char *line));
void    PicturesReceived(const char *id, const char *pv, const char *base64);
void    PicturesUploadAnswer(const char *myID, const char *pv, const char *why);
const char *PicturesUploadError(void);
void    PicturesForgetTextures(void);
void    PictureRoundCorners(Uint8 *rgba, int size, float radius);
/// The friends screen (MMFriendsScreen.c).
void    DoFriendsScreen(void);
Boolean RunFriendsScreen(Boolean canJoin, char *joinCode, size_t size);
int     PlayerLevel(const LifetimeStats *s);

/// The online leaderboard (MMOnline.c sends and fetches, MMLeaderboard.c decides and shows).
#define kOnlineBoardSize 10
typedef struct OnlineRecord {
    char    mansion[64];
    char    mkey[17];           ///< a hash of the mansion's rooms (LeaderboardMansionKey)
    int     difficulty;         ///< 0 Easy, 1 Normal, 2 Hard
    const char *mode;           ///< "solo", "coop", "arcade", "race"
    long    score, seconds;
    int     secrets;            ///< percent
    int     numPlayers;
    char    players[kMaxPlayers][64];
    char    build[32];
} OnlineRecord;
typedef struct OnlineRecordLine {
    char    players[kMaxPlayers][32];
    int     numPlayers;
    long    score, seconds;
    int     secrets;
} OnlineRecordLine;
typedef struct OnlineBoard {
    char    mode[8];
    int     count;
    OnlineRecordLine lines[kOnlineBoardSize];
} OnlineBoard;
int     OnlineSendRecord(const OnlineRecord *r, char *why, size_t whySize);
void    LeaderboardNewGame(void);
void    LeaderboardContinuedGame(void);
void    LeaderboardNoteCheat(void);
const char *LeaderboardWhyNot(void);
const char *LeaderboardMansionKey(void);
const char *LeaderboardKnownKey(const char *mansion);
void    LeaderboardMansionBeaten(char *line, size_t size);
void    LeaderboardShowRecords(const char *mansion, int difficulty);     // (MMRecordsScreen.c)
extern Boolean gOpenOnlineRecords;                                     // (HighScores.c)
int     OnlineGetRecords(const char *mansion, const char *mkey, int difficulty, OnlineBoard *boards, int max,
                         char *why, size_t whySize);
void OnlineShareState(void (*share)(void *, size_t));

// Chat with the other computer's player (MMChat.c)
#define kChatMaxLength 120
void ChatNoteGameStarting(char names[][64], int numPlayers, int localPlayer, Boolean online);
void ChatReceived(const char *name, const char *text, int player);
void ChatNotice(const char *text);
Boolean ChatAvailable(void);
Boolean ChatIsTyping(void);
Boolean ChatHandleEvent(const SDL_Event *event);
void ChatDraw(float x, float bottom, float width, float size, float pixelsPerUnit);
void ChatDrawInWorld(SpriteWorldPtr w);
const char *ChatHint(void);
void ChatShareState(void (*share)(void *, size_t));

// Multiplayer saves, kept for the group that played (MMMultiSave.c)
enum { kMultiSaveCoop = 0, kMultiSaveArcade = 1 };
typedef struct MultiSaveInfo {
    char    path[1500];
    char    name[256];
    char    mansion[256];
    Uint32  savedAt;
    int     numPlayers;
    char    ids[kMaxPlayers][16];
    char    names[kMaxPlayers][64];
    int     characters[kMaxPlayers];
    long    loot[kMaxPlayers];
    char    turnID[16];
} MultiSaveInfo;
const char *MultiSaveFolderForCurrentGame(int mode);
Boolean MultiSaveNewestWithPlayer(int mode, const char *id, MultiSaveInfo *out);
Boolean MultiSaveWrite(int mode, const char *saveName);
int  MultiSaveList(int mode, char ids[][16], int count, MultiSaveInfo *out, int max);
int  MultiSaveListForCurrentGroup(int mode, MultiSaveInfo *out, int max);
Boolean MultiSaveReadInfo(const char *path, MultiSaveInfo *info);
// Arcade Split Screen team saves: one checked file (MMTeamSave.c)
#define kTeamSaveExtension ".mmteam"
typedef struct TeamSave {
    char    name[128];
    char    mansion[256];
    Uint32  savedAt;
    int     numPlayers;
    char    ids[kMaxPlayers][16];
    char    names[kMaxPlayers][64];
    int     characters[kMaxPlayers];
    Uint8  *team;               ///< the team's game, as a save file holds it
    int     teamLength;
    Uint8  *parts[kMaxPlayers]; ///< each player's part (where they are, their lives), by ids[]
    int     partLengths[kMaxPlayers];
} TeamSave;
Uint8 *TeamSaveCapture(Boolean part, int *lengthOut);
Boolean MultiSaveLoadTeam(const char *path, TeamSave *t);   ///< a team save, or an older one
Uint8 *TeamSaveEncode(const TeamSave *t, int *lengthOut);
Boolean TeamSaveDecode(const Uint8 *data, int length, TeamSave *t, Boolean infoOnly);
Boolean TeamSaveRead(const char *path, TeamSave *t, Boolean infoOnly);
Boolean TeamSaveWriteBytes(const char *path, const Uint8 *data, int length);
Boolean TeamSaveStore(const char *folder, const TeamSave *t);
void TeamSaveFree(TeamSave *t);
void TeamSaveNewName(const char *folder, char *name, size_t size);
void TeamSaveDescribeGroup(TeamSave *t, char ids[][16], int numPlayers);
const Uint8 *TeamSavePart(const TeamSave *t, const char *id, int *lengthOut);
// several computers
enum { kMsgSaveRequest = 15, kMsgSaveCollect = 16, kMsgSaveData = 17, kMsgSaveAck = 18, kMsgSaveDone = 19 };
void TeamSaveNetRequest(void);
void TeamSaveNetFrame(void);
void TeamSaveNetMessage(int type, int from, const Uint8 *p, int length);
Boolean TeamSaveNetSendContinue(const char *path);
const char *TeamSaveNetContinuePath(void);
void TeamSaveNetReset(void);
void TeamSaveNetForgetContinue(void);
void NetSendSaveMessage(int type, const void *payload, int length);
void SplitShowTeamSaveNotice(const char *text, Boolean ok);
Boolean MultiSaveStoreReceived(int mode, const char *saveName, const Uint8 *data, int length, const Uint8 *sidecar,
                               int sidecarLength, char *pathOut, size_t size);
void MultiSaveDescribe(const MultiSaveInfo *info, char *text, size_t size);
long GetPlayerLoot(int player);
int  MultiplayerContinueSave(const char *path);
void MultiplayerReleaseCharacterSprites(void);
void MultiplayerMansionOpened(void);
void NetSetContinueSave(const char *path);
const char *NetContinuedSavePath(void);
const char *NetLastSaveName(void);
#define kNetEventPlayerLeft 0x70     ///< + player (0-3): they left, taken out at this frame everywhere
#define kNetEventDebugKill  0x7e     ///< the F6 testing key (MM_DEBUG_CHEATS), sent like a replay event
Boolean NetGameActive(void);
Boolean NetIsConnected(void);
Boolean NetIsFollower(void);
int  NetLocalPlayer(void);
Boolean NetPump(void);
Boolean NetPlayedTogether(void);
Boolean MapOrPauseMustWait(Boolean pause);   ///< several computers, mid-frame: later (MidnightMansion.c)
Boolean InSharedGameFrame(void);             ///< several computers, mid-frame (MidnightMansion.c)
void RenderRoomForPicture(short levelNumber, void (*take)(short levelNumber));
void MapNoteSharedRoom(void);                ///< several computers: a picture of the room for the map (GameMap.c)
extern Boolean gTakingMapPicture;            ///< a room's picture for the map is being drawn (GameMap.c)
void    NetDebugNote(const char *format, ...);    ///< testing aid: a line in the checksum dump  ///< a game on several computers (also once the others have gone)
void    NetCrashNote(void);                      ///< the game is going down: the network logs to the disk
void    NetKeepAlive(void);
enum { kStatusPlaying = 0, kStatusInOptions = 1, kStatusPaused = 2 };
void    NetSetStatus(Uint8 status);     ///< in Options, paused...: the others see it while they wait
Uint8   NetPlayerStatus(int player);     ///< often, even in dialogs: "still here" to the others, and sends what's waiting
Boolean NetHostGame(void);
Boolean NetJoinGame(void);
Boolean NetClientWaitForStart(void);
void NetGameStarted(void);
void NetSeedRandom(void);
Boolean NetPlayerHasBeatenMansion(int player);
void NetEndSession(void);
void NetRecordEvent(char event, Boolean isDown);
Boolean NetMustWait(void);
void NetRedrawWhileWaiting(void);
Boolean NetIsWaitingLong(void);
void NetFrameBegin(void);
void NetTurnChanged(void);
void NetSendSaveChoice(Boolean save);
Boolean NetWaitForSaveChoice(void);
void NetPeerLeftDuringGame(void);
void NetAskToLeave(void);

// Screens added by this version (MMDialogs.c)
Boolean DoTextEntryDialog(const char *prompt, char *text, int maxLen);
Boolean RunWaitDialog(const char *title, const char *message, Boolean (*poll)(void *), void *context);
Boolean RunLiveWaitDialog(const char *title, void (*message)(char *, size_t, void *), int (*poll)(void *),
                          Boolean (*canStart)(void *), void *context);
int  DoSimpleChoiceDialog(const char *title, const char **choices, int count, int selected);
Boolean DoChooseOtherPlayerDialog(const char *title, char exclude[][64], int numExclude, char *nameOut,
                                  size_t size);
int  MMDoRandomMansionDialog(void);
void MMDoTrophyRoom(void);

// Mansion pictures (MMMansionPictures.c)
void MansionPictureKey(const char *mansion, char *key, size_t size);
const char *MansionPicturePath(const char *mansion);
const char *SavePicturePath(const char *savePath);
void MansionPicturesGameStarted(short levelNumber);
void MansionPicturesBetweenFrames(void);
void MansionPicturesSaveMade(const char *savePath);

// Choosing a mansion to play together (MMMansionChooser.c)
enum { kChoseNothing, kChoseStandard, kChoseCustom, kChoseSave };
typedef struct MansionChoice {
    int     kind;
    short   standard;           ///< kChoseStandard: its number (GetMansionNameFromIndex)
    int     difficulty;         ///< (0 Easy, 1 Normal, 2 Hard)
    char    custom[256];        ///< kChoseCustom: its name
    MultiSaveInfo save;         ///< kChoseSave
} MansionChoice;
#define kMansionChooserCustomOnly (-2)  ///< (saveMode: the title screen's Custom Mansions)
Boolean RunMansionChooser(int saveMode, MansionChoice *choice);

#endif
