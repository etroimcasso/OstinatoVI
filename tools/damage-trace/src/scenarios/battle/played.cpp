// A whole battle with a player: the menus played over drawBattle()'s battle, the reach table of how the records reached
// the battle program, and the battles aimed at its rows.

#include "scenarios/battle/played.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/past_the_records.h"
#include "data/attack_properties.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "game/configuration.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/esper_id.h"
#include "ostinato/item_id.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/battle/item_menu_write.h"
#include "scenarios/battle/start.h"

namespace ostinato::trace {

namespace {

// The played battle sweep's rows, in the order the table prints them and the played aims are declared in.
enum PlayedRow : std::size_t {
    kAtTheLoopsWaitRow,
    kOnAScriptsOwnFrameRow,
    kOnAScriptsTailRow,
    kOnAnOpeningFrameRow,
    kInsideAStopRow,
    kInsideAStopThatOutlastsItRow,
    kStopWithNoRecordRow,
    kStopCutByTheEndRow,
    kWhileTheEndPlaysRow,
    kForAMemberNoLongerStandingRow,
    kFifthRecordRow,
    kFourRecordsOnOneFrameRow,
    kXMagicRow,
    kSummonOfTheEquippedEsperRow,
    kItemInHandRow,
    kThrowInHandRow,
    kJokerDoomRow,
    kUnlearnedBlitzRow,
    kDanceOfNoneRow,
    kMimicOfADanceOfNoneRow,
    kMimicOfACommandRow,
    kMimicOfXMagicRow,
    kMimicOfAJumpRow,
    kMimicOfNothingRow,
    kJumpWithTheTopSlotHeldRow,
    kUseLeavingOneFewerRow,
    kUseEmptyingItsPlaceRow,
    kTradeListItemFirstRow,
    kTradeHandFirstRow,
    kSameItemPutBackRow,
    kHandsSwappedRow,
    kListPlacesSwappedRow,
    kListFullRecordDroppedRow,
    kListFullFirstWeaponHandOverwrittenRow,
    kMuddledAfterItsMenuOpenedRow,
    kZombieAfterItsMenuOpenedRow,
    kPlayedRows,
};

constexpr std::array<std::string_view, kPlayedRows> kPlayedReachRows{
    "a record taken in at the loop's wait, the intake's byte left below the records",
    "a record landing on a script's own frame",
    "a record landing on a script's tail",
    "a record landing on an opening frame",
    "a record landing while a menu stops battle time",
    "a record landing inside a stop that outlasts it",
    "a stop no record lands in",
    "a stop cut by the battle's end",
    "a record landing while the battle's end plays",
    "a record for a member no longer standing",
    "a fifth record, its place wrapping past the ring's last",
    "four records landing on one frame",
    "X-Magic's two spells taken in",
    "a Summon of the equipped esper",
    "an Item record's item put in the hand",
    "a Throw record's item put in the hand",
    "a Slot outcome among the Joker Dooms",
    "a Blitz the party has not learned",
    "a Dance carrying no dance",
    "a Mimic of a dance of none by a member who has never danced",
    "a Mimic of a command",
    "a Mimic of X-Magic",
    "a Mimic of a Jump",
    "a Mimic with nothing to mimic",
    "a Jump answered while another action holds the top slot",
    "an Item record's use leaving one fewer",
    "an Item record's use emptying its place",
    "a trade with the list item chosen first",
    "a trade with the hand chosen first",
    "the same item put back",
    "the two hands swapped",
    "two places of the list swapped",
    "the list full, the old record dropped",
    "the list full, the old record written over the first party member's weapon hand",
    "a record for a member made Muddled after its menu opened",
    "a record for a member made a Zombie after its menu opened",
};

constexpr std::size_t kFirstPlayedAim = static_cast<std::size_t>(BattleAim::PlayedAtTheLoopsWait);

// The ring of the player's records holds four places, so the fifth record of a battle takes the first again.
constexpr std::size_t kRingPlaces = 4;
// The records that land on one frame when every party slot's does.
constexpr std::size_t kEveryPartySlot = battle::kPartySlots;
// The Slot outcomes that are the two Joker Dooms (battle/player_intake.cpp).
constexpr int kJokerDoomOutcomes = 2;
// A Blitz byte of the ninth place, which the check for a known blitz counts as none of the eight.
constexpr auto kNeverLearnedBlitz = static_cast<AttackId>(8);
// The spell an aim at X-Magic teaches.
constexpr AttackId kXMagicSpell = AttackId::FIRE;
// The spell orders the config menu offers, 0 to 5; the two past them place most spells past the list
// (battle/spell_lists.cpp, buildSpellLists()).
constexpr std::uint8_t kSpellOrdersTheConfigMenuOffers = 6;
// The esper an aim at a Summon of the equipped esper equips where the record has none.
constexpr EsperId kEquippedEsper = EsperId::RAMUH;
// The rage an aim at an opening frame's random rage makes known where the party knows none.
constexpr std::size_t kRageMadeKnown = 0;

PlayedRow rowOf(BattleAim aim) {
    return static_cast<PlayedRow>(static_cast<std::size_t>(aim) - kFirstPlayedAim);
}

}  // namespace

bool answerable(const BattleScenario& scenario, const battle::BattleState& started, int position) {
    const battle::Battler& member = started.at(battle::BattlerSlot::character(position));
    const StatusSet& laid = scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)];
    const bool choosesForItself = laid.has(StatusId::BERSERK) || laid.has(StatusId::CONFUSE) ||
                                  member.status.has(StatusId::BERSERK) || member.status.has(StatusId::CONFUSE);
    return member.actor && member.record && !started.colosseum && *member.actor != CharacterPropId::UMARO &&
           !choosesForItself;
}

PlayedMenus drawPlayedMenus(std::mt19937& rng, const BattleScenario& scenario, const TextCorpus& text,
                            const MonsterSprites& sprites) {
    PlayedMenus menus;
    const battle::BattleState started = portStart(scenario.start, text, sprites);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (!answerable(scenario, started, position) || rng() % 2 != 0) {
            continue;
        }
        PlayedMember& played = menus.members[static_cast<std::size_t>(position)];
        played.played = true;
        played.answerAfterFrames = kMenuOpeningFrames + static_cast<int>(rng() % (kAnswerAfterTheOpeningAtMost + 1));
        played.itemMenuTrade = rng() % kItemMenuTradeOneIn == 0;
        if (rng() % 2 == 0) {
            played.subMenuFrames = 1 + static_cast<int>(rng() % kSubMenuFramesAtMost);
            played.menuClosingFrames = 1 + static_cast<int>(rng() % kMenuClosingFramesAtMost);
        }
        if (rng() % kAbandonedWindowOneIn == 0) {
            played.abandonedWindow = AbandonedWindow{
                .frames = 1 + static_cast<int>(rng() % kAbandonedWindowFramesAtMost),
                .endsBeforeTheStop = 1 + static_cast<int>(rng() % kAbandonedWindowGapAtMost),
            };
        }
    }
    menus.seed = static_cast<std::uint32_t>(rng());
    return menus;
}

AimedBattle drawPlayedBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                             BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    AimedBattle drawn = drawBattle(rng, text, sprites, noDanceBackground, cartridge);
    drawn.scenario.played = drawPlayedMenus(rng, drawn.scenario, text, sprites);
    return drawn;
}

std::span<const std::string_view> playedBattleReachRows() { return kPlayedReachRows; }

namespace {

// The rows the port's played battle reached.
std::vector<PlayedRow> playedRowsOf(const PortBattle& port) {
    std::array<bool, kPlayedRows> reached{};
    // A battle handed to the cartridge's battle program: the records that landed up to the step whose body jumped.
    const std::size_t stepsCompared = port.handedAtStep ? *port.handedAtStep + 1 : port.steps.size();
    std::vector<const PlayedLanding*> landings;
    for (const PlayedLanding& landing : port.landings) {
        if (landing.stepsBefore <= stepsCompared) {
            landings.push_back(&landing);
        }
    }
    std::map<std::uint64_t, std::size_t> onAFrame;
    for (const PlayedLanding* landing : landings) {
        const battle::PlayerAction& record = landing->record;
        const BattleCommandId command = record.command;
        ++onAFrame[landing->frame];
        switch (landing->kind) {
            case LandingFrame::TheLoopsWait: {
                // The step the loop's wait is is the last one recorded before the frame's tick.
                const std::size_t step = landing->stepsBefore - 1;
                if (landing->stepsBefore > 0 && step < port.steps.size() &&
                    port.steps[step].actorLeftBelowTheRecords ==
                        battle::actorTheIntakeLeaves(command, landing->mimicking)) {
                    reached[kAtTheLoopsWaitRow] = true;
                }
                break;
            }
            case LandingFrame::AScriptsOwnFrame: reached[kOnAScriptsOwnFrameRow] = true; break;
            case LandingFrame::AScriptsTail: reached[kOnAScriptsTailRow] = true; break;
            case LandingFrame::TheOpening: reached[kOnAnOpeningFrameRow] = true; break;
            default: break;
        }
        if (landing->timeStopped) {
            reached[kInsideAStopRow] = true;
            if (port.played.timeStops.contains(landing->frame + 1)) {
                reached[kInsideAStopThatOutlastsItRow] = true;
            }
        }
        if (landing->endUnderWay) reached[kWhileTheEndPlaysRow] = true;
        if (!landing->standing) reached[kForAMemberNoLongerStandingRow] = true;
        if (landing->muddled) reached[kMuddledAfterItsMenuOpenedRow] = true;
        if (landing->zombie) reached[kZombieAfterItsMenuOpenedRow] = true;
        switch (command) {
            case BattleCommandId::X_MAGIC: reached[kXMagicRow] = true; break;
            case BattleCommandId::SUMMON:
                if (record.attack == AttackId::NONE) reached[kSummonOfTheEquippedEsperRow] = true;
                break;
            case BattleCommandId::ITEM:
            case BattleCommandId::THROW:
                reached[command == BattleCommandId::ITEM ? kItemInHandRow : kThrowInHandRow] = true;
                if (command == BattleCommandId::ITEM && landing->quantityBefore) {
                    reached[landing->quantityAfter ? kUseLeavingOneFewerRow : kUseEmptyingItsPlaceRow] = true;
                }
                break;
            case BattleCommandId::SLOT:
                if (static_cast<int>(record.attack) < kJokerDoomOutcomes) reached[kJokerDoomRow] = true;
                break;
            case BattleCommandId::BLITZ:
                if (record.attack == kNeverLearnedBlitz) reached[kUnlearnedBlitzRow] = true;
                break;
            case BattleCommandId::DANCE:
                if (record.attack == AttackId::NONE) reached[kDanceOfNoneRow] = true;
                break;
            case BattleCommandId::JUMP:
                if (landing->topSlotHeldByAnother) reached[kJumpWithTheTopSlotHeldRow] = true;
                break;
            case BattleCommandId::MIMIC: {
                const battle::MimicMemory& mimic = landing->mimic;
                if (landing->mimicRemembersTheStart) {
                    reached[kMimicOfNothingRow] = true;
                } else if (mimic.replayJump) {
                    reached[kMimicOfAJumpRow] = true;
                } else if (mimic.secondSpell) {
                    reached[kMimicOfXMagicRow] = true;
                } else {
                    reached[kMimicOfACommandRow] = true;
                    if (mimic.last.command == BattleCommandId::DANCE && landing->lastDanceNone &&
                        landing->memberDancesNone) {
                        reached[kMimicOfADanceOfNoneRow] = true;
                    }
                }
                break;
            }
            default: break;
        }
    }
    if (landings.size() > kRingPlaces) reached[kFifthRecordRow] = true;
    if (std::any_of(onAFrame.begin(), onAFrame.end(),
                    [](const auto& frame) { return frame.second == kEveryPartySlot; })) {
        reached[kFourRecordsOnOneFrameRow] = true;
    }
    // A stop no record lands in: a run of stopped frames holding no landing. A menu stops battle time under wait mode
    // alone.
    const bool waitMode = !port.steps.empty() && port.steps.front().config.waitMode;
    std::set<std::uint64_t> landed;
    for (const PlayedLanding* landing : landings) {
        landed.insert(landing->frame);
    }
    bool runHasALanding = false;
    std::optional<std::uint64_t> last;
    for (const std::uint64_t frame : port.played.timeStops) {
        if (last && frame != *last + 1) {
            reached[kStopWithNoRecordRow] = reached[kStopWithNoRecordRow] || !runHasALanding;
            runHasALanding = false;
        }
        runHasALanding = runHasALanding || landed.contains(frame);
        last = frame;
    }
    if (last && !runHasALanding) reached[kStopWithNoRecordRow] = true;
    reached[kStopWithNoRecordRow] = reached[kStopWithNoRecordRow] && waitMode;
    if (port.aStopCutByTheEnd && waitMode) reached[kStopCutByTheEndRow] = true;
    // The Item menu's writes.
    for (const auto& [frame, written] : port.itemMenuWrites) {
        switch (written.form) {
            case ItemMenuWrite::Form::HandsSwapped: reached[kHandsSwappedRow] = true; break;
            case ItemMenuWrite::Form::ListPlacesSwapped: reached[kListPlacesSwappedRow] = true; break;
            case ItemMenuWrite::Form::HandTraded: {
                const bool handFirst = written.chosenFirst == battle::ChosenFirst::TheHand;
                reached[handFirst ? kTradeHandFirstRow : kTradeListItemFirstRow] = true;
                if (written.sameItem) reached[kSameItemPutBackRow] = true;
                if (written.listFull) {
                    reached[handFirst ? kListFullRecordDroppedRow : kListFullFirstWeaponHandOverwrittenRow] = true;
                }
                break;
            }
            case ItemMenuWrite::Form::TheFlagAlone: break;
        }
    }
    std::vector<PlayedRow> rows;
    for (std::size_t row = 0; row < kPlayedRows; ++row) {
        if (reached[row]) {
            rows.push_back(static_cast<PlayedRow>(row));
        }
    }
    return rows;
}

// The party slots whose menus `scenario`'s battle may answer, in order.
std::vector<int> answerableSlots(const BattleScenario& scenario, const battle::BattleState& started) {
    std::vector<int> slots;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (answerable(scenario, started, position)) {
            slots.push_back(position);
        }
    }
    return slots;
}

PlayedMember& memberAt(BattleScenario& scenario, int position) {
    return scenario.played.members[static_cast<std::size_t>(position)];
}

// The party slot `position`'s menu played, answered `afterFrames` frames after it opens.
void play(BattleScenario& scenario, int position, int afterFrames) {
    PlayedMember& played = memberAt(scenario, position);
    played.played = true;
    played.answerAfterFrames = afterFrames;
}

// The record party slot `position` of `started` is seated through.
game::CharacterRecord& recordAt(BattleScenario& scenario, const battle::BattleState& started, int position) {
    return scenario.start.cells.party.characters[*started.at(battle::BattlerSlot::character(position)).record];
}

// `record` given `command` among its rows (in a row drawn from `rng` where it holds none) and out of Magitek armor,
// whose rows are Magitek's.
void giveTheRow(game::CharacterRecord& record, BattleCommandId command, std::mt19937& rng) {
    record.status.clear(StatusId::MAGITEK);
    if (std::find(record.commands.begin(), record.commands.end(), command) == record.commands.end()) {
        record.commands[rng() % record.commands.size()] = command;
    }
}

// `record` able to answer its menu and cast: standing at its full HP, out of Imp, which bars every spell but the
// Imp's own (battle/spell_lists.cpp, refreshCastableSpells()), and out of Silence, which grays Magic, X-Magic and
// Lore (battle/command_menu.cpp).
void makeAbleToAnswerAndCast(game::CharacterRecord& record) {
    standAtFullHp(record);
    record.status.clear(StatusId::IMP);
    record.status.clear(StatusId::SILENCE);
}

// The first answerable member's record answering with `command` (and `attack`), its row given; nothing for no member.
std::optional<int> answerWith(BattleScenario& scenario, const battle::BattleState& started,
                              const std::vector<int>& slots, std::size_t which, BattleCommandId command,
                              std::optional<AttackId> attack, std::mt19937& rng) {
    if (slots.size() <= which) {
        return std::nullopt;
    }
    const int position = slots[which];
    PlayedMember& played = memberAt(scenario, position);
    played.command = command;
    played.attack = attack;
    giveTheRow(recordAt(scenario, started, position), command, rng);
    return position;
}

// The first place of the party's inventory holding an item with a quantity that `wanted` takes, or, where none does
// and `madeOne` is given, the first place holding an item given that quantity.
std::optional<ItemId> itemOfAQuantity(game::Party& party, bool wanted(std::uint8_t), std::optional<std::uint8_t> madeOne) {
    for (const game::InventorySlot& slot : party.inventory) {
        if (slot.item != ItemId::EMPTY && wanted(slot.quantity)) {
            return slot.item;
        }
    }
    if (!madeOne) {
        return std::nullopt;
    }
    for (game::InventorySlot& slot : party.inventory) {
        if (slot.item != ItemId::EMPTY) {
            slot.quantity = *madeOne;
            return slot.item;
        }
    }
    return std::nullopt;
}

// The battle aimed at `aim` drawn once, given what the aim needs; false for a try spent.
bool giveTheAim(BattleScenario& scenario, BattleAim aim, std::mt19937& rng, const TextCorpus& text,
                const MonsterSprites& sprites, const CharacterBattleSheets& sheets) {
    const battle::BattleState started = portStart(scenario.start, text, sprites);
    scenario.played = PlayedMenus{.seed = scenario.played.seed};
    std::vector<int> slots = answerableSlots(scenario, started);
    const auto playEvery = [&](int afterFrames) {
        for (const int position : slots) {
            play(scenario, position, afterFrames);
        }
    };
    const auto drawnAfter = [&] {
        return kMenuOpeningFrames + static_cast<int>(rng() % (kAnswerAfterTheOpeningAtMost + 1));
    };
    const auto landEveryOn = [&](LandingFrame kind) {
        for (const int position : slots) {
            play(scenario, position, drawnAfter());
            memberAt(scenario, position).landsOn = kind;
        }
    };
    if (aim != BattleAim::PlayedFourRecordsOnOneFrame && slots.empty()) {
        return false;
    }
    // A menu stops battle time under wait mode alone.
    if (aim == BattleAim::PlayedInsideAStop || aim == BattleAim::PlayedInsideAStopThatOutlastsIt ||
        aim == BattleAim::PlayedStopWithNoRecord || aim == BattleAim::PlayedStopCutByTheEnd) {
        scenario.start.cells.party.config.battleMode = game::BattleMode::Wait;
    }
    switch (aim) {
        case BattleAim::PlayedAtTheLoopsWait: landEveryOn(LandingFrame::TheLoopsWait); return true;
        case BattleAim::PlayedOnAScriptsOwnFrame: landEveryOn(LandingFrame::AScriptsOwnFrame); return true;
        case BattleAim::PlayedOnAScriptsTail: landEveryOn(LandingFrame::AScriptsTail); return true;
        case BattleAim::PlayedWhileTheEndPlays: landEveryOn(LandingFrame::AWrapUpWait); return true;
        case BattleAim::PlayedOnAnOpeningFrame: {
            playEvery(kMenuOpeningFrames);
            for (const int position : slots) {
                memberAt(scenario, position).landsOn = LandingFrame::TheOpening;
            }
            game::Party& party = scenario.start.cells.party;
            if (party.ragesKnown.none()) {
                party.ragesKnown.set(kRageMadeKnown);
            }
            answerWith(scenario, started, slots, 0, BattleCommandId::RAGE, AttackId::NONE, rng);
            return true;
        }
        case BattleAim::PlayedInsideAStop:
        case BattleAim::PlayedInsideAStopThatOutlastsIt:
            for (const int position : slots) {
                play(scenario, position, drawnAfter());
                memberAt(scenario, position).subMenuFrames = 1 + static_cast<int>(rng() % kSubMenuFramesAtMost);
                memberAt(scenario, position).menuClosingFrames = 1 + static_cast<int>(rng() % kMenuClosingFramesAtMost);
            }
            return true;
        case BattleAim::PlayedStopWithNoRecord:
            for (const int position : slots) {
                play(scenario, position, drawnAfter());
                memberAt(scenario, position).abandonedWindow = AbandonedWindow{
                    .frames = 1 + static_cast<int>(rng() % kAbandonedWindowFramesAtMost),
                    .endsBeforeTheStop = 1 + static_cast<int>(rng() % kAbandonedWindowGapAtMost),
                };
            }
            return true;
        case BattleAim::PlayedStopCutByTheEnd:
            for (const int position : slots) {
                play(scenario, position, drawnAfter());
                PlayedMember& played = memberAt(scenario, position);
                played.landsOn = LandingFrame::AWrapUpWait;
                played.stopsTimeUntilTheAnswer = true;
                played.menuClosingFrames = 1 + static_cast<int>(rng() % kMenuClosingFramesAtMost);
            }
            return true;
        case BattleAim::PlayedForAMemberNoLongerStanding:
            playEvery(kMenuOpeningFrames + kAnswerAfterTheOpeningAtMost);
            for (const int position : slots) {
                scenario.firstStep.hp[static_cast<std::size_t>(position)] = 1;
            }
            return true;
        case BattleAim::PlayedFifthRecord: playEvery(kMenuOpeningFrames); return true;
        case BattleAim::PlayedFourRecordsOnOneFrame: {
            for (int position = 0; position < battle::kPartySlots; ++position) {
                scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)] = {};
            }
            slots = answerableSlots(scenario, started);
            if (slots.size() != kEveryPartySlot) {
                return false;
            }
            playEvery(kMenuOpeningFrames);
            scenario.played.answeredTogether = true;
            return true;
        }
        case BattleAim::PlayedXMagic: {
            playEvery(drawnAfter());
            game::CharacterRecord& caster = recordAt(scenario, started, slots[0]);
            if (static_cast<std::size_t>(caster.actor) >= game::kSpellLearners) {
                return false;
            }
            game::Party& party = scenario.start.cells.party;
            party.spells[static_cast<std::size_t>(caster.actor)].progress[static_cast<std::size_t>(kXMagicSpell)] =
                game::SpellProgress::kSpellLearned;
            caster.mp = std::max(caster.mp, static_cast<std::uint16_t>(getAttackProperties(kXMagicSpell).mpCost * 2));
            caster.maxMp = std::max(caster.maxMp, caster.mp);
            answerWith(scenario, started, slots, 0, BattleCommandId::X_MAGIC, std::nullopt, rng);
            return true;
        }
        case BattleAim::PlayedSummonOfTheEquippedEsper: {
            playEvery(drawnAfter());
            game::CharacterRecord& summoner = recordAt(scenario, started, slots[0]);
            if (summoner.esper == EquippedEsper::none()) {
                summoner.esper = EquippedEsper::of(kEquippedEsper);
            }
            answerWith(scenario, started, slots, 0, BattleCommandId::SUMMON, AttackId::NONE, rng);
            return true;
        }
        case BattleAim::PlayedItemInHand:
        case BattleAim::PlayedThrowInHand:
            playEvery(drawnAfter());
            answerWith(scenario, started, slots, 0,
                       aim == BattleAim::PlayedItemInHand ? BattleCommandId::ITEM : BattleCommandId::THROW,
                       std::nullopt, rng);
            return true;
        case BattleAim::PlayedJokerDoom:
            playEvery(drawnAfter());
            answerWith(scenario, started, slots, 0, BattleCommandId::SLOT,
                       static_cast<AttackId>(rng() % kJokerDoomOutcomes), rng);
            return true;
        case BattleAim::PlayedUnlearnedBlitz:
            playEvery(drawnAfter());
            answerWith(scenario, started, slots, 0, BattleCommandId::BLITZ, kNeverLearnedBlitz, rng);
            return true;
        case BattleAim::PlayedDanceOfNone:
            playEvery(drawnAfter());
            answerWith(scenario, started, slots, 0, BattleCommandId::DANCE, AttackId::NONE, rng);
            return true;
        case BattleAim::PlayedMimicOfADanceOfNone:
        case BattleAim::PlayedMimicOfACommand:
        case BattleAim::PlayedMimicOfXMagic:
        case BattleAim::PlayedMimicOfAJump: {
            if (aim == BattleAim::PlayedMimicOfXMagic) {
                // A member seated not present — Gau on the Veldt, who comes back at the end — opens no menu.
                std::erase_if(slots, [&](int position) {
                    return !started.at(battle::BattlerSlot::character(position)).present;
                });
            }
            if (slots.size() < 2) {
                return false;
            }
            playEvery(drawnAfter());
            const MimicRemembers remembers = aim == BattleAim::PlayedMimicOfXMagic ? MimicRemembers::XMagic
                                             : aim == BattleAim::PlayedMimicOfAJump ? MimicRemembers::AJump
                                                                                     : MimicRemembers::ACommand;
            answerWith(scenario, started, slots, 0, BattleCommandId::MIMIC, std::nullopt, rng);
            memberAt(scenario, slots[0]).waitsForTheMimicOf = remembers;
            if (aim == BattleAim::PlayedMimicOfADanceOfNone) {
                answerWith(scenario, started, slots, 1, BattleCommandId::DANCE, AttackId::NONE, rng);
            } else if (aim == BattleAim::PlayedMimicOfXMagic) {
                game::CharacterRecord& caster = recordAt(scenario, started, slots[1]);
                if (static_cast<std::size_t>(caster.actor) >= game::kSpellLearners) {
                    return false;
                }
                game::Party& party = scenario.start.cells.party;
                party.spells[static_cast<std::size_t>(caster.actor)].progress[static_cast<std::size_t>(kXMagicSpell)] =
                    game::SpellProgress::kSpellLearned;
                caster.mp = std::max(caster.mp, static_cast<std::uint16_t>(getAttackProperties(kXMagicSpell).mpCost * 2));
                caster.maxMp = std::max(caster.maxMp, caster.mp);
                answerWith(scenario, started, slots, 1, BattleCommandId::X_MAGIC, std::nullopt, rng);
                // The row needs the X-Magic's second spell remembered and then mimicked: both members standing and
                // able to choose, the switch that leaves Magic alone in the rows cleared, the spell in the list
                // (a spell order past the menu's places most spells past it), and the monsters' HP whole, so the
                // first spell does not win the battle before the second is cast.
                makeAbleToAnswerAndCast(recordAt(scenario, started, slots[0]));
                makeAbleToAnswerAndCast(caster);
                scenario.start.switches.clear(game::kMagicOnlySwitch);
                if (party.config.spellOrder >= kSpellOrdersTheConfigMenuOffers) {
                    party.config.spellOrder = static_cast<std::uint8_t>(rng() % kSpellOrdersTheConfigMenuOffers);
                }
                for (int monster = 0; monster < battle::kMonsterSlots; ++monster) {
                    scenario.firstStep.hp[static_cast<std::size_t>(battle::BattlerSlot::monster(monster).index())].reset();
                }
            } else if (aim == BattleAim::PlayedMimicOfAJump) {
                answerWith(scenario, started, slots, 1, BattleCommandId::JUMP, std::nullopt, rng);
            }
            return true;
        }
        case BattleAim::PlayedMimicOfNothing:
            for (int position = 0; position < battle::kPartySlots; ++position) {
                scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)] = {};
            }
            play(scenario, slots[0], kMenuOpeningFrames);
            answerWith(scenario, started, slots, 0, BattleCommandId::MIMIC, std::nullopt, rng);
            return true;
        case BattleAim::PlayedJumpWithTheTopSlotHeld:
            playEvery(drawnAfter());
            answerWith(scenario, started, slots, 0, BattleCommandId::JUMP, std::nullopt, rng);
            memberAt(scenario, slots[0]).waitsForTheTopSlotHeld = true;
            return true;
        case BattleAim::PlayedUseLeavingOneFewer:
        case BattleAim::PlayedUseEmptyingItsPlace: {
            playEvery(drawnAfter());
            game::Party& party = scenario.start.cells.party;
            const bool emptying = aim == BattleAim::PlayedUseEmptyingItsPlace;
            const std::optional<ItemId> item =
                emptying ? itemOfAQuantity(party, [](std::uint8_t quantity) { return quantity == 1; }, 1)
                         : itemOfAQuantity(party, [](std::uint8_t quantity) { return quantity >= 2; }, 2);
            if (!item) {
                return false;
            }
            answerWith(scenario, started, slots, 0, BattleCommandId::ITEM, static_cast<AttackId>(*item), rng);
            return true;
        }
        case BattleAim::PlayedTradeListItemFirst:
        case BattleAim::PlayedTradeHandFirst:
        case BattleAim::PlayedSameItemPutBack:
        case BattleAim::PlayedHandsSwapped:
        case BattleAim::PlayedListPlacesSwapped:
        case BattleAim::PlayedListFullRecordDropped:
        case BattleAim::PlayedListFullFirstWeaponHandOverwritten:
            for (const int position : slots) {
                play(scenario, position, drawnAfter());
                memberAt(scenario, position).itemMenuTrade = true;
            }
            return true;
        case BattleAim::PlayedMuddledAfterItsMenuOpened:
        case BattleAim::PlayedZombieAfterItsMenuOpened: {
            const int position = slots[0];
            play(scenario, position, kMenuOpeningFrames + kAnswerAfterTheOpeningAtMost);
            // The first step the member's menu stands open, the status laid there on both sides.
            const PortBattle port = portBattle(scenario, text, sprites, sheets);
            const battle::BattlerSlot member = battle::BattlerSlot::character(position);
            for (std::size_t step = 0; step < port.steps.size(); ++step) {
                const battle::BattleState& state = port.steps[step];
                if (!state.at(member).inBattleMenu || state.outcome) {
                    continue;
                }
                const StatusSet added =
                    StatusSet::of(aim == BattleAim::PlayedMuddledAfterItsMenuOpened ? StatusId::CONFUSE : StatusId::ZOMBIE);
                scenario.portStatusWrites.push_back(StepStatusWrite{.step = step, .member = member, .added = added});
                StatusSet status = state.at(member).status;
                for (std::size_t byte = 0; byte < status.bytes.size(); ++byte) {
                    status.bytes[byte] = static_cast<std::uint8_t>(status.bytes[byte] | added.bytes[byte]);
                }
                const std::uint32_t at = cartridge::detail::slotIndex(member);
                scenario.cartridgeWrites.push_back(StepCellWrite{
                    .step = step, .at = cartridge::cells::kStatus12 + at, .bytes = {status.bytes[0], status.bytes[1]}});
                scenario.cartridgeWrites.push_back(StepCellWrite{
                    .step = step, .at = cartridge::cells::kStatus34 + at, .bytes = {status.bytes[2], status.bytes[3]}});
                return true;
            }
            return false;
        }
        default: break;
    }
    throw std::invalid_argument("no played battle is aimed at " + std::string{aimName(aim)});
}

}  // namespace

std::vector<std::string_view> playedBattleReached(const BattleScenario&, const BattleCheck& check) {
    std::vector<std::string_view> reached;
    for (const PlayedRow row : playedRowsOf(check.port)) {
        reached.push_back(kPlayedReachRows[row]);
    }
    return reached;
}

bool isPlayedAim(BattleAim aim) {
    const auto at = static_cast<std::size_t>(aim);
    return at >= kFirstPlayedAim && at < kFirstPlayedAim + kPlayedRows;
}

std::string_view playedAimName(BattleAim aim) { return isPlayedAim(aim) ? kPlayedReachRows[rowOf(aim)] : "nothing"; }

std::optional<BattleAim> playedAimFor(std::string_view row) {
    for (std::size_t at = 0; at < kPlayedRows; ++at) {
        if (kPlayedReachRows[at] == row) {
            return static_cast<BattleAim>(kFirstPlayedAim + at);
        }
    }
    return std::nullopt;
}

AimedBattle drawAimedPlayedBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                  BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge,
                                  BattleAim aim) {
    if (!isPlayedAim(aim)) {
        throw std::invalid_argument("no played battle is aimed at " + std::string{aimName(aim)});
    }
    const CharacterBattleSheets sheets = characterSheetsOf(cartridge);
    AimedBattle drawn{.aim = aim};
    for (int tried = 0; tried < kAimTries; ++tried) {
        drawn.scenario =
            drawAimedBattleScenario(rng, text, sprites, noDanceBackground, cartridge, BattleAim::None).scenario;
        drawn.scenario.played = drawPlayedMenus(rng, drawn.scenario, text, sprites);
        if (!giveTheAim(drawn.scenario, aim, rng, text, sprites, sheets)) {
            continue;
        }
        const PortBattle port = portBattle(drawn.scenario, text, sprites, sheets);
        const std::vector<PlayedRow> rows = playedRowsOf(port);
        const bool reached = std::find(rows.begin(), rows.end(), rowOf(aim)) != rows.end();
        if (reached) {
            drawn.reached = true;
            return drawn;
        }
    }
    return drawn;
}

}  // namespace ostinato::trace
