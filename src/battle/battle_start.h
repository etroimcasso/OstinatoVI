// Starting a battle from a formation and the party, and handing the party back when it ends.
//
// The field (or the world map, or an event) starts a battle with a BattleStart — which formation,
// against which background, with what the story allows — plus the party, the battle switches and
// the game's text and the monsters' sprites. startBattle() returns the battle ready for its first
// frame: every party member and monster loaded, the battle type chosen, everyone placed on the
// field (battle/battle_layout.h), the gauges filled to where they start, and the opening request
// on BattleState::requests. When the battle has an outcome, writeBack() returns what the game
// keeps from it.
//
//     BattleState state = startBattle(start, party, switches, cartridge.text,
//                                     cartridge.monsterSprites, executor);
//     ... tickBattleTime() / stepBattle() until stepBattle() returns an outcome ...
//     BattleResult result = writeBack(state);
//     party = result.party;
//     switches = result.switches;
//
// The final battle is fought in stages: a won stage ends with BattleEndReason::FinalBattleNextStage,
// and startNextFinalBattleStage() carries the party on into the next one. BattleSim
// (battle/battle_sim.h) runs all of this from a frame tick.
//
// The rules, and the line in the original each comes from, are in docs/contracts/battle_core.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "battle/action_executor.h"
#include "battle/battle_state.h"
#include "battle/field_battle_flags.h"
#include "battle/field_direct_page.h"
#include "battle/items_obtained.h"
#include "battle/past_the_records.h"
#include "data/battle_gfx_tables.h"
#include "data/character.h"
#include "data/formations.h"
#include "data/level_up.h"
#include "data/monster_items.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/formation_ref.h"
#include "ostinato/game_version.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"

namespace ostinato::battle {

// A colosseum match: what the player bet, what winning earns, the monster and the fighter.
struct ColosseumMatch {
    ItemId wager = ItemId::EMPTY;
    ItemId prize = ItemId::EMPTY;
    MonsterId opponent{};
    CharacterPropId fighter = CharacterPropId::TERRA;
};

// Everything a battle starts from besides the party, the switches and the text.
struct BattleStart {
    // The formation, as the encounter tables and events name it: with its randomize flag set,
    // one of it and the three after it is chosen at random. A conditional battle the switches
    // turn on can replace it.
    FormationRef formation;
    BattleBackgroundId background{};

    // The byte after the background: the high byte of the field's background word, which the field writes 0
    // for every battle it asks for but one an event starts as a random battle, which keeps the last battle's
    // (BattleResult::byteAfterTheBackground). No battle reads it. 0 by default.
    std::uint8_t byteAfterTheBackground = 0;

    // The field's battle flags (battle/field_battle_flags.h): Gau may turn up, the Veldt, the field's music.
    FieldBattleFlags fieldFlags;

    // The seven bytes after the field's battle flags, which no program reads and no program clears: a spell
    // order of 6 or 7 can write spell numbers over them, and they keep what the last battle left
    // (BattleResult::bytesAfterTheFieldFlags) until the console is switched off. Zeros by default, as a
    // console just switched on holds them.
    std::array<std::uint8_t, kBytesAfterTheFieldFlags> bytesAfterTheFieldFlags{};

    // The field's equipment effects as the field holds them when it calls the battle: the Charm Bangle, the
    // Moogle Charm, the Sprint Shoes and the Tintinabar the party wears, the field's own sum. The battle ORs every
    // member's into it (BattleState::fieldEquipmentEffects). None by default.
    FieldEffectSet fieldEquipmentEffects;

    // The characters the party can field now: whether Gau and Shadow are among them.
    bool gauRecruited = false;
    bool shadowAvailable = false;

    std::optional<ColosseumMatch> colosseum;  // a match in the colosseum (its formations only)

    // The final battle: the character records in the order the player lined them up to step in.
    std::vector<std::size_t> finalBattleOrder;

    GameVersion version = GameVersion::US_1_1;

    // The play clock's frames (1-60) when the battle starts: it decides where the battle's random
    // numbers begin, and BattleState::playClockFrames counts on from it.
    std::uint8_t playTimeFrames = 0;

    // The 256 entries the Chain Saw's kill rolls from. Its roll reads the RNG table at the battle's
    // position plus 256 × a byte that sits above the position, which no battle writes and the field's
    // dialog leaves its text's x position in: with that byte at 0 these are the table's own entries,
    // and with any other N they are the cartridge's 256 bytes starting 256 × N past the table's start
    // (assets::HiRomImage::readWithIndexHighByte()). The table's own by default.
    RngEntries chainSawRollEntries = kRngTableEntries;
    // That byte itself, $00BF, as the field's dialog left it: what chainSawRollEntries were read with, and what the
    // cartridge's battle program kept running beside the battle holds there.
    std::uint8_t byteAboveRngPosition = 0;

    // The presentation's frame count, a byte stepped every frame, when the battle starts:
    // BattleState::frameCount counts on from it, and battle time's first update waits on it.
    std::uint8_t frameCount = 0;

    // The last three places of the items the party comes away with, which no battle's start empties,
    // as five-byte records: what the last battle handed back (BattleResult::itemsObtainedTail), on a
    // console just switched on itemsObtainedTailAtPowerOn() (battle/items_obtained.h), or whatever
    // bytes another program has left there. Empty by default.
    ItemsObtainedTail itemsObtainedTail = kEmptyItemsObtainedTail;

    // The background a dance of none switches the battle to on heads: the byte the cartridge holds
    // 255 places past its table of each dance's background, where a dance of none, read as a place in
    // that table, lands. The battle menu never chooses a dance of none; a member who has never danced
    // mimicking a Dance while the last dance is none dances one. A battle started from the cartridge
    // takes it from assets::IngestedContent::noDanceBackground. FIELD_WOB by default, the byte FF3 1.1
    // (U) holds there.
    BattleBackgroundId noDanceBackground{};

    // What lies past the party's records (battle/past_the_records.h): what the last battle handed back
    // (BattleResult::pastTheRecords), or what the field holds there. Zeros by default.
    PastTheRecords pastTheRecords;

    // The party's z-level on the field as it calls the battle, and the byte the field leaves in the cell
    // below the first character record. A slot whose record index is none is refreshed through the record
    // below the first, which these two and the cartridge's call sites decide: at the start
    // (recordBelowTheFirstAtTheStart()), and at a loop step from the z-level alone
    // (recordBelowTheFirstAtALoopStep(), BattleState::partyZLevel). 0 by default.
    std::uint8_t partyZLevel = 0;
    std::uint8_t actorBelowTheRecords = 0;

    // The monsters' byte of the targets being made as the field leaves it: the property byte of the upper
    // tile under the party, which the field writes there on every step (the world map leaves a byte of its
    // own). The battle message the start makes for a back, pincer, side or preemptive attack stores it as
    // the monsters' byte of its targets (BattleState::targetsBeingMade), and a Jump's ready stance can face
    // it while that message holds the top place. 0 by default.
    std::uint8_t targetsMonstersByteAtEntry = 0;

    // The two targets bytes the top action slot holds as the field calls the battle: what the cell held
    // before the battle, which no fill of the start touches and which the first action's store writes
    // over (BattleState::topActionSlot). Nothing of the battle reads them before that store. Both 0 by
    // default.
    BattlerSet topSlotTargetsAtEntry;

    // The monsters' name list as the graphics program last drew it, as the field calls the battle: its buffer
    // (w7eebff), which only a name update's redraw writes and nothing clears, so it holds the console's power-on
    // zeros until the first battle draws a list and the last list drawn after that (BattleState::monsterNamesDrawn).
    // The power-on zeros by default.
    MonsterNameLines monsterNamesDrawn = kMonsterNamesDrawnAtPowerOn;

    // The character properties the battle reads for every actor byte (data/character.h): the table's own and
    // zeros past it by default. A battle started from the cartridge takes
    // assets::IngestedContent::characterProperties.
    std::span<const CharacterBaseStats, kActorBytes> characterProperties = compiledCharacterProperties();

    // The esper properties the battle reads for every esper number (data/esper_properties.h), the command
    // properties for every command byte (data/battle_commands.h), the spell-order run for every setting, the
    // random pick's run for every command byte it tests (data/battle_tables.h), the experience run the level
    // check reads at every level (data/level_up.h), the item table's run the win's drop reads for every
    // slot's index word (data/monster_items.h) and the run a dance reads for every background shown
    // (data/battle_gfx_tables.h): the compiled tables and zeros past them by default, the item table's run
    // ItemId::EMPTY past it, the byte the drop takes as nothing, and the dance's run 1 past it, the byte that
    // keeps the background shown. A battle started from the cartridge takes
    // assets::IngestedContent::esperProperties, commandProperties, magicOrderRun, randomPickRun, levelUpExpRun,
    // monsterItemsRun and danceKeptRun.
    std::span<const EsperProperties, kEsperNumbers> esperProperties = compiledEsperProperties();
    std::span<const BattleCommandProperties, kCommandBytes> commandProperties = compiledBattleCommandProperties();
    MagicOrderRun magicOrderRun = compiledMagicOrderRun();
    RandomPickRun randomPickRun = compiledRandomPickRun();
    LevelUpExpRun levelUpExpRun = compiledLevelUpExpRun();
    MonsterItemsRun monsterItemsRun = compiledMonsterItemsRun();
    DanceKeptRun danceKeptRun = compiledDanceKeptRun();

    // The cartridge's monster script pointer table, kAiScriptPointerBytes (data/ai_scripts.h), from which the
    // cartridge's battle program finds where each script step lies (cartridge/lay/script_places.h). The battle
    // itself never reads it: it is the cartridge's layout, which only a machine running the cartridge needs.
    // Empty by default; a battle started from the cartridge takes assets::IngestedContent::aiScriptPointers.
    std::span<const std::uint8_t> aiScriptPointers;

    // The whole cartridge image, which a battle that can jump past a table (jumpsArePossible() in
    // battle/past_a_table.h) hosts on a machine of its own to run the cartridge's battle program beside its own
    // (battle/battle_sim.h). The battle itself never reads it. Empty by default; a battle started from the
    // cartridge takes assets::IngestedContent::image. Such a battle with no image runs on its own, and its jump
    // throws std::logic_error naming the cartridge.
    std::span<const std::uint8_t> cartridgeImage;
};

// What the game keeps from a battle.
struct BattleResult {
    BattleOutcome outcome;

    // The party as the battle leaves it: each member's HP, MP and lasting statuses, the inventory
    // with what was used up, and anyone the battle took out of the party.
    game::Party party;

    // The battle switches as the battle leaves them, including how it ended: party defeated, ran
    // out of time, timer expired, swallowed by Zone Eater.
    game::BattleSwitches switches;

    // A formation the party has now met that Gau can find on the Veldt.
    std::optional<FormationId> veldtFormation;

    bool shadowLeftParty = false;  // Shadow walked off when the battle was won

    // Gau leapt: he has left the party and is no longer one of the characters the party can field.
    bool gauLeftParty = false;

    // The last three places of the items the party comes away with, as the battle leaves them, every
    // bit of a place the battle did not touch as it came in: the next battle starts with them
    // (BattleStart::itemsObtainedTail).
    ItemsObtainedTail itemsObtainedTail = kEmptyItemsObtainedTail;

    // What lies past the party's records as the battle leaves it: the next battle starts from it
    // (BattleStart::pastTheRecords).
    PastTheRecords pastTheRecords;

    // The byte after the background, the field's battle flags and the seven bytes after them, as the battle
    // leaves them: a spell order of 6 or 7 can write spell numbers over them (battle/spell_lists.h). The
    // field writes the first two again before every battle it asks for but one an event starts as a random
    // battle, which starts from all nine as handed back here.
    std::uint8_t byteAfterTheBackground = 0;
    FieldBattleFlags fieldFlags;
    std::array<std::uint8_t, kBytesAfterTheFieldFlags> bytesAfterTheFieldFlags{};

    // The cells of the field's direct page the battle wrote (battle/field_direct_page.h), for the field to
    // put into its page as it returns.
    FieldDirectPageWrites fieldDirectPage;

    // The field's equipment effects as the battle leaves them, every member's OR'd in, a seat the field did not
    // sum included (BattleState::fieldEquipmentEffects). The field sums them again as it reloads its map, before
    // anything reads them; the world map reads the random-battle bits every step and never writes them, so a
    // battle started from the world map leaves its OR in force until the next field map loads.
    FieldEffectSet fieldEquipmentEffects;
};

// The battle the field asks for, ready for its first frame: the opening asked for, and the random numbers where
// the start's rolls left them, which the opening's frames draw from. The loop's first advance is enterTheLoop()'s
// (battle/battle_core.h), made as the loop is entered.
BattleState startBattle(const BattleStart& start, game::Party party, game::BattleSwitches switches,
                        const TextCorpus& text, const MonsterSprites& sprites, ActionExecutor& executor);

// What the game keeps from the battle in `state`, which has an outcome.
BattleResult writeBack(const BattleState& state);

// The steps of a battle's start that startBattle() runs in turn, for code that redoes one of them
// mid-battle.

// The formation fought when `asked` is asked for: a conditional battle whose switch is on replaces
// it (the eight are checked last first, so one replacement can lead to another), and a randomized
// formation becomes itself or one of the three after it.
FormationId chooseFormation(BattleState& state, FormationRef asked);

// Put monster `id` in `slot`: its stats, items, immunities, innate statuses, AI script and name
// group, first strike, and a vigor of 56 to 63. Its stamina follows its max HP, whichever `hp`
// gives it.
void loadMonster(BattleState& state, ActionExecutor& executor, BattlerSlot slot, MonsterId id,
                 const TextCorpus& text, MonsterHp hp = MonsterHp::FromRecord);

// What a monster brings to whoever takes it on — a monster loaded into its slot, or a party member
// raging as it: its special attack, its metamorph and its nature (dying at zero MP, its name hidden,
// human, the Imp critical, undead), its elements and immunities added to the battler's, the statuses
// its record keeps on it, and its True Knight cover. Returns the statuses
// the monster starts with (Float for a flier, Reraise and Float of its fourth status byte); the
// caller decides when they are put on.
StatusSet loadMonsterTraits(Battler& battler, MonsterId id);

// The battle type, from the formation's possible types (FormationAux::possibleBattleTypes()):
// a Back Guard rules out pincer and back attacks and a party of fewer than three rules out side
// attacks, each unless nothing else is possible.
BattleType chooseBattleType(BattleState& state, std::uint8_t possibleTypes);

// What the battle type does to the party: the chance of a preemptive strike in a front or side
// attack, the rows in a back or pincer attack. Anything but a front attack keeps Gau away. Each party
// member's row in the picture (Battler::backRowShown) is then set to its row in the battle.
void applyBattleType(BattleState& state, const FormationAux& aux);

// Where every gauge starts.
void fillStartingGauges(BattleState& state);

// Fight `formation` from here on, mid-battle: every monster slot is cleared — off the field, out of
// every stance, no monster in it — and the new formation's monsters are loaded into their slots (a
// conditional battle the switches turn on replaces it, as at the start), the slots loaded before moving
// up six places in BattleState::monsterSlotsLoaded. Then the statuses waiting to be put on take effect,
// the fallen are dealt with, the battle settles, the battle type is chosen again and the monsters are
// placed for it; the monsters still fighting become the monsters standing. The party is left as it is,
// a slot's current statuses and the statuses its equipment word keeps are not cleared (a new monster
// keeps the innate statuses of the one before it there, its own added), and a slot whose monster had
// fallen stays fallen. With MonsterHp::KeptFromSlot each new monster keeps the HP and MP its slot had;
// `hp` stays in BattleState::monsterHp until the next change.
void changeFormation(BattleState& state, ActionExecutor& executor, FormationId formation, MonsterHp hp,
                     const TextCorpus& text, const MonsterSprites& sprites);

// The final battle's next stage, after `finished` won its stage and `handedBack` is what it
// handed back. The fighters still standing, and the statuses they carry, go on; a fallen
// fighter's place goes to the next character in line. The stage's random numbers start from
// `finished`'s play clock frames, and its frame count counts on from `finished`'s, the frames the
// stage's end took included; `start` gives the rest.
BattleState startNextFinalBattleStage(const BattleState& finished, const BattleResult& handedBack,
                                      const BattleStart& start, const TextCorpus& text,
                                      const MonsterSprites& sprites, ActionExecutor& executor);

}  // namespace ostinato::battle
