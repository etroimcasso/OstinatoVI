// The port's whole battle over a scenario: BattleSim ticked one frame at a time as the scenario's model
// spends them.

#include "scenarios/battle/whole_battle.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "battle/battle_hooks.h"
#include "battle/battle_script.h"
#include "battle/battle_sim.h"
#include "battle/command_executor.h"
#include "battle/party_setup.h"
#include "data/formations.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"

#include "cells/damage/per_target.h"
#include "scenarios/common/bytes.h"
#include "scenarios/common/graphics_commands.h"

namespace ostinato::trace {

namespace {

// The battle events that leave battle time running (GfxCmd_0f btlgfx_main.asm:38204-38208): Gau's
// arrival and Wrexsoul's.
constexpr std::uint8_t kGauEvent = 0x1B;
constexpr std::uint8_t kWrexsoulEvent = 0x1F;
// The script command that plays a battle event (Cmd_23 :13023), and the queue's end.
constexpr std::uint8_t kBattleEventCommand = 0x0F;
constexpr std::uint8_t kEndOfScript = 0xFF;

bool eventStopsTime(std::uint8_t event) {
    return event != kGauEvent && event != kWrexsoulEvent;
}

// The frames a script holding one Wait and nothing else takes: the celebration's menus closing (BtlGfx_08
// btlgfx_main.asm:246) and the wrap-up's, whose cartridge side is that many frame waits ($01,
// :12076-12080). Nothing for any other script.
std::optional<int> waitOnly(const battle::RunBattleScript& script) {
    if (script.commands.size() != 1) {
        return std::nullopt;
    }
    const auto* wait = std::get_if<battle::Wait>(&script.commands.front());
    return wait != nullptr ? std::optional<int>{wait->frames} : std::nullopt;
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

bool scriptStopsTime(const std::vector<std::uint8_t>& queue) {
    for (std::size_t at = 0; at + 1 < queue.size() && queue[at] != kEndOfScript; at += cells::kQueueCommandSize) {
        if ((queue[at] == kBattleEventCommand && eventStopsTime(queue[at + 1])) || queue[at] == kFinalBattleScrollCommand) {
            return true;
        }
    }
    return false;
}

bool scriptStopsTime(const battle::RunBattleScript& script) {
    for (const battle::BattleScriptCommand& command : script.commands) {
        if (const auto* event = std::get_if<battle::BattleEventPlays>(&command); event && eventStopsTime(event->event)) {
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
                if (waitOnly(shown)) {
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
                wait != nullptr && waitOnly(*wait)) {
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
    using namespace graphics;
    switch (call.command) {
        case kOpenBattleScene: return "open the scene";
        case kOpenMenu:
            return menu("open", call.slot & ~kControllingMonsterBit, (call.slot & kControllingMonsterBit) != 0);
        case kCloseMenu: return menu("close", call.slot);
        case kPlayBattleScript: return scriptText(scriptShown(script, text));
        case kAddItemObtained: return "item obtained " + std::to_string(call.item[0]);
        case kRefreshMonsterNames: return "monster names";
        case kVictory: return "celebration";
        case kCloseBattle: return "close the scene";
        case kRefreshMenu: return menu("refresh", call.slot);
        case kScrollFinalBattle: return "scroll the background";
        case kOneFrame:
        case kMergeItemsObtained: return std::nullopt;
        default: return "graphics command " + std::to_string(call.command);
    }
}

namespace {

// A boost as the two top bits of a record's maximum hold it (CheckHPBoost :2456-2472, read by
// CalcMaxHPMP): 1 for 25% more, 2 for 50%, 3 for 12.5%.
std::uint8_t boostBits(battle::MaxBoost boost) {
    switch (boost) {
        case battle::MaxBoost::None: return 0;
        case battle::MaxBoost::Plus25Percent: return 1;
        case battle::MaxBoost::Plus50Percent: return 2;
        case battle::MaxBoost::Plus12Point5Percent: return 3;
    }
    return 0;
}

}  // namespace

std::set<std::size_t> refreshedRecords(const PortBattle& port, std::size_t steps) {
    std::set<std::size_t> records;
    for (std::size_t step = 0; step < std::min(steps, port.steps.size()); ++step) {
        const battle::BattleState& state = port.steps[step];
        for (int position = 0; position < battle::kPartySlots; ++position) {
            if (const std::optional<std::size_t> record = state.at(battle::BattlerSlot::character(position)).record) {
                records.insert(*record);
            }
        }
    }
    return records;
}

PartyCells withEquipmentBoosts(PartyCells cells, const game::Party& party, const std::set<std::size_t>& records) {
    for (const std::size_t record : records) {
        const battle::DerivedStats derived = battle::deriveEquipment(party.characters[record]);
        cells.hpBoostBits[record] = boostBits(derived.hpBoost);
        cells.mpBoostBits[record] = boostBits(derived.mpBoost);
    }
    return cells;
}

PartyCells boostsAtStep(const PartyCells& start, const PortBattle& port, std::size_t step) {
    return withEquipmentBoosts(start, port.steps[step].party, refreshedRecords(port, step + 1));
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
    }
}

PortBattle portBattle(const BattleScenario& scenario, const TextCorpus& text, const MonsterSprites& sprites) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, text, sprites};
    battle::BattleSim sim{scenario.start.start, scenario.start.cells.party, scenario.start.switches, text, sprites,
                          executor};
    PortBattle port;
    // The frames the presentation still has to play: the opening's, the scripts' and the wrap-up's wait. A
    // tick with none left is the loop's frame wait.
    std::deque<Frame> playing;
    std::size_t scripts = 0;
    // The final battle's scroll asked for: the script that follows holds it, and the party does not run
    // until the next stage's first loop step.
    bool scrolling = false;
    const auto take = [&] {
        for (battle::BattleRequest& request : sim.takeRequests()) {
            if (std::holds_alternative<battle::OpenBattleScene>(request)) {
                for (const Frame frame : scenario.model.openingFrames()) {
                    playing.push_back(frame);
                }
            } else if (std::holds_alternative<battle::ScrollFinalBattleBackground>(request)) {
                scrolling = true;
            } else if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
                const battle::BattleState& state = sim.state();
                const bool celebrating =
                    state.ending && state.outcome && std::holds_alternative<battle::BattleWon>(*state.outcome);
                if (const std::optional<int> wait = waitOnly(*script)) {
                    // A wait takes no place among the scripts, each of its frames with the clock. The
                    // Celebration part's is the menus' closing, as many frames as the model gives them;
                    // the wrap-up's is its own count.
                    if (celebrating && state.ending->next == battle::BattleEndPart::CloseMenus) {
                        for (const Frame frame : scenario.model.celebrationMenuFrames()) {
                            playing.push_back(frame);
                        }
                    } else {
                        port.wrapUpWaitFrom = port.frames + playing.size();
                        playing.insert(playing.end(), static_cast<std::size_t>(*wait), Frame{.clockCalled = true});
                    }
                } else {
                    // A won battle's celebration with the fanfare: the fanfare's two frames, the clock
                    // called on each, before event 1's script.
                    if (celebrating && isVictoryEvent(request)) {
                        for (const Frame frame : scenario.model.celebrationFanfareFrames()) {
                            playing.push_back(frame);
                        }
                    }
                    const bool stopsTime = scriptStopsTime(*script) || scrolling;
                    for (const Frame frame : scenario.model.scriptFrames(scripts++, stopsTime)) {
                        playing.push_back(frame);
                    }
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
        port.facings.push_back(detail::maskOf(state.facingRight));
        port.morphed.push_back(state.morphedBattler.has_value());
        if (scenario.model.timerRunsOutAt == port.frames) {
            state.eventTimerExpired = true;
        }
        // The celebration stops the party's running for the rest of a win.
        const bool celebrated = state.ending && std::holds_alternative<battle::BattleWon>(*state.outcome) &&
                                state.ending->next != battle::BattleEndPart::StepBack &&
                                state.ending->next != battle::BattleEndPart::Celebration;
        state.partyRunning = scenario.model.partyRuns(
            port.frames, getFormationAux(state.formation).runningDisabled(), celebrated || scrolling, played);
    };
    // The opening plays out before the loop's first frame wait: none of its frames is the battle's.
    const std::size_t openingFrames = playing.size();
    for (std::size_t frame = 0; frame < openingFrames && !sim.result(); ++frame) {
        const Frame played = playing.front();
        playing.pop_front();
        beginFrame(played);
        sim.tick({.timeRunning = played.clockCalled, .presentationIdle = false, .playerActions = {}});
        ++port.frames;
        take();
    }
    while (!sim.result()) {
        if (port.frames >= scenario.frameCap) {
            port.timedOut = true;
            break;
        }
        Frame played{.clockCalled = true};
        bool idle = true;
        if (playing.empty()) {
            // The loop's frame wait. Once the battle has its outcome the loop takes no step: every tick
            // after it plays the end's frames.
            if (!sim.state().outcome) {
                if (port.steps.empty()) {
                    layFirstStep(sim.state(), scenario.firstStep);
                }
                scrolling = false;
                port.steps.push_back(sim.state());
                port.stepFrames.push_back(port.frames);
                port.stepRequests.push_back(port.requests.size());
            }
        } else {
            played = playing.front();
            playing.pop_front();
            // The script's last frame is the one the battle goes on from.
            idle = playing.empty();
        }
        beginFrame(played);
        sim.tick({.timeRunning = played.clockCalled, .presentationIdle = idle, .playerActions = {}});
        ++port.frames;
        take();
    }
    port.result = sim.result();
    if (port.result) {
        port.closed = sim.state();
    }
    return port;
}

}  // namespace ostinato::trace
