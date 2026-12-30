// What the picture of a battle is drawn from: every part of the battle the presentation, the battle screen's
// components and the previews read, and nothing else. The port's own battle fills it from its state
// (shownBattleOf()); a battle the cartridge's battle program has taken over fills it from the machine's cells
// (cartridge::shownBattleFrom()). BattleSim::shown() answers with the one in force, so a host draws the same way
// whichever battle program is playing:
//
//     const battle::ShownBattle battle = sim.shown();
//     battle::tickBattlePresentation(presentation, battle, sim.takeRequests(), context, confirmPressed);
//     const render::Sprites status = render::PartyStatus(battle, fontPalettes, smallFont);
//
// The view is a value: it holds no reference into the state it was read from, and changing it changes nothing in
// the battle.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/past_the_records.h"
#include "game/character_record.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/game_version.h"
#include "ostinato/monster_id.h"

namespace ostinato::battle {

// A character record as the picture reads it: whose battle properties it uses, and its name.
struct ShownRecord {
    CharacterPropId actor = CharacterPropId::TERRA;
    std::array<std::uint8_t, game::kNameBytes> name{};
    friend bool operator==(const ShownRecord&, const ShownRecord&) = default;
};

// A battler as the picture reads it (the fields are Battler's of the same names).
struct ShownBattler {
    bool present = false;
    std::optional<std::size_t> record;  // a party member's record, among ShownBattle::records
    std::optional<CharacterGfxId> graphics;
    std::optional<MonsterId> monster;
    std::optional<MonsterId> nameGroup;  // the name the monsters' list shows it under
    bool nameHidden = false;             // left out of the monsters' list
    StatusSet status;
    std::uint16_t hp = 0;
    std::uint16_t maxHp = 0;
    AtbGauge gauge;
    std::uint8_t morphGauge = 0;  // the Morph meter, 0 when it shows none
    bool backRowShown = false;    // the row the picture stands a party member in
    bool actsAsEnemy = false;     // a party member fighting against the party
    friend bool operator==(const ShownBattler&, const ShownBattler&) = default;
};

struct ShownBattle {
    GameVersion version = GameVersion::US_1_1;
    FormationId formation{};
    bool colosseum = false;
    BattleType battleType = BattleType::Front;
    BattleBackgroundId backgroundShown{};
    std::array<ShownBattler, kBattlerSlots> battlers{};
    std::array<ShownRecord, game::kCharacterRecords> records{};
    std::uint8_t messageSpeed = 0;  // the configuration's, 0 (fastest) to 7
    bool gaugeShown = true;
    BattlerSet monstersStanding;
    BattlerSet monstersFallen;
    BattlerSet countedInBattle;
    BattlerSet awayFromTheField;
    // The party slots the status window's lines show, top to bottom (hudLineOrder()); none while the scene hides
    // the party's lines.
    std::vector<int> hudLines;
    // Each party member's statuses as the battle last told the presentation them
    // (BattleState::statusesForThePresentation), which the members' looks follow.
    std::array<StatusSet, kPartySlots> statusesForThePresentation{};
    PastTheRecords pastTheRecords;
    // The outcome whose ending is playing; none until the battle's end begins.
    std::optional<BattleOutcome> endingPlayed;

    [[nodiscard]] const ShownBattler& at(BattlerSlot slot) const {
        return battlers[static_cast<std::size_t>(slot.index())];
    }

    friend bool operator==(const ShownBattle&, const ShownBattle&) = default;
};

// The port's own battle as the picture reads it.
[[nodiscard]] ShownBattle shownBattleOf(const BattleState& battle);

// The fields two views of a battle hold differently, each named as the view names it and a battler's as
// "battlers[<slot index>].<field>", each after a space; empty where the two are equal.
[[nodiscard]] std::string shownBattleDifferences(const ShownBattle& a, const ShownBattle& b);

}  // namespace ostinato::battle
