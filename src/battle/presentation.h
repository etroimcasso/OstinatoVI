// What the player sees of a battle over time: the battle's requests played out frame by frame.
//
// The battle asks for things to be shown (battle/battle_requests.h); the presentation plays them
// and tells the battle when it may take its next step. It reads the battle through the view of it in force
// (battle/shown_battle.h): the port's own battle, or the cartridge's battle program once it has taken the battle
// over. Each frame the host ticks the presentation with the requests the battle has made, then ticks the battle
// with what the presentation reports:
//
//     BattlePresentationState shown;
//     const BattlePresentationContext context{.text = cartridge.text,
//                                             .metrics = cartridge.dialogFont.metrics,
//                                             .sheets = cartridge.characterSheets};
//     while (!shown.sceneClosed) {
//         tickBattlePresentation(shown, battle.shown(), battle.takeRequests(), context, confirmPressed);
//         BattleInput input = battleInput(shown);
//         input.playerActions = menu.finishedActions();
//         battle.tick(input);
//     }
//
// The presentation's tick comes first in a frame. The first frame opens the scene before the battle
// takes its first step, so that step reads what the first party member's sheet left past the party's
// records; and a script the battle asks for in its tick starts playing on the next frame.
//
// The state holds what is on screen and nothing about how it is drawn: the message in the window
// at the top and how much of it has appeared, the damage numerals and how far each has bounced,
// the monsters being faded out, the monsters standing, the list of monster names, the pose each
// party member waits in, and each party member's pose counter. The rendering components read it.
//
// A battle script plays one command at a time, in order. A command that shows nothing takes no
// frames and the next one starts in the same frame:
//
//   - a name in the narrow window, or a battle message in the wide one, appears whole and stays up
//     for the message speed's time (a monster's special attack name for 32 frames);
//   - monster dialog appears one letter a frame, then stays up the same time;
//   - a line break scrolls the line shown up and out of the window, a pixel a frame for 16 frames;
//   - a wait in the text pauses it; a key wait holds the text until the player confirms, and the
//     window closes as soon as they do;
//   - damage numerals bounce for 64 frames each; one numeral at a time lets the script carry on
//     after two frames, and every target's numeral at once holds the script until all are gone;
//   - a ready stance, a step back or a pose reset changes a party member's waiting pose at once;
//   - a wait holds the script for its frames, the frame it starts counting as the first; on each frame of
//     the battle's own wait (BattleWait) one party member's look is refreshed, and on a script's own (Wait)
//     none is;
//   - a won battle's celebration (battle event 1, asked for by the battle's end) holds the script for
//     kCelebrationFanfareFrames frames before its event, as the fanfare starts;
//   - attack animations, battle events and monster animations show nothing here.
//
// Once a script's last command has finished, its tail plays: kScriptTailFrames frames the battle waits on
// (battle/battle_script.h), counted in tailLeft. The next script starts after the tail, and the battle goes
// on from the tail's last frame. A script holding one Wait or one BattleWait and nothing else has no tail.
//
// Battle time runs on every frame the presentation plays: what stops it — the opening, a battle event,
// the final battle's scroll — takes no frames here.
//
// On each frame the battle waits on — between scripts and in a script's tail — one party member's look is
// refreshed, then the monsters that have fallen fade out together: one frame as they were, then 32 frames in
// the death palette, darker each frame, added over what is behind them. The fade's own frames refresh no
// look and hold the tail where it is.
//
// The behavior, and the line in the original each rule comes from, is specified in
// docs/contracts/battle_presentation.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "battle/battle_requests.h"
#include "battle/battle_script.h"
#include "battle/battle_sim.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/party_looks.h"
#include "battle/shown_battle.h"
#include "data/character_battle_sheet.h"
#include "data/text_corpus.h"
#include "ostinato/game_version.h"
#include "ostinato/monster_id.h"
#include "text/font_metrics.h"

namespace ostinato::battle {

// --- the player's message speed ---------------------------------------------------------------

// The message speed a new game starts with, and the slowest the config menu offers. The party's
// setting (game::Configuration::messageSpeed, 0 to 7) picks how long each message stays up
// (messageHoldFrames, data/battle_gfx_tables.h), read as each message is shown.
inline constexpr std::uint8_t kNewGameMessageSpeed = 2;
inline constexpr std::uint8_t kSlowestMessageSpeed = 5;

// How long a monster's special attack name stays up, whatever the message speed.
inline constexpr int kSpecialAttackNameFrames = 32;

// The frames a won battle's celebration takes as the fanfare starts, before battle event 1 plays,
// battle time running on each. The menus' closing frame comes before them, in a Wait script of its own
// (kCelebrationMenuCloseFrames in battle/battle_end.h).
inline constexpr int kCelebrationFanfareFrames = 2;

// What a load of the party's sheets starts each party member's pose counter at: the slots two counts
// apart, so their poses step two frames apart.
inline constexpr std::array<std::uint8_t, kPartySlots> kPoseCountersAtALoad{0, 2, 4, 6};

// --- what the presentation reads --------------------------------------------------------------

// What the presentation needs beyond the battle: the game text, the dialog font's widths (to
// center a name) and the party's sprite sheets (to load a member's look). The message speed is the
// configuration's (ShownBattle::messageSpeed).
struct BattlePresentationContext {
    const TextCorpus& text;
    const ostinato::text::FontMetrics& metrics;
    const CharacterBattleSheets& sheets;
};

// --- the window at the top of the screen ------------------------------------------------------

// The two windows at the top of the screen: the narrow one for a name, the wide one for a message.
enum class MessageWindow : std::uint8_t {
    Narrow,
    Wide,
};

// One letter of the text shown, in the dialog font. `x` is where the pen put it, from the start of
// the line; `rise` is how far a line break has scrolled it up.
struct ShownGlyph {
    std::uint16_t glyph = 0;
    int x = 0;
    int rise = 0;
};

// The text in the window at the top of the screen, as it stands this frame.
struct ShownMessage {
    MessageWindow window = MessageWindow::Wide;
    // How far right the text is moved so it sits centered in the narrow window; 0 in the wide one.
    int centering = 0;
    std::vector<ShownGlyph> glyphs;
};

// One step of a message's text once its names and numbers are filled in.
struct MessageGlyph {
    std::uint16_t glyph = 0;
};
struct MessageLineBreak {};
struct MessagePause {
    int frames = 0;
};
struct MessageKeyWait {};
using MessageStep = std::variant<MessageGlyph, MessageLineBreak, MessagePause, MessageKeyWait>;

// How long a line break takes: the line shown scrolls up a pixel a frame until it is gone.
inline constexpr int kLineScrollFrames = 16;

// A message being played: its steps, how far it has got, and how it ends.
struct MessagePlayback {
    MessageWindow window = MessageWindow::Wide;
    std::vector<MessageStep> steps;
    std::size_t next = 0;           // the next step to play
    bool typesOut = false;          // one letter a frame, rather than the whole text at once
    int holdFrames = 0;             // how long it stays up once its text has all appeared
    int pauseLeft = 0;              // frames left of a pause in the text
    int scrollLeft = 0;             // frames left of a line break's scroll
    bool awaitingKey = false;       // held until the player confirms
    bool keyWaited = false;         // a key wait ended it: it closes without being held
    int holdLeft = 0;               // frames it has left to stay up
    bool textDone = false;          // every step has played
    int pen = 0;                    // where the next letter goes on the line
    ShownMessage shown;
};

// --- damage numerals --------------------------------------------------------------------------

// How many frames a numeral bounces before it goes, and how many numerals shown one at a time can
// be on the screen together (a fifth replaces the oldest).
inline constexpr int kDamageNumberLife = 64;
inline constexpr std::size_t kSingleNumeralThreads = 4;

// How long a numeral shown one at a time waits when one is already over the same battler.
inline constexpr int kSameTargetWaitFrames = 8;

// A damage numeral on the screen.
struct ShownNumeral {
    BattlerSlot target = BattlerSlot::character(0);
    std::uint16_t amount = 0;
    bool miss = false;
    bool heals = false;
    // How far left of the battler's point the numeral's first digit starts: half its width for a
    // number. "Miss" starts one cell further right than its offset says.
    int offset = 0;
    int frame = 0;  // how long it has been up: 0 to kDamageNumberLife - 1
};

// --- a monster's death ------------------------------------------------------------------------

// Fallen monsters fade out together over this many frames after one frame as they were.
inline constexpr int kDeathFadeFrames = 32;

struct DeathFade {
    BattlerSet dying;
    int frame = 0;  // 0: as they were; 1 to kDeathFadeFrames: in the death palette

    // How many 31sts have been taken off every channel of the death palette this frame, once it
    // is in it.
    constexpr int darkening() const { return frame - 1; }
    constexpr bool inDeathPalette() const { return frame >= 1; }
};

// --- the whole state --------------------------------------------------------------------------

// The list of monster names, a line each (kMonsterNameLines, battle/battle_state.h).
using MonsterNameList = std::array<std::optional<MonsterId>, kMonsterNameLines>;

struct BattlePresentationState {
    bool sceneOpen = false;    // the battle's scene is on screen
    bool sceneClosed = false;  // the battle is over and its scene has closed
    bool sceneClosing = false; // the battle is over: the scene closes once every script has played

    // The scripts waiting to play, oldest first, and how far the first has got.
    std::deque<std::vector<BattleScriptCommand>> scripts;
    std::size_t command = 0;   // the command of the first script playing now
    bool commandStarted = false;

    // The command playing now, where it takes frames.
    std::optional<MessagePlayback> message;
    int waitLeft = 0;          // frames left of a numeral command's wait
    int pauseLeft = 0;         // frames left of a Wait command
    int tailLeft = 0;          // frames left of the script tail playing now (kScriptTailFrames)
    int scrollLeft = 0;        // frames left of the final battle's scroll (kFinalBattleScrollFrames)
    bool waitingForNumerals = false;  // held until every numeral has gone
    std::deque<DamageNumber> numeralsToShow;  // numerals still to start, one at a time

    std::array<std::optional<ShownNumeral>, kSingleNumeralThreads> singleNumerals{};
    std::size_t nextThread = 0;
    std::array<std::optional<ShownNumeral>, kBattlerSlots> numeralsTogether{};

    std::optional<DeathFade> deathFade;
    BattlerSet monstersShown;  // the monsters drawn on the field
    MonsterNameList monsterNames{};

    // The pose each party member waits in before acting, set by its ready stance.
    std::array<std::optional<std::uint8_t>, kPartySlots> waitingPoses{};
    // Each party member's pose counter: a pose takes its next step every eight counts. A load of the
    // party's sheets — the scene's opening, and the formation change that scrolls the final battle on
    // to its next stage — starts them again from kPoseCountersAtALoad.
    std::array<std::uint8_t, kPartySlots> poseCounters = kPoseCountersAtALoad;
    // The sheet each party member is drawn from and its Clear look (battle/party_looks.h).
    PartyLooks looks;

    // Whether battle time runs this frame — stopped on the final battle's scroll — and whether nothing is playing: no
    // command, no script waiting, no script's tail, no scroll and no fade.
    bool timeRunning = true;
    bool idle = true;
    // Whether a party member's look was refreshed this frame: a frame the battle waits on or one of a script's tail,
    // with the scene open and no fade under way. A script's own frames and a fade's refresh none.
    bool lookRefreshed = false;
};

// --- running it -------------------------------------------------------------------------------

// Play one frame: take in `requests` (the battle's, in the order it made them), then advance what
// is playing. `confirmPressed` is the player confirming a message that waits for a key.
void tickBattlePresentation(BattlePresentationState& shown, const ShownBattle& battle,
                            std::span<const BattleRequest> requests, const BattlePresentationContext& context,
                            bool confirmPressed);

// What the presentation tells the battle for its tick of this frame, once the presentation has
// ticked: whether time runs, whether nothing is playing, whether it refreshed a party member's look, what the first
// party member's sheet left past the party's records this frame (PartyLooks::pastTheRecordsFromTheSheet), and the
// data bank a look refresh's sheet load left below the first record this frame
// (PartyLooks::actorLeftBelowTheRecords). The player's actions are the menu's to add.
BattleInput battleInput(const BattlePresentationState& shown);

// Whether the message shown is waiting for the player to confirm it.
bool awaitingKey(const BattlePresentationState& shown);

// --- what the presentation works out ----------------------------------------------------------

// The list of monster names: each monster standing and shown in the list gets its name group's
// line, in the order the monsters stand in their slots, and a name group takes one line however
// many share it. At most kMonsterNameLines lines.
MonsterNameList monsterNameList(const ShownBattle& battle);

// The party slots the HUD shows a line for, line 0 first: in slot order, each slot whose member has a graphics
// index, is shown in the party (BattleState::slotsShownInTheParty) and is not the slot shown as an enemy; none
// when the scene hides the party's lines (BattleState::partyLinesHidden, which six setups set, among them Terra's
// flashback). A seat no record holds has no graphics index, so has no line. ShownBattle::hudLines holds it for the
// port's battle.
//
//     const std::vector<int> lines = hudLineOrder(battle);
//     // lines[n] is the party slot shown on line n
std::vector<int> hudLineOrder(const BattleState& battle);

// The pose a party member stands in: fallen, asleep, confused, chanting, poisoned or near death
// show their own; otherwise the pose it waits in before acting, or the idle pose.
std::uint8_t partyMemberPose(const ShownBattler& member, std::optional<std::uint8_t> waitingPose);

// The pose step a party member's counter shows: 0 to 3.
constexpr int poseStep(std::uint8_t counter) { return (counter >> 3) & 3; }

// The text of a message as the presentation plays it: its letters in the dialog font with every
// name and number filled in, and its pauses, key waits and line breaks.
std::vector<MessageStep> battleMessageSteps(const BattleMessage& message, const ShownBattle& battle,
                                            const TextCorpus& text);
std::vector<MessageStep> monsterDialogSteps(const MonsterDialogShown& dialog, const ShownBattle& battle,
                                            const TextCorpus& text);

}  // namespace ostinato::battle
