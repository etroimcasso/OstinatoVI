// The player's records taken in (GetPlayerAction, battle/battle_main.asm:12620-12653) and a command's
// advance wait and aim as anything but the menu chooses it (CalcCmdDelay :614-647), each run on the
// cartridge over a loop step of a drawn battle and against the port (tools/damage-trace/README.md
// § Checking): hand cases whose expectations are read from the listing and checked on both sides, every
// cell each routine writes covered by the comparison, and 500 drawn cases of each, every row of their
// reach tables reached.
//
// Every test asks the cartridge on the engine's machine and skips in a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/player_intake.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "data/battle_commands.h"
#include "oracle/damage_oracle.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/dance_id.h"
#include "ostinato/esper_id.h"
#include "ostinato/item_id.h"
#include "ostinato/status_id.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/intake.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/damage/damage.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using trace::DamageOracle;
using battle::BattlerSet;
using battle::BattlerSlot;

// The draws each sweep makes (the house count).
constexpr int kSweepDraws = 500;

// $3AA0,x bit 2: the member's battle menu is open; bit 7: it may open.
constexpr std::uint8_t kMenuOpenBit = 0x04;
// $B1 bit 6: the next action is Mimic's, which costs nothing (GetMPCost :12975-12977).
constexpr std::uint32_t kBattleFlags = 0x7E00B1;
constexpr std::uint8_t kMimicBit = 0x40;
// An action slot's command and attack, a word at twice the slot; its targets and its cost likewise.
constexpr std::uint32_t kActionAttack = cartridge::cells::kActionCommand + 1;
constexpr std::uint8_t kNoAction = 0xFF;

class IntakeOracleTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        image_ = new std::vector<std::uint8_t>{vanillaRom()};
        content_ = new assets::IngestedContent{assets::ingestCartridge(image())};
    }
    static void TearDownTestSuite() {
        delete base_;
        base_ = nullptr;
        delete content_;
        content_ = nullptr;
        delete image_;
        image_ = nullptr;
    }

    static std::span<const std::uint8_t> image() { return assets::stripCopierHeader(*image_); }
    static const assets::IngestedContent& content() { return *content_; }

    static void ready(DamageOracle& oracle) {
        oracle.start();
        oracle.useText(content().text);
        oracle.useMonsterSprites(content().monsterSprites);
    }

    // The step every hand case starts from: the first drawn loop step with four party members seated and
    // standing, the first holding a spell, and a monster present, every party member's actions taken out of
    // it so each case's actions
    // are the only ones a member has.
    static const trace::LoopStep& base(DamageOracle& oracle) {
        if (base_ == nullptr) {
            std::mt19937 rng{trace::kSweepSeed};
            while (base_ == nullptr) {
                trace::LoopStep step =
                    trace::drawLoopStep(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                        oracle.cartridge());
                int standing = 0;
                for (int position = 0; position < battle::kPartySlots; ++position) {
                    const battle::Battler& member = step.state.at(BattlerSlot::character(position));
                    standing += member.actor && member.present && !member.status.has(StatusId::DEAD) ? 1 : 0;
                }
                const auto& firstMembersSpells = step.state.at(BattlerSlot::character(0)).spells.magic;
                const bool firstHoldsASpell = std::any_of(firstMembersSpells.begin(), firstMembersSpells.end(),
                                                          [](const auto& entry) { return entry.has_value(); });
                if (standing != battle::kPartySlots || !firstMonster(step.state) || !firstHoldsASpell) {
                    continue;
                }
                for (int position = 0; position < battle::kPartySlots; ++position) {
                    const BattlerSlot slot = BattlerSlot::character(position);
                    // Muddled and Zombie take a record's targets away (FixPlayerCmd :12675-12678) and Muddled
                    // and a Charm turn an aim to the other side (Retarget :14664-14696): each case sets its own.
                    step.state.at(slot).status.clear(StatusId::CONFUSE);
                    step.state.at(slot).status.clear(StatusId::ZOMBIE);
                    step.state.at(slot).charmedBy.reset();
                    step.state.at(slot).actions.clear();
                    step.state.at(slot).counterActions.clear();
                    step.state.advanceWaitQueue.erase(slot);
                    step.state.actionQueue.erase(slot);
                    step.state.counterQueue.erase(slot);
                }
                step.state.mimicking = false;
                base_ = new trace::LoopStep{std::move(step)};
            }
        }
        return *base_;
    }

    static std::optional<BattlerSlot> firstMonster(const battle::BattleState& state) {
        for (int position = 0; position < battle::kMonsterSlots; ++position) {
            if (state.at(BattlerSlot::monster(position)).present) {
                return BattlerSlot::monster(position);
            }
        }
        return std::nullopt;
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
    static trace::LoopStep* base_;
};

std::vector<std::uint8_t>* IntakeOracleTest::image_ = nullptr;
assets::IngestedContent* IntakeOracleTest::content_ = nullptr;
trace::LoopStep* IntakeOracleTest::base_ = nullptr;

// An action as the listing says it is queued: the member, the command and attack bytes (no attack byte
// where a random choice makes it), the targets and, where the case is about it, the cost.
struct QueuedAction {
    int member = 0;
    std::uint8_t command = 0;
    std::optional<std::uint8_t> attack;
    std::uint16_t targets = 0;
    std::optional<std::uint8_t> cost;
};

// The actions a member's chain holds on the cartridge's side, first to last (CreateAction :12944-12964:
// $32CC,x the first, $3184 each one's next, the last its own).
std::vector<QueuedAction> guestActions(const trace::BattleCells& cells, int member) {
    const auto cell = [&](std::uint32_t at) { return cells[at - cartridge::cells::kWorkRam]; };
    std::vector<QueuedAction> actions;
    std::uint8_t place = cell(cartridge::cells::kFirstAction + static_cast<std::uint32_t>(member) * 2);
    while (place != kNoAction) {
        const std::uint32_t word = static_cast<std::uint32_t>(place) * 2;
        actions.push_back(QueuedAction{
            .member = member,
            .command = cell(cartridge::cells::kActionCommand + word),
            .attack = cell(kActionAttack + word),
            .targets = static_cast<std::uint16_t>(cell(cartridge::cells::kActionTargets + word) |
                                                  cell(cartridge::cells::kActionTargets + word + 1) << 8),
            .cost = cell(cartridge::cells::kActionMp + word)});
        const std::uint8_t next = cell(cartridge::cells::kActionNext + place);
        if (next == place) {
            break;
        }
        place = next;
    }
    return actions;
}

std::vector<QueuedAction> portActions(const battle::BattleState& state, int member) {
    std::vector<QueuedAction> actions;
    for (const battle::Action& action : state.at(BattlerSlot::character(member)).actions) {
        if (const auto* command = std::get_if<battle::CommandAction>(&action)) {
            actions.push_back(QueuedAction{.member = member,
                                           .command = static_cast<std::uint8_t>(command->command),
                                           .attack = static_cast<std::uint8_t>(command->attack),
                                           .targets = cartridge::detail::maskOf(command->targets),
                                           .cost = command->mpCost});
        }
    }
    return actions;
}

// Every expected action against what one side queued, by member: its command, attack (where the listing
// gives one), targets and cost (where the case gives one).
void expectActions(const std::vector<QueuedAction>& expected, const std::function<std::vector<QueuedAction>(int)>& side,
                   const char* who) {
    std::map<int, std::vector<QueuedAction>> byMember;
    for (const QueuedAction& action : expected) {
        byMember[action.member].push_back(action);
    }
    for (const auto& [member, wanted] : byMember) {
        const std::vector<QueuedAction> made = side(member);
        ASSERT_EQ(made.size(), wanted.size()) << who << ", member " << member;
        for (std::size_t i = 0; i < wanted.size(); ++i) {
            EXPECT_EQ(made[i].command, wanted[i].command) << who << ", member " << member << " action " << i;
            if (wanted[i].attack) {
                EXPECT_EQ(made[i].attack, wanted[i].attack) << who << ", member " << member << " action " << i;
            }
            EXPECT_EQ(made[i].targets, wanted[i].targets) << who << ", member " << member << " action " << i;
            if (wanted[i].cost) {
                EXPECT_EQ(made[i].cost, wanted[i].cost) << who << ", member " << member << " action " << i;
            }
        }
    }
}

std::uint8_t command(BattleCommandId id) { return static_cast<std::uint8_t>(id); }
std::uint16_t mask(BattlerSet set) { return cartridge::detail::maskOf(set); }

// One intake read against the listing: the records, where the ring is read from, what the step is given
// first, the actions queued and the cells left.
struct IntakeRow {
    const char* name;
    std::function<void(battle::BattleState&, BattlerSlot monster)> setUp;
    std::function<std::vector<battle::PlayerAction>(const battle::BattleState&, BattlerSlot monster)> records;
    std::uint8_t next = 0;
    std::function<std::vector<QueuedAction>(const battle::BattleState&, BattlerSlot monster)> actions;
    std::vector<std::pair<std::uint32_t, std::uint8_t>> cells;
    // The listing's reading of the byte the intake leaves below the records, where the row states one.
    std::optional<std::uint8_t> leftBelowTheRecords;
};

battle::PlayerAction record(int member, BattleCommandId id, std::uint8_t attack, BattlerSet targets) {
    return battle::PlayerAction{.character = BattlerSlot::character(member),
                                .command = id,
                                .attack = static_cast<AttackId>(attack),
                                .targets = targets};
}

QueuedAction queued(int member, BattleCommandId id, std::optional<std::uint8_t> attack, BattlerSet targets,
                    std::optional<std::uint8_t> cost = std::nullopt) {
    return QueuedAction{.member = member, .command = command(id), .attack = attack, .targets = mask(targets), .cost = cost};
}

const auto noSetUp = [](battle::BattleState&, BattlerSlot) {};

// The magic, lore or summon entry a member pays a cost for: set so the listing's cost is the entry's
// (GetMPCost :12987-13002 reads the member's list at the spell's place).
battle::SpellListEntry& firstMagicEntry(battle::BattleState& state, int member) {
    for (std::optional<battle::SpellListEntry>& entry : state.at(BattlerSlot::character(member)).spells.magic) {
        if (entry) {
            return *entry;
        }
    }
    throw std::logic_error("the base step's member holds no spell");
}

std::vector<IntakeRow> intakeRows() {
    using Id = BattleCommandId;
    std::vector<IntakeRow> rows;
    // One record (:12621-12644): the member steps into the advance-wait line, its menu closes, the record is
    // cleared and the ring moves on by eight; the command and attack are queued as they came. Fight's own byte, 0,
    // is left below the records (GetBitPtr :13476).
    rows.push_back({.name = "one record",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::FIGHT, 0, BattlerSet::of(m))}; },
                    .next = 0,
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::FIGHT, 0, BattlerSet::of(m))}; },
                    .cells = {{cartridge::cells::kRecordsNext, 8}, {cartridge::cells::kPlayerRecords, 0xFF}},
                    .leftBelowTheRecords = 0x00});
    // A Row record: FixPlayerAttack passes its attack and targets through (:12686-12785; Row is no command with an
    // attack number and none that retargets), FixPlayerCmd sets the command (:12671-12680) and the action is queued
    // as it came, with no cost (GetMPCost :12978-12986). Row's own byte, $14, is left below the records.
    rows.push_back({.name = "a Row record",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot) {
                        return std::vector{record(0, Id::ROW, 0, BattlerSet::of(BattlerSlot::character(0)))};
                    },
                    .next = 0,
                    .actions = [](const auto&, BattlerSlot) {
                        return std::vector{queued(0, Id::ROW, 0, BattlerSet::of(BattlerSlot::character(0)))};
                    },
                    .cells = {{cartridge::cells::kRecordsNext, 8}, {cartridge::cells::kPlayerRecords, 0xFF}},
                    .leftBelowTheRecords = 0x14});
    // Four records from place 8: each taken in turn, the ring wrapping at 32 back to 8 (:12631-12634).
    rows.push_back({.name = "four records",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) {
                        std::vector<battle::PlayerAction> records;
                        for (int member = 0; member < battle::kPartySlots; ++member) {
                            records.push_back(record(member, Id::FIGHT, 0, BattlerSet::of(m)));
                        }
                        return records;
                    },
                    .next = 8,
                    .actions = [](const auto&, BattlerSlot m) {
                        std::vector<QueuedAction> actions;
                        for (int member = 0; member < battle::kPartySlots; ++member) {
                            actions.push_back(queued(member, Id::FIGHT, 0, BattlerSet::of(m)));
                        }
                        return actions;
                    },
                    .cells = {{cartridge::cells::kRecordsNext, 8}}});
    // Two records from place 24: the second read from place 0 (:12632-12633).
    rows.push_back({.name = "the ring wrapping from its last place",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) {
                        return std::vector{record(0, Id::FIGHT, 0, BattlerSet::of(m)), record(1, Id::FIGHT, 0, BattlerSet::of(m))};
                    },
                    .next = 24,
                    .actions = [](const auto&, BattlerSlot m) {
                        return std::vector{queued(0, Id::FIGHT, 0, BattlerSet::of(m)), queued(1, Id::FIGHT, 0, BattlerSet::of(m))};
                    },
                    .cells = {{cartridge::cells::kRecordsNext, 8},
                              {cartridge::cells::kPlayerRecords + 24, 0xFF},
                              {cartridge::cells::kPlayerRecords, 0xFF}}});
    // X-Magic (:12639-12651): the first spell queued as Magic, the second as X-Magic with its own targets.
    rows.push_back({.name = "X-Magic",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) {
                        battle::PlayerAction r = record(0, Id::X_MAGIC, 0x05, BattlerSet::of(m));
                        r.secondAttack = static_cast<AttackId>(0x06);
                        r.secondTargets = BattlerSet::of(BattlerSlot::character(1));
                        return std::vector{r};
                    },
                    .actions = [](const auto&, BattlerSlot m) {
                        return std::vector{queued(0, Id::MAGIC, 0x05, BattlerSet::of(m)),
                                           queued(0, Id::X_MAGIC, 0x06, BattlerSet::of(BattlerSlot::character(1)))};
                    }});
    // Summon of the esper equipped ($FF, :12694-12704): the member's esper ($3344,y), counted from Summon's
    // base $36; the member marked as having summoned ($3F2E).
    rows.push_back({.name = "Summon of the esper equipped",
                    .setUp = [](battle::BattleState& state, BattlerSlot) {
                        battle::Battler& member = state.at(BattlerSlot::character(0));
                        member.spells.esper = EsperId::RAMUH;
                        state.espersSummoned = {};
                    },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::SUMMON, 0xFF, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::SUMMON, 0x36, BattlerSet::of(m))}; },
                    .cells = {{cartridge::cells::kEspersSummoned, 0x01}}});
    rows.push_back({.name = "Summon of an esper named",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { state.espersSummoned = {}; },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::SUMMON, 2, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::SUMMON, 0x38, BattlerSet::of(m))}; }});
    // Item and Throw (:12705-12711): the item into the member's hand ($32F4,y).
    rows.push_back({.name = "Item",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot) {
                        return std::vector{record(0, Id::ITEM, 0xE8, BattlerSet::of(BattlerSlot::character(0)))};
                    },
                    .actions = [](const auto&, BattlerSlot) {
                        return std::vector{queued(0, Id::ITEM, 0xE8, BattlerSet::of(BattlerSlot::character(0)))};
                    },
                    .cells = {{cartridge::cells::kItemInHand, 0xE8}}});
    rows.push_back({.name = "Throw",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::THROW, 0x10, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::THROW, 0x10, BattlerSet::of(m))}; },
                    .cells = {{cartridge::cells::kItemInHand, 0x10}}});
    // Each slot reel (:12712-12731, SlotAttackTbl :12803): Joker Doom on the party (0) takes every party
    // member and on the monsters (1) every monster, the party's own flipped by those fighting against it
    // ($3A40); the third ($FF) a random esper; the rest a spell each.
    constexpr std::array<std::optional<std::uint8_t>, 8> kSlotSpells{0x94, 0x94, 0x43, std::nullopt, 0x80, 0x7F, 0x81, 0xFE};
    for (std::uint8_t outcome = 0; outcome < kSlotSpells.size(); ++outcome) {
        rows.push_back({.name = "a slot reel",
                        .setUp = noSetUp,
                        .records = [outcome](const auto&, BattlerSlot m) {
                            return std::vector{record(0, Id::SLOT, outcome, BattlerSet::of(m))};
                        },
                        .actions = [outcome, kSlotSpells](const auto&, BattlerSlot m) {
                            BattlerSet targets = BattlerSet::of(m);
                            if (outcome == 0) {
                                targets.characters.bits = 0x0F;
                            } else if (outcome == 1) {
                                targets.monsters.bits = 0x3F;
                            }
                            return std::vector{queued(0, Id::SLOT, kSlotSpells[outcome], targets)};
                        }});
    }
    // A dance at random ($FF, :12732-12740): the record's byte kept as the last dance ($3A6F) and RandDance's
    // pick in the member's ($32E1, :920-930); a dance named kept in both. Dance aims again when it runs, so its
    // targets go (RetargetCmdTbl :12799).
    rows.push_back({.name = "a dance at random",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::DANCE, 0xFF, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::DANCE, std::nullopt, {})}; },
                    .cells = {{cartridge::cells::kLastDance, 0xFF}}});
    rows.push_back({.name = "a dance named",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::DANCE, 3, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::DANCE, std::nullopt, {})}; },
                    .cells = {{cartridge::cells::kLastDance, 3}, {cartridge::cells::kDanceDanced, 3}}});
    // A rage named (:12741-12748): the monster kept ($33A8,y); its targets go.
    rows.push_back({.name = "a rage named",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::RAGE, 0x40, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::RAGE, std::nullopt, {})}; },
                    .cells = {{cartridge::cells::kNamedMonster, 0x40}}});
    rows.push_back({.name = "a rage at random",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::RAGE, 0xFF, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::RAGE, std::nullopt, {})}; }});
    // A Blitz the party has not learned becomes $FF (:12749-12763) and overflows Blitz's base $5D to the plain
    // attack $EE (:12764-12774); one it has learned counts from the base. Blitz aims again.
    rows.push_back({.name = "a Blitz not known",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { state.party.blitzesKnown = AbilityLearnedSet{0}; },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::BLITZ, 2, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::BLITZ, 0xEE, {})}; }});
    rows.push_back({.name = "a Blitz known",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { state.party.blitzesKnown = AbilityLearnedSet{0x04}; },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::BLITZ, 2, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::BLITZ, 0x5F, {})}; }});
    // A count past the eight is checked as _c21e57 :5119-5126 leaves the bit, rotated through the carry: byte
    // 12 tests the fourth blitz (12 mod 9), and byte 17 lands on the carry and is never known.
    rows.push_back({.name = "a Blitz count past the eight, its place known",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { state.party.blitzesKnown = AbilityLearnedSet{0x08}; },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::BLITZ, 12, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::BLITZ, 0x69, {})}; }});
    rows.push_back({.name = "a Blitz count past the eight, its place not known",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { state.party.blitzesKnown = AbilityLearnedSet{0xF7}; },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::BLITZ, 12, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::BLITZ, 0xEE, {})}; }});
    rows.push_back({.name = "a Blitz count past the eight on the carry",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { state.party.blitzesKnown = AbilityLearnedSet{0xFF}; },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::BLITZ, 17, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::BLITZ, 0xEE, {})}; }});
    // The other bases (CmdAttackOffsetTbl :12795): Lore $8B, Magitek $83, Bushido $55 (which aims again); a count
    // past the last attack is the plain attack $EE.
    rows.push_back({.name = "Lore's base",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::LORE, 3, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::LORE, 0x8E, BattlerSet::of(m))}; }});
    rows.push_back({.name = "Magitek's base",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::MAGITEK, 2, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::MAGITEK, 0x85, BattlerSet::of(m))}; }});
    rows.push_back({.name = "Bushido's base",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::BUSHIDO, 1, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::BUSHIDO, 0x56, {})}; }});
    rows.push_back({.name = "a count past the last attack",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::LORE, 0x80, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::LORE, 0xEE, BattlerSet::of(m))}; }});
    rows.push_back({.name = "a Summon past the last attack",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { state.espersSummoned = {}; },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::SUMMON, 0xD0, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::SUMMON, 0xEE, BattlerSet::of(m))}; }});
    // Leap aims again (RetargetCmdTbl :12799).
    rows.push_back({.name = "Leap",
                    .setUp = noSetUp,
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::LEAP, 0, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::LEAP, 0, {})}; }});
    // A Muddled member and a Zombie lose their targets (FixPlayerCmd :12675-12678).
    for (const StatusId status : {StatusId::CONFUSE, StatusId::ZOMBIE}) {
        rows.push_back({.name = "a Muddled or Zombie member",
                        .setUp = [status](battle::BattleState& state, BattlerSlot) {
                            state.at(BattlerSlot::character(0)).status.set(status);
                        },
                        .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::FIGHT, 0, BattlerSet::of(m))}; },
                        .actions = [](const auto&, BattlerSlot) { return std::vector{queued(0, Id::FIGHT, 0, {})}; }});
    }
    // The cost (GetMPCost :12970-13002): the spell's in the member's list for Magic and X-Magic's two spells;
    // nothing for the next action when it is Mimic's, whose mark is cleared (:12975-12977).
    rows.push_back({.name = "Magic's cost",
                    .setUp = [](battle::BattleState& state, BattlerSlot) { firstMagicEntry(state, 0).mpCost = 7; },
                    .records = [](const battle::BattleState& state, BattlerSlot m) {
                        battle::BattleState copy = state;
                        return std::vector{record(0, Id::MAGIC, static_cast<std::uint8_t>(firstMagicEntry(copy, 0).spell),
                                                  BattlerSet::of(m))};
                    },
                    .actions = [](const battle::BattleState& state, BattlerSlot m) {
                        battle::BattleState copy = state;
                        return std::vector{queued(0, Id::MAGIC, static_cast<std::uint8_t>(firstMagicEntry(copy, 0).spell),
                                                  BattlerSet::of(m), 7)};
                    },
                    // The spell cost pushes the member's index as a word (:12991): 0 for every party member.
                    .leftBelowTheRecords = 0x00});
    rows.push_back({.name = "Mimic's action costs nothing",
                    .setUp = [](battle::BattleState& state, BattlerSlot) {
                        firstMagicEntry(state, 0).mpCost = 7;
                        state.mimicking = true;
                    },
                    .records = [](const battle::BattleState& state, BattlerSlot m) {
                        battle::BattleState copy = state;
                        return std::vector{record(0, Id::MAGIC, static_cast<std::uint8_t>(firstMagicEntry(copy, 0).spell),
                                                  BattlerSet::of(m))};
                    },
                    .actions = [](const battle::BattleState& state, BattlerSlot m) {
                        battle::BattleState copy = state;
                        return std::vector{queued(0, Id::MAGIC, static_cast<std::uint8_t>(firstMagicEntry(copy, 0).spell),
                                                  BattlerSet::of(m), 0)};
                    },
                    // The cost clears Mimic's mark and returns before its push (:12975-12977): Magic's own byte.
                    .leftBelowTheRecords = 0x02});
    // A record taken in while the battle's end plays: the same as any other.
    rows.push_back({.name = "while the end plays",
                    .setUp = [](battle::BattleState& state, BattlerSlot) {
                        state.ending = battle::BattleEnding{};
                        state.menusDisabled = true;
                    },
                    .records = [](const auto&, BattlerSlot m) { return std::vector{record(0, Id::FIGHT, 0, BattlerSet::of(m))}; },
                    .actions = [](const auto&, BattlerSlot m) { return std::vector{queued(0, Id::FIGHT, 0, BattlerSet::of(m))}; },
                    .cells = {{cartridge::cells::kRecordsNext, 8}}});
    return rows;
}

// Each row's records taken in on both sides: the actions and cells the listing gives, on the cartridge's
// side and the port's, every member with a record out of its menu and in the advance-wait line, and the
// two sides the same throughout (checkIntake()).
TEST_F(IntakeOracleTest, EachRecordIsTakenInAsTheListingSays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        for (const IntakeRow& row : intakeRows()) {
            SCOPED_TRACE(row.name);
            trace::IntakeCase c{.step = base(oracle), .recordsNext = row.next, .leftBelowTheRecords = row.leftBelowTheRecords};
            const BattlerSlot monster = *firstMonster(c.step.state);
            row.setUp(c.step.state, monster);
            for (const battle::PlayerAction& r : row.records(c.step.state, monster)) {
                c.step.state.at(r.character).inBattleMenu = true;
                c.step.state.chosenActions.push_back(r);
            }
            const std::vector<QueuedAction> expected = row.actions(c.step.state, monster);
            const trace::RoutineOnAStep guest = oracle.intake(c);
            const battle::BattleState port = trace::portIntake(c);
            expectActions(expected, [&](int member) { return guestActions(guest.after, member); }, "cartridge");
            expectActions(expected, [&](int member) { return portActions(port, member); }, "port");
            for (const auto& [at, value] : row.cells) {
                EXPECT_EQ(guest.after[at - cartridge::cells::kWorkRam], value) << "cartridge's " << std::hex << at;
            }
            for (const battle::PlayerAction& r : c.step.state.chosenActions) {
                const auto x = static_cast<std::uint32_t>(r.character.index()) * 2;
                EXPECT_EQ(guest.after[cartridge::cells::kOnTheField + x - cartridge::cells::kWorkRam] & kMenuOpenBit, 0);
                EXPECT_FALSE(port.at(r.character).inBattleMenu);
                EXPECT_TRUE(port.advanceWaitQueue.contains(r.character));
            }
            if (row.name == std::string_view{"Mimic's action costs nothing"}) {
                EXPECT_EQ(guest.after[kBattleFlags - cartridge::cells::kWorkRam] & kMimicBit, 0);
                EXPECT_FALSE(port.mimicking);
            }
            EXPECT_EQ(oracle.checkIntake(c), "");
        }
    });
}

// One aim read against the listing: what the step and the command are given, and what CalcCmdDelay leaves.
struct AimRow {
    const char* name;
    std::function<void(battle::BattleState&, trace::AimCase&)> setUp;
    // The advance wait it leaves (:626-635), and the targets: exactly these, or one of these.
    std::optional<std::uint8_t> wait;
    std::function<std::uint16_t(const battle::BattleState&)> targets;
    bool oneOf = false;
};

std::uint16_t presentMonsters(const battle::BattleState& state) {
    BattlerSet monsters;
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        if (state.at(BattlerSlot::monster(position)).present) {
            monsters.add(BattlerSlot::monster(position));
        }
    }
    return mask(monsters);
}

std::vector<AimRow> aimRows() {
    using Id = BattleCommandId;
    std::vector<AimRow> rows;
    // The last command left battlers away from the field in reach ($341B clear, as ExecSelfAttack :8004 leaves
    // it): a Fight with no targets is aimed by the attack's rules (ChooseTarget :14556-14599), and the mask
    // keeps the battlers away (_c25917 :14643-14646), so it lands on one of the monsters though every one is
    // away; Fight's wait is added to the member's (:626-635).
    rows.push_back({.name = "a battler away kept in reach",
                    .setUp = [](battle::BattleState& state, trace::AimCase& c) {
                        state.awayFromTheField = {};
                        for (int position = 0; position < battle::kMonsterSlots; ++position) {
                            if (state.at(BattlerSlot::monster(position)).present) {
                                state.awayFromTheField.add(BattlerSlot::monster(position));
                            }
                        }
                        state.awayFromTheFieldUnreachable = false;
                        state.at(c.actor).advanceWait = 10;
                    },
                    .wait = static_cast<std::uint8_t>(10 + commandAdvanceWait(Id::FIGHT)),
                    .targets = presentMonsters,
                    .oneOf = true});
    // The same with the last command's flag set: the mask drops every battler away (:14643-14646), and none is
    // left to aim at.
    rows.push_back({.name = "a battler away left out",
                    .setUp = [](battle::BattleState& state, trace::AimCase& c) {
                        state.awayFromTheField = {};
                        for (int position = 0; position < battle::kMonsterSlots; ++position) {
                            if (state.at(BattlerSlot::monster(position)).present) {
                                state.awayFromTheField.add(BattlerSlot::monster(position));
                            }
                        }
                        state.awayFromTheFieldUnreachable = true;
                        state.at(c.actor).advanceWait = 10;
                    },
                    .wait = static_cast<std::uint8_t>(10 + commandAdvanceWait(Id::FIGHT)),
                    .targets = [](const battle::BattleState&) { return std::uint16_t{0}; }});
    // A wait not yet set ($FF) runs to the longest, $FE, whatever the command adds (:629-635).
    rows.push_back({.name = "a wait from unset",
                    .setUp = [](battle::BattleState& state, trace::AimCase& c) {
                        state.at(c.actor).advanceWait.reset();
                        state.awayFromTheField = {};
                    },
                    .wait = 0xFE,
                    .targets = presentMonsters,
                    .oneOf = true});
    // A wait that would pass the longest stops at $FE (:630-635).
    rows.push_back({.name = "a wait run up to its longest",
                    .setUp = [](battle::BattleState& state, trace::AimCase& c) {
                        state.at(c.actor).advanceWait = 0xFD;
                        state.awayFromTheField = {};
                    },
                    .wait = 0xFE,
                    .targets = presentMonsters,
                    .oneOf = true});
    // Targets given are kept: no aim (:640-642).
    rows.push_back({.name = "targets given",
                    .setUp = [](battle::BattleState& state, trace::AimCase& c) {
                        state.at(c.actor).advanceWait = 0;
                        c.command.targets = BattlerSet::of(BattlerSlot::character(1));
                    },
                    .wait = commandAdvanceWait(Id::FIGHT),
                    .targets = [](const battle::BattleState&) { return mask(BattlerSet::of(BattlerSlot::character(1))); }});
    // A command past the menu's takes no wait and no aim (:621-622): the wait as it was, no targets.
    rows.push_back({.name = "a command past the menu's",
                    .setUp = [](battle::BattleState& state, trace::AimCase& c) {
                        state.at(c.actor).advanceWait = 40;
                        c.command.command = static_cast<Id>(0x20);
                    },
                    .wait = 40,
                    .targets = [](const battle::BattleState&) { return std::uint16_t{0}; }});
    return rows;
}

// Each row's command given its wait and aimed on both sides: the wait and the targets the listing gives, the
// command and attack being made set (:617-619), and the two sides the same throughout (checkAim()).
TEST_F(IntakeOracleTest, EachCommandIsGivenItsWaitAndAimedAsTheListingSays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        for (const AimRow& row : aimRows()) {
            SCOPED_TRACE(row.name);
            trace::AimCase c{.step = base(oracle),
                             .actor = BattlerSlot::character(0),
                             .command = battle::CommandAction{.command = BattleCommandId::FIGHT,
                                                              .attack = static_cast<AttackId>(0)}};
            row.setUp(c.step.state, c);
            const trace::RoutineOnAStep guest = oracle.aim(c);
            const trace::PortAim port = trace::portAim(c);
            const auto cell = [&](std::uint32_t at) { return guest.after[at - cartridge::cells::kWorkRam]; };
            const auto guestTargets = static_cast<std::uint16_t>(cell(cartridge::cells::kTargets) |
                                                                 cell(cartridge::cells::kTargets + 1) << 8);
            const std::uint16_t expected = row.targets(c.step.state);
            if (row.oneOf) {
                EXPECT_NE(guestTargets, 0);
                EXPECT_EQ(guestTargets & ~expected, 0) << "the cartridge aimed outside the monsters";
                EXPECT_EQ(guestTargets & (guestTargets - 1), 0) << "the cartridge aimed at more than one";
            } else {
                EXPECT_EQ(guestTargets, expected);
            }
            EXPECT_EQ(mask(port.command.targets), guestTargets);
            const auto x = static_cast<std::uint32_t>(c.actor.index()) * 2;
            EXPECT_EQ(cell(cartridge::cells::kAdvanceWaitDuration + x), row.wait);
            EXPECT_EQ(port.state.at(c.actor).advanceWait.value_or(0xFF), row.wait);
            EXPECT_EQ(cell(cartridge::cells::kWorkRam + 0x3A7A), static_cast<std::uint8_t>(c.command.command));
            EXPECT_EQ(oracle.checkAim(c), "");
        }
    });
}

// The write-set gate sees the routine's writes: a drawn intake writes the ring's place and the records it
// clears, a drawn aim the actor's wait, and every cell either writes is one the comparison covers or lists.
TEST_F(IntakeOracleTest, EveryCellTheIntakeWritesIsCovered) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        const trace::IntakeCase c =
            trace::drawIntakeCase(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                  oracle.cartridge());
        const trace::RoutineOnAStep guest = oracle.intake(c);
        EXPECT_TRUE(guest.writes.contains(cartridge::cells::kRecordsNext));
        EXPECT_TRUE(guest.writes.contains(cartridge::cells::kPlayerRecords + c.recordsNext));
        const battle::BattleState port = trace::portIntake(c);
        EXPECT_EQ(oracle.uncoveredWrites(port, guest.writes, &guest.after), "");
        EXPECT_EQ(oracle.carriedReads(c.step.state, guest.reads, &guest.before,
                                      DamageOracle::CarriedFrom::AStep),
                  "");
    });
}

TEST_F(IntakeOracleTest, EveryCellTheAimWritesIsCovered) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        trace::AimCase c = trace::drawAimCase(rng, content().text, content().monsterSprites,
                                              *content().noDanceBackground, oracle.cartridge());
        c.command.command = BattleCommandId::FIGHT;
        const trace::RoutineOnAStep guest = oracle.aim(c);
        EXPECT_TRUE(guest.writes.contains(cartridge::cells::kAdvanceWaitDuration + static_cast<std::uint32_t>(c.actor.index()) * 2));
        const trace::PortAim port = trace::portAim(c);
        EXPECT_EQ(oracle.uncoveredWrites(port.state, guest.writes, &guest.after), "");
        EXPECT_EQ(oracle.carriedReads(c.step.state, guest.reads, &guest.before,
                                      DamageOracle::CarriedFrom::AStep),
                  "");
    });
}

// A sweep: `draws` cases checked, every one agreeing; then a row no draw reached drawn for (`aim`), the case
// the aim reaches it with checked and counted; and every row of its reach table reached.
template <typename Draw, typename Aim, typename Check, typename Reached>
void sweep(std::span<const std::string_view> rows, Draw draw, Aim aim, Check check, Reached reached) {
    std::mt19937 rng{trace::kSweepSeed};
    std::map<std::string_view, int> counts;
    int agreed = 0;
    for (int i = 0; i < kSweepDraws; ++i) {
        const auto c = draw(rng);
        const std::string differences = check(c);
        if (differences.empty()) {
            ++agreed;
            for (const std::string_view row : reached(c)) {
                ++counts[row];
            }
        } else {
            ADD_FAILURE() << "draw " << i << ": " << trace::describe(c) << "\n" << differences;
        }
    }
    EXPECT_EQ(agreed, kSweepDraws);
    for (const std::string_view row : rows) {
        if (counts[row] > 0) {
            continue;
        }
        const auto drawn = aim(rng, row);
        if (!drawn.reached) {
            ADD_FAILURE() << "no case of " << trace::kAimTries << " aimed at " << row << " reached it";
            continue;
        }
        const std::string differences = check(drawn.c);
        if (differences.empty()) {
            ++counts[row];
        } else {
            ADD_FAILURE() << "aimed at " << row << ": " << trace::describe(drawn.c) << "\n" << differences;
        }
    }
    for (const std::string_view row : rows) {
        EXPECT_GT(counts[row], 0) << row;
    }
}

TEST_F(IntakeOracleTest, DrawnRecordsAreTakenInAsThePortTakesThem) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        sweep(
            trace::intakeReachRows(),
            [&](std::mt19937& rng) {
                return trace::drawIntakeCase(rng, content().text, content().monsterSprites,
                                             *content().noDanceBackground, oracle.cartridge());
            },
            [&](std::mt19937& rng, std::string_view row) {
                return trace::drawAimedIntakeCase(rng, content().text, content().monsterSprites,
                                                  *content().noDanceBackground, oracle.cartridge(), row);
            },
            [&](const trace::IntakeCase& c) { return oracle.checkIntake(c); }, trace::intakeReached);
    });
}

TEST_F(IntakeOracleTest, DrawnCommandsAreGivenTheirWaitAndAimedAsThePortDoes) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        sweep(
            trace::aimReachRows(),
            [&](std::mt19937& rng) {
                return trace::drawAimCase(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                          oracle.cartridge());
            },
            [&](std::mt19937& rng, std::string_view row) {
                return trace::drawAimedAimCase(rng, content().text, content().monsterSprites,
                                               *content().noDanceBackground, oracle.cartridge(), row);
            },
            [&](const trace::AimCase& c) { return oracle.checkAim(c); }, trace::aimReached);
    });
}

}  // namespace
}  // namespace ostinato::test
