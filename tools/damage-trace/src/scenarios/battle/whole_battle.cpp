// The port's whole battle over a scenario: BattleSim ticked one frame at a time as the scenario's model
// spends them.

#include "scenarios/battle/whole_battle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "battle/battle_hooks.h"
#include "battle/battle_script.h"
#include "battle/battle_core.h"
#include "battle/battle_end.h"
#include "battle/battle_sim.h"
#include "cartridge/battle_run.h"
#include "battle/command_executor.h"
#include "battle/first_slot_sheet_tiles.h"
#include "battle/item_menu_writes.h"
#include "battle/items_obtained.h"
#include "battle/party_looks.h"
#include "battle/party_setup.h"
#include "battle/shown_battle.h"
#include "data/formations.h"
#include "data/rom_regions.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/game_version.h"
#include "ostinato/rom_asset.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"

#include "retropp/memory_region.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/lay/item_records.h"
#include "cartridge/read/requests.h"
#include "scenarios/battle/equipment_change.h"
#include "scenarios/battle/records.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

namespace {

// What the Item menu leaves on a frame, for the cartridge's side to lay as the frame begins: the member's hands and
// the list as the port's items now hold them.
cartridge::ItemMenuChange itemMenuChangeOf(const battle::BattleState& state, int position, bool flagged) {
    const auto at = static_cast<std::size_t>(position);
    cartridge::ItemMenuChange change{.slot = position,
                                     .weaponHand = battle::recordOf(state.inventory.weaponHands[at]),
                                     .shieldHand = battle::recordOf(state.inventory.shieldHands[at]),
                                     .equipmentChangeFlagged = flagged};
    std::transform(state.inventory.items.begin(), state.inventory.items.end(), change.inventory.begin(),
                   [](const battle::BattleItem& item) { return battle::recordOf(item); });
    return change;
}

bool isVictoryEvent(const battle::BattleRequest& request) {
    const auto* script = std::get_if<battle::RunBattleScript>(&request);
    if (script == nullptr || script->commands.size() != 1) {
        return false;
    }
    const auto* event = std::get_if<battle::BattleEventPlays>(&script->commands.front());
    return event != nullptr && event->event == battle::kVictoryEvent;
}

bool closesMenu(const battle::BattleRequest& request, int position) {
    const auto* close = std::get_if<battle::CloseBattleMenu>(&request);
    return close != nullptr && close->character.position() == position;
}

}  // namespace

bool scriptStopsTime(const battle::RunBattleScript& script) {
    for (const battle::BattleScriptCommand& command : script.commands) {
        const auto* event = std::get_if<battle::BattleEventPlays>(&command);
        if (event != nullptr && cartridge::battleEventStopsTime(event->event)) {
            return true;
        }
    }
    return false;
}

namespace {

std::string menu(const char* what, int position, bool controlling = false) {
    return std::string{what} + " menu " + std::to_string(position) + (controlling ? " controlling" : "");
}

std::string scriptText(const std::vector<std::string>& lines) {
    std::string text = "script:";
    for (std::size_t i = 0; i < lines.size(); ++i) {
        text += (i == 0 ? " " : "; ") + lines[i];
    }
    return text;
}

}  // namespace

std::optional<std::string> requestShown(const battle::BattleRequest& request, const TextCorpus& text) {
    return std::visit(
        [&text](const auto& shown) -> std::optional<std::string> {
            using Shown = std::decay_t<decltype(shown)>;
            if constexpr (std::is_same_v<Shown, battle::OpenBattleMenu>) {
                return menu("open", shown.character.position(), shown.controllingMonster);
            } else if constexpr (std::is_same_v<Shown, battle::CloseBattleMenu>) {
                return menu("close", shown.character.position());
            } else if constexpr (std::is_same_v<Shown, battle::RefreshBattleMenu>) {
                return menu("refresh", shown.character.position());
            } else if constexpr (std::is_same_v<Shown, battle::RunBattleScript>) {
                if (battle::onlyAWait(shown)) {
                    return std::nullopt;
                }
                return scriptText(scriptShown(shown.commands, text));
            } else if constexpr (std::is_same_v<Shown, battle::RefreshMonsterNames>) {
                return "monster names";
            } else if constexpr (std::is_same_v<Shown, battle::OpenBattleScene>) {
                return "open the scene";
            } else if constexpr (std::is_same_v<Shown, battle::ScrollFinalBattleBackground>) {
                return "scroll the background";
            } else if constexpr (std::is_same_v<Shown, battle::CloseBattleScene>) {
                return "close the scene";
            } else if constexpr (std::is_same_v<Shown, battle::AddItemObtained>) {
                return "item obtained " + std::to_string(static_cast<int>(shown.item));
            } else {
                return "fanfare";
            }
        },
        request);
}

std::vector<std::string> requestsShown(std::span<const battle::BattleRequest> requests, bool won,
                                       const TextCorpus& text) {
    std::vector<std::string> shown;
    for (std::size_t i = 0; i < requests.size(); ++i) {
        // A win's celebration: every menu closing, first slot first — the wrap-up closes them last slot
        // first — the menus' closing wait, then the fanfare and battle event 1 where they were asked for.
        bool celebration = won && i + battle::kPartySlots <= requests.size();
        for (int position = 0; celebration && position < battle::kPartySlots; ++position) {
            celebration = closesMenu(requests[i + static_cast<std::size_t>(position)], position);
        }
        if (celebration) {
            i += battle::kPartySlots;
            if (const auto* wait = i < requests.size() ? std::get_if<battle::RunBattleScript>(&requests[i]) : nullptr;
                wait != nullptr && battle::onlyAWait(*wait)) {
                ++i;
            }
            if (i < requests.size() && std::holds_alternative<battle::VictoryFanfare>(requests[i])) {
                ++i;
            }
            if (i < requests.size() && isVictoryEvent(requests[i])) {
                ++i;
            }
            --i;
            shown.emplace_back("celebration");
            continue;
        }
        if (const std::optional<std::string> request = requestShown(requests[i], text)) {
            shown.push_back(*request);
        }
    }
    return shown;
}

std::optional<std::string> callShown(const GraphicsCall& call, std::span<const ScriptCommandRead> script,
                                     const TextCorpus& text) {
    const std::vector<battle::BattleRequest> requests = cartridge::requestsOf(call, script);
    const std::vector<std::string> shown = requestsShown(requests, true, text);
    if (shown.size() > 1) {
        throw std::logic_error("graphics command " + std::to_string(call.command) + " shows as " +
                               std::to_string(shown.size()) + " requests");
    }
    return shown.empty() ? std::nullopt : std::optional<std::string>{shown.front()};
}

void layFirstStep(battle::BattleState& state, const FirstStepLaid& laid) {
    for (std::size_t index = 0; index < state.battlers.size(); ++index) {
        battle::Battler& battler = state.battlers[index];
        const StatusSet& added = laid.statusesAdded[index];
        for (std::size_t byte = 0; byte < battler.status.bytes.size(); ++byte) {
            battler.status.bytes[byte] = static_cast<std::uint8_t>(battler.status.bytes[byte] | added.bytes[byte]);
        }
        // What Muddled's set handler leaves beside the bit (SetStatus_0d :11366-11383): the battler drawn
        // facing the other way, and a party member's statuses marked changed. Berserk's leaves nothing
        // (SetStatusTbl :11673, SetStatusNoEffect).
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(index));
        if (added.has(StatusId::CONFUSE)) {
            state.flippedByControl.add(slot);
            if (slot.isCharacter()) {
                state.statusChanged.add(slot);
            }
        }
        if (laid.hp[index]) {
            battler.hp = *laid.hp[index];
        }
    }
    // A morph under way, as UpdateMorph leaves a member it has just morphed (:1679-1756).
    if (laid.morph) {
        battle::Battler& member = state.at(laid.morph->member);
        member.status.set(StatusId::MORPH);
        for (battle::MenuCommand& row : member.commands) {
            if (row.command == BattleCommandId::MORPH) {
                row.command = BattleCommandId::REVERT;
            }
        }
        state.morphedBattler = laid.morph->member;
        state.morphCounter = laid.morph->counter;
        state.morphCounterSpeed = laid.morph->speed;
        if (laid.morph->toldToThePresentation) {
            state.statusesForThePresentation[static_cast<std::size_t>(laid.morph->member.position())] = member.status;
        }
    }
    if (laid.gauge) {
        state.at(laid.gauge->member).gauge.counter = laid.gauge->counter;
    }
}

std::string differences(const battle::PartyLooks& port, const battle::PartyLooks& guest) {
    // A slot with no sheet loaded reads as the graphics byte of no graphics.
    constexpr int kNoSheet = 0xFF;
    const auto sheet = [](const battle::PartyMemberLook& look) {
        return look.sheetLoaded ? static_cast<int>(*look.sheetLoaded) : kNoSheet;
    };
    std::string out;
    for (std::size_t slot = 0; slot < port.members.size(); ++slot) {
        const std::string of = "party slot " + std::to_string(slot) + "'s ";
        detail::addLine(out, (of + "sheet loaded").c_str(), sheet(port.members[slot]), sheet(guest.members[slot]));
        detail::addLine(out, (of + "Clear look").c_str(), port.members[slot].clearLook, guest.members[slot].clearLook);
        detail::addLine(out, (of + "vanish fade left").c_str(), port.members[slot].vanishFadeLeft,
                guest.members[slot].vanishFadeLeft);
    }
    detail::addLine(out, "a vanish fade under way", port.vanishFading, guest.vanishFading);
    detail::addLine(out, "the slot the next look refresh is for", port.nextLookSlot, guest.nextLookSlot);
    detail::addLine(out, "the slot whose vanish fade counts next", port.fadeTurn, guest.fadeTurn);
    return out;
}

namespace {

// Whether `script` holds the formation change that scrolls the final battle's background on.
bool scrollsTheBackgroundOn(const battle::RunBattleScript& script) {
    return std::any_of(script.commands.begin(), script.commands.end(), [](const battle::BattleScriptCommand& command) {
        const auto* change = std::get_if<battle::FormationChanges>(&command);
        return change != nullptr && change->scrollBackground;
    });
}

// Whether Mimic's memory is as the start left it: no command remembered since.
bool rememberedTheStart(const battle::MimicMemory& mimic, const battle::MimicMemory& start) {
    return mimic.last.command == start.last.command && mimic.last.attack == start.last.attack &&
           mimic.last.targets == start.last.targets && mimic.secondSpell.has_value() == start.secondSpell.has_value() &&
           mimic.replayJump == start.replayJump;
}

// Whether a played member's answer waits for a frame its aim names.
bool aimedAnswer(const PlayedMember& played) {
    return played.landsOn || played.waitsForTheMimicOf || played.waitsForTheTopSlotHeld;
}

// The quantity of the battle inventory's first place holding `item`, from place 0, or nothing when none does.
std::optional<std::uint8_t> firstQuantityOf(const battle::BattleState& state, ItemId item) {
    for (const battle::BattleItem& place : state.inventory.items) {
        if (place.item == item) {
            return place.quantity;
        }
    }
    return std::nullopt;
}

// `record` as it lands on frame `frame` of kind `kind`, read from `state` as the frame begins.
PlayedLanding landingOf(const battle::BattleState& state, const battle::PlayerAction& record, LandingFrame kind,
                        std::uint64_t frame, std::size_t stepsBefore, bool timeStopped,
                        const battle::MimicMemory& mimicAtTheStart) {
    const battle::Battler& member = state.at(record.character);
    const std::optional<battle::ActionPlace>& holder = state.topActionSlot.holder;
    PlayedLanding landing{.frame = frame,
                          .kind = kind,
                          .record = record,
                          .stepsBefore = stepsBefore,
                          .standing = member.present && !member.status.hasAny(battle::kFallen),
                          .muddled = member.status.has(StatusId::CONFUSE),
                          .zombie = member.status.has(StatusId::ZOMBIE),
                          .mimicking = state.mimicking,
                          .mimicRemembersTheStart = rememberedTheStart(state.mimic, mimicAtTheStart),
                          .mimic = state.mimic,
                          .lastDanceNone = !state.lastDance,
                          .memberDancesNone = !member.dance,
                          .topSlotHeldByAnother = topSlotHolder(state) != nullptr && holder &&
                                                  holder->battler != record.character,
                          .timeStopped = timeStopped,
                          .endUnderWay = state.outcome.has_value()};
    if (record.command == BattleCommandId::ITEM || record.command == BattleCommandId::THROW) {
        landing.quantityBefore = firstQuantityOf(state, static_cast<ItemId>(record.attack));
    }
    return landing;
}

}  // namespace

const battle::Action* topSlotHolder(const battle::BattleState& state) {
    const std::optional<battle::ActionPlace>& holder = state.topActionSlot.holder;
    if (!holder) {
        return nullptr;
    }
    const std::deque<battle::Action>& list =
        holder->list == battle::ActionList::Immediate      ? state.immediateActions
        : holder->list == battle::ActionList::Counterattack ? state.at(*holder->battler).counterActions
                                                             : state.at(*holder->battler).actions;
    return holder->position < list.size() ? &list[holder->position] : nullptr;
}

CharacterBattleSheets characterSheetsOf(const assets::HiRomImage& cartridge) {
    const auto spriteSheets = romRegion(RomAsset::MAP_SPRITE_GFX, Language::EN);
    const auto palettes = romRegion(RomAsset::BATTLE_CHAR_PAL, Language::EN);
    if (!spriteSheets || !palettes) {
        throw std::runtime_error("the party's sprite sheets have no known place on this cartridge");
    }
    return CharacterBattleSheets{cartridge.read(*spriteSheets), cartridge.read(*palettes)};
}

PortBattle portBattle(const BattleScenario& scenario, const TextCorpus& text, const MonsterSprites& sprites,
                      const CharacterBattleSheets& sheets) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, text, sprites};
    battle::BattleStart start = scenario.start.start;
    start.byteAboveRngPosition = scenario.start.byteAboveRngPosition;
    battle::BattleSim sim{start, scenario.start.cells.party, scenario.start.switches, text, sprites, executor};
    PortBattle port;
    port.keptARun = sim.run() != nullptr;
    if (scenario.shownFromTheCartridgeAtTheStart) {
        sim.showTheRunFromTheFirstTick();
        port.shownFromTheStart = true;
    }
    // The run's cells as they stand, read as the cartridge's side reads a step's.
    const auto cellsOfTheRun = [&] {
        BattleCells cells{};
        const std::vector<std::uint8_t> bytes = sim.run()->machine().vm().read(
            retropp::MemoryRegion{.at = cartridge::cells::kWorkRam, .size = static_cast<std::uint32_t>(cells.size())});
        std::copy(bytes.begin(), bytes.end(), cells.begin());
        return cells;
    };
    // The frames the presentation still has to play: the opening's, the scripts' and the wrap-up's wait. A
    // tick with none left is the loop's frame wait. A frame that refreshes a party member's look says so
    // (Frame::refreshesALook): the loop's frame wait, each of the wrap-up's, and the four of a script's tail.
    struct Playing {
        Frame frame;
        // One of the opening's frames: the opening ends on the first idle frame after them, which is the loop's first
        // frame wait's, so none of them is played idle.
        bool opening = false;
        // The last frame of the final battle's scroll, played with time stopped in the script that follows the
        // scroll's request (_c19275 btlgfx_main.asm:22102-22104): the party may run again once it has played.
        bool endsTheScroll = false;
        // The frame after which the party's sheets are loaded again: the formation change that scrolls the
        // final battle's background on loads them as the scroll ends (GfxCmd_12 :22121-22124, _c19275 :22093).
        bool loadsThePartysSheetsAfter = false;
        // The kind of frame a record landing on it lands on.
        LandingFrame kind = LandingFrame::AScriptsOwnFrame;
    };
    std::deque<Playing> playing;
    std::size_t scripts = 0;
    // The final battle's scroll asked for: the script that follows plays it, and the party does not run until
    // it has played.
    bool scrolling = false;
    // The party's looks, kept as the presentation keeps them (battle::tickBattlePresentation): this run
    // stands in for it.
    battle::PartyLooks looks;
    // The player's pressed A, handed to the battle on the next frame.
    std::vector<battle::PlayerAction> pressed;
    // A battle with a player: the generator its records and trades are drawn from, in the order the run comes to them,
    // and each played member's answer and trade to come, by the frame each falls on.
    std::mt19937 player{scenario.played.seed};
    std::array<std::optional<std::uint64_t>, battle::kPartySlots> answerOn{};
    std::array<std::optional<std::uint64_t>, battle::kPartySlots> tradeOn{};
    // An aimed member's answer waits for the frame it is aimed at; with stopsTimeUntilTheAnswer its stop stands from
    // the frame its window has opened on until the record lands.
    std::array<std::optional<std::uint64_t>, battle::kPartySlots> stopsFrom{};
    // Mimic's memory as the start left it.
    const battle::MimicMemory mimicAtTheStart = sim.state().mimic;
    // The frames a played member's sub-menu stops battle time on are the run's, and the run's alone clears the stop.
    bool timeStoppedByThePlayer = false;
    // Which played member's menu holds the stop on each frame of it, the first to set it.
    std::map<std::uint64_t, std::size_t> stopHeldBy;
    const auto stopOn = [&](std::uint64_t first, std::uint64_t last, std::size_t position) {
        for (std::uint64_t frame = first; frame <= last; ++frame) {
            port.played.timeStops.insert(frame);
            stopHeldBy.try_emplace(frame, position);
        }
    };
    const auto answerTheMenuOf = [&](battle::BattlerSlot member) {
        const PlayedMember& played = scenario.played.members[static_cast<std::size_t>(member.position())];
        const auto position = static_cast<std::size_t>(member.position());
        if (!played.played || answerOn[position]) {
            return;
        }
        // The menu opened on the frame whose tick asked for it, the one just played.
        const std::uint64_t opened = port.frames == 0 ? 0 : port.frames - 1;
        const std::uint64_t answer = opened + static_cast<std::uint64_t>(played.answerAfterFrames);
        answerOn[position] = answer;
        if (played.itemMenuTrade && played.answerAfterFrames > 1) {
            tradeOn[position] = opened + 1 + player() % static_cast<std::uint64_t>(played.answerAfterFrames - 1);
        }
        if (played.stopsTimeUntilTheAnswer) {
            stopsFrom[position] = opened + static_cast<std::uint64_t>(kMenuOpeningFrames);
            return;
        }
        if (aimedAnswer(played)) {
            return;
        }
        // The command's stop, from A on the command to the menu's close: before the record, on its frame and while the
        // menu closes after it. A stop stands on no frame already played: the first it can stand on is the frame about
        // to run, the one after the menu's opening frame.
        const std::uint64_t firstUnplayed = port.frames;
        const std::uint64_t ownStop =
            std::max(firstUnplayed, answer - std::min(answer, static_cast<std::uint64_t>(played.subMenuFrames)));
        if (played.subMenuFrames > 0) {
            stopOn(ownStop, answer + static_cast<std::uint64_t>(played.menuClosingFrames), position);
        }
        // A window left with B stops time while open, closing endsBeforeTheStop frames before the command's stop, or
        // before the record with none.
        if (const std::optional<AbandonedWindow>& window = played.abandonedWindow) {
            const auto gap = static_cast<std::uint64_t>(window->endsBeforeTheStop);
            if (ownStop > firstUnplayed + gap) {
                const std::uint64_t last = ownStop - 1 - gap;
                const std::uint64_t first =
                    std::max(firstUnplayed, last + 1 - std::min(last + 1, static_cast<std::uint64_t>(window->frames)));
                stopOn(first, last, position);
            }
        }
    };
    // The battle's end closes the menus on the frame of its first CloseBattleMenu: a stop standing then ends the
    // closing frames of the member holding it after that frame, and no stop drawn past them stands.
    bool menusClosedByTheEnd = false;
    const auto closeTheMenusAtTheEnd = [&] {
        menusClosedByTheEnd = true;
        stopsFrom = {};
        const std::uint64_t closed = port.frames == 0 ? 0 : port.frames - 1;
        const auto held = stopHeldBy.find(closed);
        const bool standing = port.played.timeStops.contains(closed);
        port.aStopCutByTheEnd = port.aStopCutByTheEnd || standing;
        std::erase_if(port.played.timeStops, [&](std::uint64_t frame) { return frame > closed; });
        if (standing && held != stopHeldBy.end()) {
            const int closing = scenario.played.members[held->second].menuClosingFrames;
            for (int after = 1; after <= closing; ++after) {
                port.played.timeStops.insert(closed + static_cast<std::uint64_t>(after));
            }
        }
    };
    // Whether an aimed member's answer, due from answerOn, may land on this frame of kind `kind`: the frame its aim
    // names, with what Mimic remembers and the top slot as it asks.
    const auto aimedFrame = [&](const PlayedMember& played, battle::BattlerSlot member, LandingFrame kind) {
        const battle::BattleState& state = sim.state();
        if (played.landsOn && kind != *played.landsOn) {
            return false;
        }
        if (const std::optional<MimicRemembers> wanted = played.waitsForTheMimicOf) {
            const battle::MimicMemory& mimic = state.mimic;
            if (rememberedTheStart(mimic, mimicAtTheStart)) {
                return false;
            }
            const bool held = *wanted == MimicRemembers::AJump    ? mimic.replayJump
                              : *wanted == MimicRemembers::XMagic ? !mimic.replayJump && mimic.secondSpell.has_value()
                                                                  : !mimic.replayJump && !mimic.secondSpell;
            if (!held) {
                return false;
            }
        }
        if (played.waitsForTheTopSlotHeld) {
            const std::optional<battle::ActionPlace>& holder = state.topActionSlot.holder;
            if (topSlotHolder(state) == nullptr || (holder && holder->battler == member)) {
                return false;
            }
        }
        return true;
    };
    // What a played member does on this frame, before its tick: a trade in the Item menu, then its record, drawn from
    // the battle as it stands. A member whose rows let it choose nothing leaves the menu open.
    const auto playTheMembersOnThisFrame = [&](LandingFrame kind) {
        battle::BattleState& state = sim.state();
        // Answered together: every played member's answer due, so all land on this frame.
        bool togetherDue = scenario.played.answeredTogether;
        for (int position = 0; position < battle::kPartySlots && togetherDue; ++position) {
            const auto at = static_cast<std::size_t>(position);
            if (scenario.played.members[at].played) {
                togetherDue = answerOn[at] && *answerOn[at] <= port.frames;
            }
        }
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::BattlerSlot member = battle::BattlerSlot::character(position);
            const auto at = static_cast<std::size_t>(position);
            const PlayedMember& played = scenario.played.members[at];
            if (tradeOn[at] == port.frames) {
                tradeOn[at].reset();
                const ItemMenuWrite written = drawHandsAsTheItemMenuLeavesThem(player, state, member);
                // The flag alone is the menu's at A on a hand; every other write sets it or not itself.
                if (written.form == ItemMenuWrite::Form::TheFlagAlone) {
                    state.equipmentChangeFlags[at] = battle::kEquipmentChangedByTheItemMenu;
                }
                cartridge::ItemMenuChange change = itemMenuChangeOf(state, position, flagsTheMember(written));
                // With the list full and the list item chosen first the old record lands on the first party slot's
                // weapon hand.
                if (written.form == ItemMenuWrite::Form::HandTraded && written.listFull &&
                    written.chosenFirst == battle::ChosenFirst::TheListItem && position != 0) {
                    change.firstWeaponHand = battle::recordOf(state.inventory.weaponHands[0]);
                }
                port.played.trades[port.frames] = change;
                port.itemMenuWrites[port.frames] = written;
            }
            // A command chosen as the window opened stops battle time until its record lands.
            if (stopsFrom[at] && *stopsFrom[at] <= port.frames) {
                stopOn(port.frames, port.frames, at);
            }
            bool answers = answerOn[at] == port.frames;
            if (answerOn[at] && (aimedAnswer(played) || played.stopsTimeUntilTheAnswer ||
                                 scenario.played.answeredTogether)) {
                const std::uint64_t due = *answerOn[at];
                if (due + kLandingWaitAtMost < port.frames) {
                    answerOn[at].reset();
                    stopsFrom[at].reset();
                }
                answers = answerOn[at] && due <= port.frames && aimedFrame(played, member, kind) &&
                          (!scenario.played.answeredTogether || togetherDue);
            }
            if (answers) {
                answerOn[at].reset();
                const std::optional<battle::PlayerAction> record =
                    played.command ? drawPlayerRecordOf(player, state, member, *played.command, played.attack)
                                   : drawPlayerRecord(player, state, member);
                if (record) {
                    pressed.push_back(*record);
                    port.played.records[port.frames].push_back(*record);
                    port.landings.push_back(landingOf(
                        state, *record, kind, port.frames, port.steps.size(),
                        state.config.waitMode && port.played.timeStops.contains(port.frames), mimicAtTheStart));
                    if (stopsFrom[at]) {
                        stopsFrom[at].reset();
                        stopOn(port.frames + 1, port.frames + static_cast<std::uint64_t>(played.menuClosingFrames), at);
                    }
                    // An Item or Throw record's item leaves the list as the menu writes the record, before the
                    // frame's clock takes it in; a trade on the same frame is laid with the list after both.
                    if (record->command == BattleCommandId::ITEM || record->command == BattleCommandId::THROW) {
                        battle::useAnItemFromTheList(state, static_cast<ItemId>(record->attack));
                        port.landings.back().quantityAfter = firstQuantityOf(state, static_cast<ItemId>(record->attack));
                        const auto traded = port.played.trades.find(port.frames);
                        if (traded == port.played.trades.end()) {
                            port.played.trades[port.frames] = itemMenuChangeOf(state, position, false);
                        } else {
                            traded->second.inventory = itemMenuChangeOf(state, traded->second.slot, false).inventory;
                        }
                    }
                }
            }
        }
        const bool stopped = port.played.timeStops.contains(port.frames);
        if (stopped != timeStoppedByThePlayer) {
            state.timeStoppedByMenu = stopped;
            timeStoppedByThePlayer = stopped;
        }
    };
    const auto take = [&] {
        for (battle::BattleRequest& request : sim.takeRequests()) {
            if (std::holds_alternative<battle::OpenBattleScene>(request)) {
                for (const Frame& frame : scenario.model.openingFrames()) {
                    playing.push_back(Playing{.frame = frame, .opening = true, .kind = LandingFrame::TheOpening});
                }
                // The opening's looks: cleared, every sheet loaded, a fade turn and a look refresh for each
                // party slot, and one refresh more.
                looks.members = {};
                looks.vanishFading = false;
                looks.nextLookSlot = 0;
                battle::loadPartySheets(looks, battle::shownBattleOf(sim.state()), sheets);
                // The opening steps the load's count back one before its rounds (InitCharGfx :8493).
                looks.fadeTurn = 0;
                for (int slot = 0; slot < battle::kPartySlots; ++slot) {
                    battle::countVanishFade(looks);
                    battle::refreshPartyMemberLook(looks, battle::shownBattleOf(sim.state()), sheets);
                }
                battle::refreshPartyMemberLook(looks, battle::shownBattleOf(sim.state()), sheets);
                // The loop's first frame wait comes after them, and its interrupt writes the cell below the first
                // record over whatever their loads left there.
                looks.actorLeftBelowTheRecords.reset();
            } else if (std::holds_alternative<battle::ScrollFinalBattleBackground>(request)) {
                scrolling = true;
                // The scroll's frames and the one the next stage's start crosses: the graphics program's own, with
                // neither the clock nor a look refresh (BtlGfx_0c btlgfx_main.asm:120-149); the port's battle starts
                // the stage on the last of them, and the stage's script follows.
                playing.insert(playing.end(), static_cast<std::size_t>(battle::kFramesFromTheScrollToTheNextStage),
                               Playing{.frame = Frame{}, .kind = LandingFrame::AnotherFrame});
                // The scroll cuts every vanish fade's count.
                for (battle::PartyMemberLook& look : looks.members) {
                    look.vanishFadeLeft = 0;
                }
            } else if (const auto* names = std::get_if<battle::RefreshMonsterNames>(&request)) {
                // The names' redraw takes one frame with the clock and no look refreshed (UpdateMonsterNames
                // btlgfx_main.asm:331-336); an update that draws nothing takes none.
                if (names->takesAFrame) {
                    playing.push_back(Playing{.frame = Frame{.clockCalled = true}, .kind = LandingFrame::AnotherFrame});
                }
            } else if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
                const battle::BattleState& state = sim.state();
                // A won battle's celebration: the port's own end's, or the celebration call the run shown is parked at.
                const bool celebrating =
                    sim.shownFromTheCartridge()
                        ? sim.run()->parkedAnswer() == cartridge::Battle::Answer::TheCelebration
                        : state.ending && state.outcome && std::holds_alternative<battle::BattleWon>(*state.outcome);
                if (const std::optional<battle::OnlyAWait> wait = battle::onlyAWait(*script)) {
                    // A wait takes no place among the scripts, each of its frames with the clock. The
                    // graphics program's own is the celebration's menus closing, as many frames as the
                    // model gives them; the battle's own is the wrap-up's, its own count, each frame a
                    // frame wait that refreshes a look.
                    if (!wait->theBattlesOwn) {
                        for (const Frame& frame : scenario.model.celebrationMenuFrames()) {
                            playing.push_back(Playing{.frame = frame, .kind = LandingFrame::TheCelebration});
                        }
                    } else {
                        port.wrapUpWaitFrom = port.frames + playing.size();
                        playing.insert(playing.end(), static_cast<std::size_t>(wait->frames),
                                       Playing{.frame = Frame{.clockCalled = true, .refreshesALook = true},
                                               .kind = LandingFrame::AWrapUpWait});
                    }
                } else {
                    // A won battle's celebration with the fanfare: the fanfare's two frames, the clock
                    // called on each, before event 1's script.
                    if (celebrating && isVictoryEvent(request)) {
                        for (const Frame& frame : scenario.model.celebrationFanfareFrames()) {
                            playing.push_back(Playing{.frame = frame, .kind = LandingFrame::TheCelebration});
                        }
                    }
                    const ScriptTime time = scrolling                   ? ScriptTime::StoppedThenRunning
                                            : scriptStopsTime(*script) ? ScriptTime::Stopped
                                                                       : ScriptTime::Running;
                    const std::vector<Frame> frames = scenario.model.scriptFrames(scripts++, time);
                    const std::size_t before = playing.size();
                    const std::size_t own = frames.size() - static_cast<std::size_t>(battle::kScriptTailFrames);
                    for (std::size_t frame = 0; frame < frames.size(); ++frame) {
                        playing.push_back(Playing{.frame = frames[frame],
                                                  .kind = frame < own ? LandingFrame::AScriptsOwnFrame
                                                                      : LandingFrame::AScriptsTail});
                    }
                    // The scroll ends after the script's frames with time stopped, at once when the model gives
                    // it none; the formation change that scrolls the background on loads the party's sheets
                    // again there.
                    const bool reloads = scrollsTheBackgroundOn(*script);
                    if (scrolling) {
                        const auto stopped = static_cast<std::size_t>(
                            std::find_if(frames.begin(), frames.begin() + static_cast<std::ptrdiff_t>(own),
                                         [](const Frame& frame) { return frame.clockCalled; }) -
                            frames.begin());
                        if (stopped == 0) {
                            scrolling = false;
                            if (reloads) {
                                battle::loadPartySheets(looks, battle::shownBattleOf(sim.state()), sheets);
                            }
                        } else {
                            playing[before + stopped - 1].endsTheScroll = true;
                            playing[before + stopped - 1].loadsThePartysSheetsAfter = reloads;
                        }
                    } else if (reloads) {
                        if (own > 0) {
                            playing[before + own - 1].loadsThePartysSheetsAfter = true;
                        } else {
                            battle::loadPartySheets(looks, battle::shownBattleOf(sim.state()), sheets);
                        }
                    }
                }
            }
            // A played member's menu is answered at its frame. From the hand-over on, the harness's player presses A
            // at a party member's menu: the action read off the run's cells and the battle shown.
            const auto* menu = std::get_if<battle::OpenBattleMenu>(&request);
            if (menu != nullptr && !menu->controllingMonster) {
                answerTheMenuOf(menu->character);
            }
            if (!menusClosedByTheEnd && std::holds_alternative<battle::CloseBattleMenu>(request) && sim.state().outcome) {
                closeTheMenusAtTheEnd();
            }
            if (menu != nullptr && !menu->controllingMonster && scenario.model.pressesAFromTheHandOver &&
                sim.shownFromTheCartridge()) {
                const BattleCells cells = cellsOfTheRun();
                if (const std::optional<battle::PlayerAction> action =
                        pressedA(menu->character, cells, sim.shown().monstersStanding)) {
                    pressed.push_back(*action);
                }
            }
            port.requests.push_back(std::move(request));
        }
    };
    take();
    // What the graphics program's interrupt sets as a frame begins: the countdown run out, and the party
    // running; and the facings it hands over, kept for the cartridge's run.
    const auto beginFrame = [&](Frame played) {
        battle::BattleState& state = sim.state();
        port.facings.push_back(cartridge::detail::maskOf(state.facingRight));
        port.morphed.push_back(state.morphedBattler.has_value());
        if (scenario.model.timerRunsOutAt == port.frames) {
            state.eventTimerExpired = true;
        }
        // The celebration stops the party's running for the rest of a win; once the run is the battle shown, its own
        // battle program says whether the running is stopped.
        const bool celebrated = state.ending && std::holds_alternative<battle::BattleWon>(*state.outcome) &&
                                state.ending->next != battle::BattleEndPart::StepBack &&
                                state.ending->next != battle::BattleEndPart::Celebration;
        const bool stopped = sim.shownFromTheCartridge() ? sim.run()->runningStopped() : (celebrated || scrolling);
        state.partyRunning =
            scenario.model.partyRuns(port.frames, getFormationAux(state.formation).runningDisabled(), stopped, played);
        // The interrupt counts the vanish fade on every frame. The first party member's tiles take in what
        // the battle wrote past the records since the last frame, unless a load has laid them since the
        // battle last ran: then the tiles are the newer, and the battle takes them at its next tick.
        battle::countVanishFade(looks);
        if (!looks.pastTheRecordsFromTheSheet) {
            battle::writePastTheRecordsInto(looks.firstSlotTiles, state.pastTheRecords);
        }
    };
    // One frame: the interrupt's part, the look refresh of a whole frame of the graphics program, then the
    // battle's tick, which first takes what the first member's sheet left past the records and the data bank
    // the refresh's load left below the first record. A step's frame records that hand. The frame whose tick gives
    // the battle its outcome is kept.
    const auto playFrame = [&](Frame played, bool idle, bool aStep, LandingFrame kind) {
        beginFrame(played);
        playTheMembersOnThisFrame(kind);
        if (played.refreshesALook) {
            battle::refreshPartyMemberLook(looks, battle::shownBattleOf(sim.state()), sheets);
        }
        if (aStep) {
            port.handedBelowTheRecords.push_back(looks.actorLeftBelowTheRecords);
        }
        const bool hadItsOutcome = sim.state().outcome.has_value();
        sim.tick({.timeRunning = played.clockCalled,
                  .presentationIdle = idle,
                  .lookRefreshed = played.refreshesALook,
                  .playerActions = std::exchange(pressed, {}),
                  .pastTheRecords = std::exchange(looks.pastTheRecordsFromTheSheet, std::nullopt),
                  .actorLeftBelowTheRecords = std::exchange(looks.actorLeftBelowTheRecords, std::nullopt)});
        if (!hadItsOutcome && sim.state().outcome) {
            port.outcomeFrame = port.frames;
        }
        ++port.frames;
        take();
    };
    // The opening plays out before the loop's first frame wait: none of its frames is the battle's.
    const std::size_t openingFrames = playing.size();
    for (std::size_t frame = 0; frame < openingFrames && !sim.result(); ++frame) {
        const Frame played = playing.front().frame;
        playing.pop_front();
        playFrame(played, false, false, LandingFrame::TheOpening);
    }
    // The run shown settled: it closed, stalled or reset.
    const auto settled = [&] {
        const std::optional<cartridge::HandedCourse> course = sim.handedCourse();
        return course && *course != cartridge::HandedCourse::Running;
    };
    while (!sim.result() && !settled()) {
        if (port.frames >= scenario.frameCap) {
            port.timedOut = true;
            break;
        }
        Frame played{.clockCalled = true};
        bool idle = true;
        bool endsTheScroll = false;
        bool loadsThePartysSheetsAfter = false;
        bool aStep = false;
        LandingFrame kind = LandingFrame::AnotherFrame;
        if (playing.empty()) {
            if (sim.shownFromTheCartridge()) {
                // The run shown waits on this frame: a loop frame wait, whose cells were taken as the battle program
                // reached it; a wrap-up's wait, one frame; or the first idle frame after an opening's, which ends the
                // opening and is the loop's first frame wait's. Each refreshes a look.
                const cartridge::Battle::Answer parked = sim.run()->parkedAnswer();
                played.refreshesALook = parked == cartridge::Battle::Answer::TheLoopsWait ||
                                        parked == cartridge::Battle::Answer::AWrapUpWait ||
                                        parked == cartridge::Battle::Answer::TheOpening;
            } else if (!sim.state().outcome) {
                // The loop's frame wait. Once the battle has its outcome the loop takes no step: every tick
                // after it plays the end's frames.
                if (port.steps.empty()) {
                    layFirstStep(sim.state(), scenario.firstStep);
                }
                // The step's state as the loop is about to read it: with what a load laid past the records
                // since the battle's last tick, which the tick takes before anything else, and the byte below the
                // records as the step's refresh read it, written after the tick.
                aStep = true;
                kind = LandingFrame::TheLoopsWait;
                port.steps.push_back(sim.state());
                // The loop is entered as its first frame wait comes, in the tick about to run: a step's record is the
                // state as the wait finds it, with the loop's first advance made.
                if (!sim.loopEntered()) {
                    battle::enterTheLoop(port.steps.back());
                }
                if (looks.pastTheRecordsFromTheSheet) {
                    port.steps.back().pastTheRecords = *looks.pastTheRecordsFromTheSheet;
                }
                port.looks.push_back(looks);
                port.stepFrames.push_back(port.frames);
                port.stepRequests.push_back(port.requests.size());
                played.refreshesALook = true;
                // The scenario's writes into the port's state at this step, once the step is recorded.
                for (const StepCommandWrite& write : scenario.portWrites) {
                    if (write.step + 1 != port.steps.size()) {
                        continue;
                    }
                    std::deque<battle::Action>& actions = sim.state().at(battle::BattlerSlot::fromIndex(write.battler)).actions;
                    if (auto* command = actions.empty() ? nullptr : std::get_if<battle::CommandAction>(&actions.front())) {
                        command->command = write.command;
                    }
                }
                for (const StepStatusWrite& write : scenario.portStatusWrites) {
                    if (write.step + 1 == port.steps.size()) {
                        StatusSet& status = sim.state().at(write.member).status;
                        for (std::size_t byte = 0; byte < status.bytes.size(); ++byte) {
                            status.bytes[byte] = static_cast<std::uint8_t>(status.bytes[byte] | write.added.bytes[byte]);
                        }
                    }
                }
            }
        } else {
            played = playing.front().frame;
            kind = playing.front().kind;
            endsTheScroll = playing.front().endsTheScroll;
            loadsThePartysSheetsAfter = playing.front().loadsThePartysSheetsAfter;
            const bool opening = playing.front().opening;
            playing.pop_front();
            // The script's last frame is the one the battle goes on from; an opening's last is not, the first idle
            // frame after it being the loop's first frame wait's.
            idle = playing.empty() && !opening;
        }
        const bool shownBefore = sim.shownFromTheCartridge();
        const std::size_t requestsBeforeTheTick = port.requests.size();
        playFrame(played, idle, aStep, kind);
        if (aStep) {
            // The tick wrote the frame's hand and the clock's writers over it; the step's refresh read what stood.
            port.steps.back().actorLeftBelowTheRecords = sim.state().actorLeftBelowTheRecords;
        }
        // The hand-over: the step whose tick showed the run is the last of the port's own.
        if (!shownBefore && sim.shownFromTheCartridge() && !port.steps.empty()) {
            port.handedAtStep = port.steps.size() - 1;
        }
        if (!port.handedOver && sim.run() != nullptr && !sim.run()->jumps().empty()) {
            port.handedOver = sim.run()->jumps().front().jump;
        }
        // The loop frame waits the run reached this tick: once shown, each with its cells as the battle program reached
        // it, before its frame runs, as the cartridge's side reads a step's, and the requests taken up to it; before,
        // the port's own steps' waits, left.
        if (sim.run() != nullptr) {
            for (cartridge::WaitReached& wait : sim.run()->takeWaitsReached()) {
                if (!sim.shownFromTheCartridge()) {
                    continue;
                }
                HandedWait handed{.frame = wait.frame, .firstRequest = requestsBeforeTheTick + wait.requestsBefore};
                std::copy(wait.cells.begin(), wait.cells.end(), handed.cells.begin());
                port.handedWaits.push_back(std::move(handed));
            }
        }
        if (sim.shownFromTheCartridge() && !port.handedCourse && settled()) {
            port.handedCourse = sim.handedCourse();
            port.handedStalledAtTheGuard = sim.run()->stalledAtTheGuard();
            // The frames the run's machine ran, as the cartridge's side counts them: a host tick can run none.
            port.handedCourseFrame = sim.run()->framesRun();
            port.cellsAtTheSettle = cellsOfTheRun();
        }
        if (endsTheScroll) {
            scrolling = false;
        }
        if (loadsThePartysSheetsAfter) {
            battle::loadPartySheets(looks, battle::shownBattleOf(sim.state()), sheets);
        }
    }
    port.result = sim.result();
    if (port.result && !sim.shownFromTheCartridge()) {
        port.closed = sim.state();
    }
    if (const cartridge::BattleRun* run = sim.run(); run != nullptr && !sim.shownFromTheCartridge() && run->result()) {
        port.runResult = run->result();
        port.runPageBefore = run->beginning().fieldDirectPage;
    }
    return port;
}

std::string landingReadsByHolderLine(const LandingReadsByHolder& counts) {
    using cartridge::cells::LandingReadHolder;
    constexpr std::pair<LandingReadHolder, const char*> kNames[] = {
        {LandingReadHolder::TheBattleProgram, "the battle program"},
        {LandingReadHolder::TheGraphicsProgram, "the graphics program"},
        {LandingReadHolder::TheFieldAndTheOtherPrograms, "the field and the other programs"},
        {LandingReadHolder::TheSoundProgram, "the sound program"},
        {LandingReadHolder::PowerOn, "power-on"},
    };
    std::string line = "the landing's reads by holder:";
    for (const auto& [holder, name] : kNames) {
        line += std::string{line.back() == ':' ? " " : ", "} + name + " " +
                std::to_string(counts.cells[static_cast<std::size_t>(holder)]);
    }
    return line + "; another holder on the second battle " + std::to_string(counts.holdersDiffer);
}

}  // namespace ostinato::trace
