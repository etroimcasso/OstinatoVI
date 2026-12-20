// What a scenario lays into the cartridge's cells once, as a battle's first loop step is reached: statuses added to
// battlers, battlers' HP, a morph under way and a member's gauge. cartridge::Battle::layTheFirstStep() lays it.
//
//     cartridge::FirstStepLaid laid;
//     laid.statusesAdded[0] = StatusSet::of(StatusId::BERSERK);
//     laid.hp[4] = 1;                                  // the first monster slot at 1 HP
//     battle.layTheFirstStep(laid);
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "battle/battler_set.h"
#include "ostinato/status_set.h"

namespace ostinato::cartridge {

// Statuses added to battlers and battlers' HP, laid once as the battle's first loop step is reached. They bring
// into a battle what no record or equipment can — Berserk, Muddled — and cut the monsters' HP so a battle is
// short. A status is laid with
// what its set handler leaves beside its bit: Muddled draws the battler facing the other way and marks a
// party member's statuses changed (SetStatus_0d battle_main.asm:11366-11383); Berserk's handler leaves
// nothing (SetStatusNoEffect). A morph under way is laid as UpdateMorph leaves a member it has just
// morphed (:1679-1756): Morph's status, the member as the one morphed ($3EE2), Morph and Revert traded in
// their battle commands ($202E), and the meter and its speed ($3F30, $3F32), here of the scenario's
// choosing; told to the presentation, its slot's statuses copied for the graphics program as well ($2E98,
// $2EA0). A gauge is laid as the word the time update fills.
struct MorphLaid {
    battle::BattlerSlot member;
    std::uint16_t counter = 0;
    std::uint16_t speed = 1;
    // The morph's status already copied for the graphics program, as the Morph command's end copies it
    // (battle::copyStatusesForThePresentation(); UpdateCharGfxBuf :15269-15272): the member's next look refresh
    // loads the morph's sheet. Left false, the copy waits for the first action's end and the load for its
    // script's tail.
    bool toldToThePresentation = false;
};

// A member's ATB gauge at the first step ($3218 + 2 × slot), of the scenario's choosing. A counter of
// 0x10000 minus the member's rate fills at the first time update that fills it.
struct GaugeLaid {
    battle::BattlerSlot member;
    std::uint16_t counter = 0;
};

struct FirstStepLaid {
    std::array<StatusSet, battle::kBattlerSlots> statusesAdded{};
    std::array<std::optional<std::uint16_t>, battle::kBattlerSlots> hp{};
    std::optional<MorphLaid> morph;
    std::optional<GaugeLaid> gauge;
};

}  // namespace ostinato::cartridge
