// The battle's one list of actions laid into the cells as the cartridge holds it: 128 slots, each with
// the slot that follows it (its own at a list's end, $FF when free), its command and attack, its
// targets and its MP cost (AddToQueue :12815-12826, CreateAction :12944-12964); the interrupting
// actions' first slot ($340A), and each battler's first turn action ($32CC,x) and first counterattack
// ($32CD,x).
//
// Where the slots go is the battle's history: AddToQueue hands out the highest free slot. Where the
// writer's cells hold the lists — a comparison's cartridge cells, or a machine the battle program runs
// on — each list is laid in the slots those cells' own list of it holds, in order, and an action they
// do not hold takes the highest slot no list uses, as AddToQueue gives it; a list longer or shorter
// than the cells' shows in its links, and a free slot keeps what the cells hold there. Laid into a
// fresh machine, whose cells hold no list, slot 127 goes to the action the port says holds the top
// place (BattleState::topActionSlot) and to no other, and the rest take the slots from 126 down — the
// interrupting actions first, then each battler's turn actions and counterattacks, battler 0 first; a
// free slot 127 is written there with the targets the port says it last held.
//
// What an action holds is what the routine that made it stored: its command and attack are
// battle::storedWord()'s and its targets battle::storedTargets()'s. An action whose maker sets only its
// command stores the attack the battle last made (BattleState::attackBeingMade): an AI's turn or
// counterattack (QueueAction :504-505, CheckRetal :12561-12562), a stage start's Jump (InitBattle
// :6175-6176) and the timer's Revert (DecMorphCounter :2827-2828). The party's escape stores twice the
// index of the member who set it off, or the escape job's own offset (DecCounters :14886-14891). A
// script's own actions store the step's bytes as the cartridge read them four at a time (GetNextAICmd
// :4255-4265), the next step's first byte among them after a three-byte step. Nothing of a slot's
// command and attack is left out; the cost's high byte, which CreateAction never stores, is.
//
// Two readers read a slot's targets. The action's own run loads them into $B8 (InitPlayerAction
// :392-393), and a Jump's ready stance reads slot 127's whatever holds it (_gaugefull :5773-5779). Targets
// a maker stored as $B8 held them reach neither: no such command reads $B8 before setting it — the pose
// reset, the battle message, Scan and the story event never read it (Cmd_2c :13373-13379, Cmd_25 :13250,
// Cmd_27 :13274, Cmd_23 :13019-13024), damage over time sets it through ExecSelfAttack (Cmd_22 :13198,
// :8006-8007), the escape sets it from $3A38 (:5650). After the command, CheckRetal clears $B8 for each
// battler it considers before it tests it (:12532-12533, read at :12554-12555 and :12584), and for a
// battler it skips (:12527-12531) neither reads nor writes it. The actions made with $B8 as a step left
// it — the Gau and Shadow events (_48c4 :12003-12006), the timer's Revert (DecMorphCounter :2827-2829),
// damage over time (:15015-15018), the party's escape (:15093-15094), the pose reset (:1595-1600) — have
// their targets left out; the timer's Revert is the one in a battler's counterattacks (CreateRetalAction),
// and Cmd_04 reaches ExecSelfAttack, which sets $B8 to the member, or queues a script command, without
// reading them (:4031-4058, :8005-8007). No Jump stance reads slot 127 while one of these holds it: a
// member's Jump is made in its stance's step, and none of them is made between the step's interrupting
// actions and the stance. A slot whose low byte alone is known was stored a byte wide over the high byte
// a step left: a spell with no caster, timers run out (:13032, :13343-13355); the high byte reaches
// nothing (ExecSelfAttack's wide store replaces it, or the command returns).

#include "cartridge/lay/state_layer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <set>
#include <variant>
#include <vector>

#include "battle/action_queue.h"
#include "battle/actions.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "ostinato/battle_command_id.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace detail;

namespace {

constexpr std::uint32_t kTopSlot = kActionSlots - 1;
// The list's cells: the links, then the commands, targets and costs, a word a slot.
constexpr std::uint32_t kWordCells = kActionSlots * 2;

// One action as its slot holds it, with which of its targets' bytes the action determines.
struct SlotContents {
    std::uint8_t command = 0;
    std::uint8_t attack = 0;
    std::uint16_t targets = 0;
    bool targetsKnown = true;
    bool targetsHighKnown = true;
    std::uint8_t mpCost = 0;
};

// `counterattack`: the action is in a battler's counterattacks.
SlotContents contentsOf(const battle::Action& action, bool counterattack) {
    const battle::StoredWord word = battle::storedWord(action);
    SlotContents contents{.command = static_cast<std::uint8_t>(word.command), .attack = word.attack};
    if (const auto* command = std::get_if<battle::CommandAction>(&action)) {
        contents.mpCost = command->mpCost;
    }
    const battle::StoredTargets stored = battle::storedTargets(action, counterattack);
    contents.targets = static_cast<std::uint16_t>(stored.characters.value_or(0) | stored.monsters.value_or(0) << 8);
    contents.targetsKnown = stored.characters.has_value();
    contents.targetsHighKnown = stored.monsters.has_value();
    return contents;
}

}  // namespace

void StateLayer::layActionsAsTheCartridgeHoldsIt(const battle::BattleState& state) {
    // The lists, in the order a start hands out their slots, each with the cell naming its first slot.
    struct ListToLay {
        std::uint32_t head;
        const std::deque<battle::Action>* actions;
        bool counterattacks = false;
    };
    std::vector<ListToLay> lists{{kFirstImmediateAction, &state.immediateActions}};
    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const auto at = static_cast<std::uint32_t>(i * 2);
        lists.push_back({kFirstAction + at, &state.battlers[i].actions});
        lists.push_back({kFirstAction + at + 1, &state.battlers[i].counterActions, true});
    }

    // Each list's slots: the writer's cells' own list's, where they hold the lists.
    const bool listsHeld = cells_.positionsFrom() != nullptr;
    std::vector<std::vector<std::uint8_t>> slots(lists.size());
    std::set<std::uint8_t> used;
    if (listsHeld) {
        const BattleCells& held = *cells_.positionsFrom();
        const auto cell = [&](std::uint32_t at) { return held[at - kWorkRam]; };
        for (std::size_t l = 0; l < lists.size(); ++l) {
            std::uint8_t slot = cell(lists[l].head);
            while (slot < kActionSlots && slots[l].size() < lists[l].actions->size() && !used.contains(slot)) {
                slots[l].push_back(slot);
                used.insert(slot);
                const std::uint8_t next = cell(kActionNext + slot);
                if (next == slot) {
                    break;
                }
                slot = next;
            }
        }
    }
    // Laid into a fresh machine, slot 127 is the top place: the action holding it takes it, and no other.
    std::optional<std::size_t> holderList;
    const std::optional<battle::ActionPlace>& holder = state.topActionSlot.holder;
    if (!listsHeld) {
        used.insert(static_cast<std::uint8_t>(kTopSlot));
    }
    if (!listsHeld && holder) {
        for (std::size_t l = 0; l < lists.size(); ++l) {
            const bool immediate = holder->list == battle::ActionList::Immediate;
            const bool counter = holder->list == battle::ActionList::Counterattack;
            const bool matches =
                immediate ? l == 0
                          : l > 0 && lists[l].counterattacks == counter &&
                                lists[l].actions == (counter ? &state.at(*holder->battler).counterActions
                                                             : &state.at(*holder->battler).actions);
            if (matches) {
                holderList = l;
            }
        }
    }
    std::uint32_t highest = kTopSlot;
    const auto freeSlot = [&]() -> std::uint8_t {
        while (used.contains(static_cast<std::uint8_t>(highest))) {
            --highest;
        }
        const auto slot = static_cast<std::uint8_t>(highest);
        used.insert(slot);
        return slot;
    };
    for (std::size_t l = 0; l < lists.size(); ++l) {
        while (slots[l].size() < lists[l].actions->size()) {
            const bool holds = holderList == l && slots[l].size() == holder->position;
            slots[l].push_back(holds ? static_cast<std::uint8_t>(kTopSlot) : freeSlot());
        }
    }

    // Every slot free, nothing of a free slot's own laid; then each list.
    std::array<std::uint8_t, kActionSlots> links{};
    links.fill(kFreeSlot);
    leaveOut(kActionCommand, kWordCells);
    leaveOut(kActionTargets, kWordCells);
    leaveOut(kActionMp, kWordCells);
    for (std::size_t l = 0; l < lists.size(); ++l) {
        const std::vector<std::uint8_t>& list = slots[l];
        layByteAsTheCartridgeHoldsIt(lists[l].head, list.empty() ? kFreeSlot : list.front());
        for (std::size_t k = 0; k < list.size(); ++k) {
            const std::uint8_t slot = list[k];
            links[slot] = k + 1 < list.size() ? list[k + 1] : slot;
            const SlotContents contents = contentsOf((*lists[l].actions)[k], lists[l].counterattacks);
            const std::uint32_t word = static_cast<std::uint32_t>(slot) * 2;
            layByteAsTheCartridgeHoldsIt(kActionCommand + word, contents.command);
            layByteAsTheCartridgeHoldsIt(kActionCommand + word + 1, contents.attack);
            if (contents.targetsKnown) {
                layByteAsTheCartridgeHoldsIt(kActionTargets + word, static_cast<std::uint8_t>(contents.targets & 0xFF));
                if (contents.targetsHighKnown) {
                    layByteAsTheCartridgeHoldsIt(kActionTargets + word + 1, static_cast<std::uint8_t>(contents.targets >> 8));
                } else {
                    // The high byte the maker's byte-wide store left as it was (see the file's head).
                    leaveOutAsCarriedToNothing(kActionTargets + word + 1, 1);
                }
            } else {
                // Targets the maker stored as $B8 held them: the action's run loads them into $B8
                // (InitPlayerAction :392-393), and neither its command nor anything ExecCmd runs after it
                // reads $B8 before setting it (see the file's head).
                leaveOutAsCarriedToNothing(kActionTargets + word, 2);
            }
            layByteAsTheCartridgeHoldsIt(kActionMp + word, contents.mpCost);
        }
    }
    layAsTheCartridgeHoldsIt(kActionNext, links);
    // The word being made, which the four makers that set only their command store as their attack.
    layByteAsTheCartridgeHoldsIt(kCommandBeingMade, static_cast<std::uint8_t>(state.commandBeingMade));
    layByteAsTheCartridgeHoldsIt(kAttackBeingMade, state.attackBeingMade);
    // A free top place keeps the targets it last held, which a Jump's ready stance reads: written into a
    // fresh machine from the port's; where the writer's cells hold the lists, left as they hold it with
    // every free slot's.
    if (!listsHeld && !cells_.laysNothing() && links[kTopSlot] == kFreeSlot) {
        layWordAsTheCartridgeHoldsIt(kActionTargets + kTopSlot * 2, maskOf(state.topActionSlot.targets));
    }
}

}  // namespace ostinato::cartridge
