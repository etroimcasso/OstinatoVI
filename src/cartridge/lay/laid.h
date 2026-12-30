// The battle as the cartridge's routines read it from their cells, in the shapes the laying takes: a battle's
// state with what a routine reads besides it — the attack being worked out, the actor of a script, a battle at its
// end, the field's cells a battle's start reads — and the party as the cartridge keeps it.
#pragma once

#include <cstdint>
#include <optional>

#include "battle/ai_targets.h"
#include "battle/attack.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "game/battle_switches.h"
#include "game/character_record.h"

namespace ostinato::cartridge {

// The party as the cartridge keeps it in its cells.
struct PartyCells {
    game::Party party;
};

// One battle as far as the damage routines read it: the state, the attack being worked out, and
// whoever it is worked out for.
struct DamageScenario {
    battle::BattleState state;
    battle::AttackInFlight attack;
    battle::BattlerSlot attacker = battle::BattlerSlot::character(0);
};

// One battle as a monster's AI script reads it: the state, the battler whose script it is, and what
// the script's run holds so far — its targets, the targets it started with, and whether it is
// restricted.
//
// A scenario run as a turn or a counterattack reads every battler's script as the state holds it
// (Battler::turnScript, counterScript and the two resumes, readied with battle::readyAi()), and a
// counterattack answers `answering`.
struct AiScenario {
    battle::BattleState state;
    battle::BattlerSlot actor = battle::BattlerSlot::monster(0);
    battle::AiRun run;
    battle::BattlerSet answering;
};

// One battler's script as the cartridge keeps it: where its turn part and its counterattack part
// start, each counted in bytes from the start of the cartridge's script block ($FFFF for none), and
// for each part the blocks skipped and the place to go on from when it last stopped at a wait (the
// place 0 when it has never stopped at one).
struct AiScriptPlaces {
    std::uint16_t turn = 0;
    std::uint16_t counter = 0;
    std::uint8_t turnSkipped = 0;
    std::uint16_t turnWaitPlace = 0;
    std::uint8_t counterSkipped = 0;
    std::uint16_t counterWaitPlace = 0;
};

// A battle at its end as an ending reads it: the party (its game::Party is the battle's party) and
// the battle. With a party slot's equipment-change flag pending (BattleState::equipmentChangeFlags), the
// wrap-up refreshes that slot, and a slot whose record index is none is refreshed from the record below the
// first, whose actor is the byte the frame's work left there when `actorLeftByTheFrame` holds one and the frame
// interrupt's otherwise (battle::BattleInput::actorLeftBelowTheRecords).
struct EndingScenario {
    PartyCells cells;
    battle::BattleState state;
    std::optional<std::uint8_t> actorLeftByTheFrame;
};

// Everything a battle's start reads that the field sets before it calls the battle program: what
// battle::startBattle() takes, with the party as the cartridge keeps it in its cells.
struct StartScenario {
    battle::BattleStart start;
    PartyCells cells;
    game::BattleSwitches switches;
    // The byte above the random numbers' position, $00BF: the field's dialog leaves its text's x
    // position there, and no battle writes it. The Chain Saw's roll reads with it, so
    // start.chainSawRollEntries are the entries it picks.
    std::uint8_t byteAboveRngPosition = 0;
};

}  // namespace ostinato::cartridge
