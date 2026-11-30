// The equipment refresh the loop's head makes (UpdateCharProp, battle/battle_main.asm:5595-5631) with a
// command made after it, and a party member's command rows (UpdateCmdList :13560-13617) and spells
// (UpdateEnabledMagic :14362-14397) enabled or grayed, each run on the cartridge over a loop step of a drawn
// battle and against the port (tools/damage-trace/README.md § Checking): hand cases whose expectations are
// read from the listing and checked on both sides, every cell each routine writes covered by the
// comparison, and 500 drawn cases of each, every row of their reach tables reached.
//
// Every test asks the cartridge on the engine's machine and skips in a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/actions.h"
#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/party_setup.h"
#include "cells/battle/state.h"
#include "cells/ending/records.h"
#include "data/battle_commands.h"
#include "data/item_properties.h"
#include "game/character_record.h"
#include "oracle/damage_oracle.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/item_id.h"
#include "ostinato/item_type.h"
#include "ostinato/status_id.h"
#include "ostinato/weapon_flags.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/equipment_change.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using trace::DamageOracle;
using battle::BattlerSlot;

// The draws each sweep makes (the house count).
constexpr int kSweepDraws = 500;

class EquipmentChangeOracleTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        image_ = new std::vector<std::uint8_t>{vanillaRom()};
        content_ = new assets::IngestedContent{assets::ingestCartridge(image())};
    }
    static void TearDownTestSuite() {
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

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
};

std::vector<std::uint8_t>* EquipmentChangeOracleTest::image_ = nullptr;
assets::IngestedContent* EquipmentChangeOracleTest::content_ = nullptr;

// The step every hand case starts from: the first drawn loop step whose first two party slots hold members
// seated and standing with records, the first holding a spell and an esper, with a monster present; every
// equipment-change flag cleared.
trace::LoopStep baseStep(const DamageOracle& oracle, const assets::IngestedContent& content) {
    std::mt19937 rng{trace::kSweepSeed};
    while (true) {
        trace::LoopStep step = trace::drawLoopStep(rng, content.text, content.monsterSprites,
                                                   *content.noDanceBackground, oracle.cartridge());
        const battle::BattleState& state = step.state;
        const auto ready = [&](int position) {
            const battle::Battler& member = state.at(BattlerSlot::character(position));
            return member.actor && member.record && member.present && !member.status.has(StatusId::DEAD);
        };
        const battle::Battler& first = state.at(BattlerSlot::character(0));
        const bool holdsASpell = std::any_of(first.spells.magic.begin(), first.spells.magic.end(),
                                             [](const auto& entry) { return entry.has_value(); });
        bool monster = false;
        for (int position = 0; position < battle::kMonsterSlots; ++position) {
            monster = monster || state.at(BattlerSlot::monster(position)).present;
        }
        if (!ready(0) || !ready(1) || !holdsASpell || !first.spells.esper || !monster) {
            continue;
        }
        step.state.equipmentChangeFlags.fill(0);
        return step;
    }
}

// A seated member standing with a record, above the lowest empty party slot: the member a refresh that ends on
// the empty slot refreshes before it.
std::optional<BattlerSlot> memberAboveAnEmptySlot(const battle::BattleState& state) {
    std::optional<int> empty;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = state.at(BattlerSlot::character(position));
        if (!member.actor) {
            empty = empty ? empty : position;
        } else if (empty && member.record && member.present && !member.status.has(StatusId::DEAD)) {
            return BattlerSlot::character(position);
        }
    }
    return std::nullopt;
}

// The step the later-stage row starts from: the first loop step at the final battle's second stage or later
// the sweep's seed draws in which a party slot stands empty below a seated member standing with a record, with
// a monster present; every equipment-change flag cleared.
std::optional<trace::LoopStep> laterStageStep(const DamageOracle& oracle, const assets::IngestedContent& content) {
    std::mt19937 rng{trace::kSweepSeed};
    for (int drawn = 0; drawn < kSweepDraws; ++drawn) {
        std::optional<trace::LoopStep> step = trace::drawLaterFinalStageStep(
            rng, content.text, content.monsterSprites, *content.noDanceBackground, oracle.cartridge());
        if (!step || !memberAboveAnEmptySlot(step->state)) {
            continue;
        }
        bool monster = false;
        for (int position = 0; position < battle::kMonsterSlots; ++position) {
            monster = monster || step->state.at(BattlerSlot::monster(position)).present;
        }
        if (monster) {
            step->state.equipmentChangeFlags.fill(0);
            return step;
        }
    }
    return std::nullopt;
}

std::optional<BattlerSlot> firstMonster(const battle::BattleState& state) {
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        if (state.at(BattlerSlot::monster(position)).present) {
            return BattlerSlot::monster(position);
        }
    }
    return std::nullopt;
}

// A weapon and a shield either first member can hold, the weapon's hit rate its own.
ItemId aWeaponFor(const battle::BattleState& state, BattlerSlot slot, WeaponFlags flag = WeaponFlags{}, bool with = true) {
    for (int id = 0; id < static_cast<int>(ItemId::EMPTY); ++id) {
        const auto item = static_cast<ItemId>(id);
        const ItemProperties& properties = getItemProperties(item);
        const bool flagged = flag == WeaponFlags{} || properties.weaponFlags.has(flag) == with;
        if (properties.typeAndUsage.type() == ItemType::WEAPON && properties.hitRateOrDefense != 0 && flagged &&
            battle::battleItem(state, item, 1).equippableBy.has(static_cast<std::uint8_t>(slot.position()))) {
            return item;
        }
    }
    return ItemId::EMPTY;
}

// The record cells a refresh writes for the member in `slot` (UpdateCharProp :5614-5620): the weapon, the
// shield and the first status byte.
std::uint32_t recordCell(const battle::BattleState& state, BattlerSlot slot, std::size_t field) {
    return trace::cells::kCharacterRecords +
           static_cast<std::uint32_t>(*state.at(slot).record) * trace::cells::kRecordSize + static_cast<std::uint32_t>(field);
}

// One refresh read against the listing: what the step is given, and what the refresh and the Possess after it
// leave, on the cartridge's side and the port's.
struct ChangeRow {
    const char* name;
    // Where the row starts: the hand cases' base step (baseStep()), or a later final stage's
    // (laterStageStep()).
    bool atALaterFinalStage = false;
    std::function<void(battle::BattleState&)> setUp;
    // The last attack's level and stat the refresh leaves ($11AF, $11AE) on the cartridge, and on the port
    // unless the two below are given.
    std::function<std::uint8_t(const battle::BattleState&)> level;
    std::function<std::uint8_t(const battle::BattleState&)> stat;
    // The port's, where they part from the cartridge's: a refresh that ends on an empty slot leaves that slot's
    // sums on the cartridge and the refresh before's on the port (docs/Bugs.md).
    std::function<std::uint8_t(const battle::BattleState&)> portLevel = {};
    std::function<std::uint8_t(const battle::BattleState&)> portStat = {};
};

std::uint8_t hitRate(ItemId item) { return getItemProperties(item).hitRateOrDefense; }

// What a hand leaves at $11AE,y: an item of the weapon type its hit rate, anything else nothing
// (CalcEquipEffect :2546-2573, :2611-2641).
std::uint8_t handsHitRate(ItemId item) {
    return getItemProperties(item).typeAndUsage.type() == ItemType::WEAPON ? hitRate(item) : 0;
}

// The member a row's command is made by: the lowest seated member whose flag is set.
BattlerSlot flaggedMember(const battle::BattleState& state) {
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        if (state.equipmentChangeFlags[static_cast<std::size_t>(position)] != 0 && state.at(slot).actor) {
            return slot;
        }
    }
    return BattlerSlot::character(0);
}

std::vector<ChangeRow> changeRows() {
    std::vector<ChangeRow> rows;
    const BattlerSlot first = BattlerSlot::character(0);
    const BattlerSlot second = BattlerSlot::character(1);
    // A weapon traded into the weapon hand and nothing in the shield hand: the record takes both hands' items
    // (:5610-5618); CalcEquipEffect leaves the weapon's hit rate at $11AE and the empty hand's 200 at $11AF
    // (:2611-2641).
    rows.push_back({.name = "a weapon in the weapon hand, nothing in the shield hand",
                    .setUp = [=](battle::BattleState& state) {
                        state.inventory.weaponHands[0] = battle::battleItem(state, aWeaponFor(state, first), 1);
                        state.inventory.shieldHands[0] = battle::battleItem(state, ItemId::EMPTY, 1);
                        state.equipmentChangeFlags[0] = 1;
                    },
                    .level = [](const battle::BattleState&) { return hitRate(ItemId::EMPTY); },
                    .stat = [=](const battle::BattleState& state) { return hitRate(aWeaponFor(state, first)); }});
    // A shield in the shield hand takes the other branch (:2546-2573): $11AF keeps the clear's 0.
    rows.push_back({.name = "a shield in the shield hand",
                    .setUp = [=](battle::BattleState& state) {
                        state.inventory.weaponHands[0] = battle::battleItem(state, aWeaponFor(state, first), 1);
                        state.inventory.shieldHands[0] = battle::battleItem(state, ItemId::BUCKLER, 1);
                        state.equipmentChangeFlags[0] = 1;
                    },
                    .level = [](const battle::BattleState&) { return std::uint8_t{0}; },
                    .stat = [=](const battle::BattleState& state) { return hitRate(aWeaponFor(state, first)); }});
    // The hands swapped: the weapon in the shield hand leaves its hit rate at $11AF, the shield in the weapon
    // hand nothing at $11AE.
    rows.push_back({.name = "the hands swapped",
                    .setUp = [=](battle::BattleState& state) {
                        state.inventory.weaponHands[0] = battle::battleItem(state, ItemId::BUCKLER, 1);
                        state.inventory.shieldHands[0] = battle::battleItem(state, aWeaponFor(state, first), 1);
                        state.equipmentChangeFlags[0] = 1;
                    },
                    .level = [=](const battle::BattleState& state) { return hitRate(aWeaponFor(state, first)); },
                    .stat = [](const battle::BattleState&) { return std::uint8_t{0}; }});
    // Two members flagged, the second slot first (:5597, :5629-5630): the first slot's refresh is the last and
    // leaves the level and the stat.
    rows.push_back({.name = "two members flagged",
                    .setUp = [=](battle::BattleState& state) {
                        state.inventory.weaponHands[0] = battle::battleItem(state, ItemId::EMPTY, 1);
                        state.inventory.shieldHands[0] = battle::battleItem(state, ItemId::BUCKLER, 1);
                        state.inventory.weaponHands[1] = battle::battleItem(state, aWeaponFor(state, second), 1);
                        state.inventory.shieldHands[1] = battle::battleItem(state, ItemId::EMPTY, 1);
                        state.equipmentChangeFlags[0] = 1;
                        state.equipmentChangeFlags[1] = 1;
                    },
                    .level = [](const battle::BattleState&) { return std::uint8_t{0}; },
                    .stat = [](const battle::BattleState&) { return hitRate(ItemId::EMPTY); }});
    // A flag of two, as two status changes leave it: refreshed as a flag of one (:5598-5600 test it for zero).
    rows.push_back({.name = "a flag of two",
                    .setUp = [=](battle::BattleState& state) {
                        state.inventory.weaponHands[0] = battle::battleItem(state, aWeaponFor(state, first), 1);
                        state.inventory.shieldHands[0] = battle::battleItem(state, ItemId::EMPTY, 1);
                        state.equipmentChangeFlags[0] = 2;
                    },
                    .level = [](const battle::BattleState&) { return hitRate(ItemId::EMPTY); },
                    .stat = [=](const battle::BattleState& state) { return hitRate(aWeaponFor(state, first)); }});
    // An Imp: the record's first status byte takes the battler's, Imp among it (:5619-5620).
    rows.push_back({.name = "an Imp",
                    .setUp = [=](battle::BattleState& state) {
                        state.at(first).status.set(StatusId::IMP);
                        state.inventory.weaponHands[0] = battle::battleItem(state, aWeaponFor(state, first), 1);
                        state.inventory.shieldHands[0] = battle::battleItem(state, ItemId::EMPTY, 1);
                        state.equipmentChangeFlags[0] = 1;
                    },
                    .level = [](const battle::BattleState&) { return hitRate(ItemId::EMPTY); },
                    .stat = [=](const battle::BattleState& state) { return hitRate(aWeaponFor(state, first)); }});
    // At a later final stage every empty slot's flag stands at the fill's $FF, and the refresh takes the slots
    // from 3 down, so it ends on the lowest empty slot, below the member flagged (:5597-5631). The empty slot's
    // sums are of the bytes below the first character record (UpdateEquip :2295-2348): zeros on the harness's
    // machine, so the shield hand's item is item 0 and $11AF its hit rate, and $11AE the hit rate of the item
    // bank $7F's byte at $15FA names, item 0 too. Possess after it is made with both (Cmd_1c :3847-3854); the
    // port keeps the refresh before the empty slot's, the flagged member's, and makes Possess with that.
    rows.push_back({.name = "an empty slot refreshed last at a later final stage",
                    .atALaterFinalStage = true,
                    .setUp = [](battle::BattleState& state) {
                        for (int position = 0; position < battle::kPartySlots; ++position) {
                            if (!state.at(BattlerSlot::character(position)).actor) {
                                state.equipmentChangeFlags[static_cast<std::size_t>(position)] = 0xFF;
                            }
                        }
                        state.equipmentChangeFlags[static_cast<std::size_t>(memberAboveAnEmptySlot(state)->position())] = 1;
                    },
                    .level = [](const battle::BattleState&) { return hitRate(ItemId::DIRK); },
                    .stat = [](const battle::BattleState&) { return hitRate(ItemId::DIRK); },
                    .portLevel = [](const battle::BattleState& state) {
                        const auto at = static_cast<std::size_t>(memberAboveAnEmptySlot(state)->position());
                        return handsHitRate(state.inventory.shieldHands[at].item);
                    },
                    .portStat = [](const battle::BattleState& state) {
                        const auto at = static_cast<std::size_t>(memberAboveAnEmptySlot(state)->position());
                        return handsHitRate(state.inventory.weaponHands[at].item);
                    }});
    return rows;
}

// Each row's refresh and the Possess after it on both sides: the flags cleared, the record's hands and status,
// the member's menu marked to be drawn again ($3A58, UpdateCmdList :13568-13569), the level and stat the
// refresh leaves, Possess made with that stat (Cmd_1c :3847-3854 writes none), and the two sides the same
// throughout (checkEquipmentChange()). After an empty slot refreshed last the two sides' level and stat part,
// and the comparison passes the Possess's read of them; the cartridge's are recorded as the test's properties.
TEST_F(EquipmentChangeOracleTest, EachRefreshAndTheCommandAfterItRunAsTheListingSays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::LoopStep base = baseStep(oracle, content());
        const std::optional<trace::LoopStep> later = laterStageStep(oracle, content());
        ASSERT_TRUE(later) << "no later final stage the sweep's seed draws seats a member above an empty slot";
        for (const ChangeRow& row : changeRows()) {
            SCOPED_TRACE(row.name);
            trace::EquipmentChangeCase c{.step = row.atALaterFinalStage ? *later : base,
                                         .actor = BattlerSlot::character(0),
                                         .command = {}};
            row.setUp(c.step.state);
            c.actor = flaggedMember(c.step.state);
            const BattlerSlot monster = *firstMonster(c.step.state);
            c.command = battle::CommandAction{.command = BattleCommandId::POSSESS,
                                              .attack = static_cast<AttackId>(0),
                                              .targets = battle::BattlerSet::of(monster)};
            const battle::BattleState& before = c.step.state;
            const DamageOracle::EquipmentChangeRun guest = oracle.equipmentChange(c);
            const trace::PortEquipmentChange port = trace::portEquipmentChange(c);
            const auto cell = [&](const trace::BattleCells& cells, std::uint32_t at) { return cells[at - trace::cells::kWorkRam]; };
            for (int position = 0; position < battle::kPartySlots; ++position) {
                EXPECT_EQ(cell(guest.refresh.after, trace::cells::kWorkRam + 0x2F30 + static_cast<std::uint32_t>(position)), 0);
                EXPECT_EQ(port.refreshed.equipmentChangeFlags[static_cast<std::size_t>(position)], 0);
            }
            for (int position = 0; position < battle::kPartySlots; ++position) {
                const BattlerSlot slot = BattlerSlot::character(position);
                if (before.equipmentChangeFlags[static_cast<std::size_t>(position)] == 0) {
                    continue;
                }
                EXPECT_TRUE(port.refreshed.menusToRefresh.has(slot));
                EXPECT_NE(cell(guest.refresh.after, trace::cells::kMenusToRefresh) & (1u << position), 0u);
                if (!before.at(slot).actor) {
                    continue;
                }
                const auto at = static_cast<std::size_t>(position);
                const ItemId weapon = before.inventory.weaponHands[at].item;
                const ItemId shield = before.inventory.shieldHands[at].item;
                EXPECT_EQ(cell(guest.refresh.after, recordCell(before, slot, trace::cells::kRecordEquipment)),
                          static_cast<std::uint8_t>(weapon));
                EXPECT_EQ(cell(guest.refresh.after, recordCell(before, slot, trace::cells::kRecordEquipment + 1)),
                          static_cast<std::uint8_t>(shield));
                const game::CharacterRecord& record = port.refreshed.party.characters[*before.at(slot).record];
                EXPECT_EQ(record.weapon, weapon);
                EXPECT_EQ(record.shield, shield);
                EXPECT_EQ(cell(guest.refresh.after, recordCell(before, slot, trace::cells::kRecordFirstStatus)),
                          cell(guest.refresh.before, trace::cells::kStatus12 + static_cast<std::uint32_t>(slot.index()) * 2));
            }
            const std::uint8_t portLevel = row.portLevel ? row.portLevel(before) : row.level(before);
            const std::uint8_t portStat = row.portStat ? row.portStat(before) : row.stat(before);
            if (row.atALaterFinalStage) {
                RecordProperty("cartridge_level_after_an_empty_slots_refresh",
                               cell(guest.refresh.after, trace::cells::kLastAttackLevel));
                RecordProperty("cartridge_stat_after_an_empty_slots_refresh",
                               cell(guest.refresh.after, trace::cells::kLastAttackStat));
            }
            EXPECT_EQ(cell(guest.refresh.after, trace::cells::kLastAttackLevel), row.level(before));
            EXPECT_EQ(cell(guest.refresh.after, trace::cells::kLastAttackStat), row.stat(before));
            EXPECT_EQ(port.refreshed.lastAttackLevel, portLevel);
            EXPECT_EQ(port.refreshed.lastAttackStat, portStat);
            EXPECT_EQ(cell(guest.command.cells.after, trace::cells::kLastAttackStat), row.stat(before));
            EXPECT_EQ(port.command.state.lastAttackStat, portStat);
            EXPECT_EQ(oracle.checkEquipmentChange(c), "");
        }
    });
}

// One member's command rows and spells read against the listing: what the member is given, which row or
// spell list entry the case reads, and whether the listing grays it.
struct ListsRow {
    const char* name;
    std::function<void(battle::BattleState&)> setUp;
    // A command row (0-3), or a spell list entry: the esper (0), a spell place plus one, a lore after them.
    std::optional<std::size_t> commandRow;
    std::function<std::size_t(const battle::BattleState&)> spellEntry;
    bool grayed = false;
    std::optional<std::uint8_t> targeting;  // the row's targeting byte after, where the case is about it
};

// The first spell place the first member holds, and the entry it is in the list (the esper's is entry 0).
std::size_t firstSpellPlace(const battle::BattleState& state) {
    const auto& magic = state.at(BattlerSlot::character(0)).spells.magic;
    for (std::size_t place = 0; place < magic.size(); ++place) {
        if (magic[place]) {
            return place;
        }
    }
    return 0;
}

void holdInTheWeaponHand(battle::BattleState& state, ItemId weapon) {
    const BattlerSlot first = BattlerSlot::character(0);
    game::CharacterRecord& record = state.party.characters[*state.at(first).record];
    record.weapon = weapon;
    record.shield = ItemId::EMPTY;
    state.inventory.weaponHands[0] = battle::battleItem(state, weapon, 1);
    state.inventory.shieldHands[0] = battle::battleItem(state, ItemId::EMPTY, 1);
    battle::applyDerivedStats(state, first, battle::deriveEquipment(record));
}

void putInRow(battle::BattleState& state, BattleCommandId command) {
    state.at(BattlerSlot::character(0)).commands[0] =
        battle::MenuCommand{.command = command, .usable = true, .targeting = battleCommandProperties(command).targeting};
}

std::vector<ListsRow> listsRows() {
    using Id = BattleCommandId;
    const BattlerSlot first = BattlerSlot::character(0);
    std::vector<ListsRow> rows;
    // Morph is grayed while the supply is 15 or less (UpdateCmd_00 :13686-13689: carry set when $0F >= $1CF6).
    for (const auto& [supply, grayed] : {std::pair{15, true}, std::pair{16, false}}) {
        rows.push_back({.name = grayed ? "Morph at a supply of 15" : "Morph at a supply of 16",
                        .setUp = [supply](battle::BattleState& state) {
                            putInRow(state, Id::MORPH);
                            state.party.morphSupply = static_cast<std::uint8_t>(supply);
                        },
                        .commandRow = 0,
                        .grayed = grayed});
    }
    // Runic and Bushido are grayed unless a hand's weapon flags name them ($3BA4-$3BA5: :13573-13577,
    // UpdateCmd_01 :13677-13680, UpdateCmd_02 :13668-13671).
    for (const auto& [command, flag] : {std::pair{Id::RUNIC, WeaponFlags::RUNIC}, std::pair{Id::BUSHIDO, WeaponFlags::SWDTECH}}) {
        for (const bool with : {false, true}) {
            rows.push_back({.name = command == Id::RUNIC ? (with ? "Runic with a Runic weapon" : "Runic with none")
                                                         : (with ? "Bushido with a Bushido weapon" : "Bushido with none"),
                            .setUp = [=](battle::BattleState& state) {
                                holdInTheWeaponHand(state, aWeaponFor(state, first, flag, with));
                                putInRow(state, command);
                            },
                            .commandRow = 0,
                            .grayed = !with});
        }
    }
    // Magic is grayed while Mute (UpdateCmd_05 :13658-13662).
    rows.push_back({.name = "Magic while Mute",
                    .setUp = [](battle::BattleState& state) {
                        putInRow(state, Id::MAGIC);
                        state.at(BattlerSlot::character(0)).status.set(StatusId::SILENCE);
                    },
                    .commandRow = 0,
                    .grayed = true});
    // An Imp's command without the Imp flag is grayed (:13587-13598).
    rows.push_back({.name = "Steal for an Imp",
                    .setUp = [](battle::BattleState& state) {
                        putInRow(state, Id::STEAL);
                        state.at(BattlerSlot::character(0)).status.set(StatusId::IMP);
                    },
                    .commandRow = 0,
                    .grayed = true});
    // Fight with an Offering takes the targeting $4E (UpdateCmd_07 :13640-13649).
    rows.push_back({.name = "Fight with an Offering",
                    .setUp = [=](battle::BattleState& state) {
                        putInRow(state, Id::FIGHT);
                        game::CharacterRecord& record = state.party.characters[*state.at(first).record];
                        record.relic2 = ItemId::OFFERING;
                        state.at(first).relics[1] = ItemId::OFFERING;
                        battle::applyDerivedStats(state, first, battle::deriveEquipment(record));
                    },
                    .commandRow = 0,
                    .grayed = false,
                    .targeting = std::uint8_t{0x4E}});
    // A spell is castable while its cost is below the MP plus one, at most 255 (UpdateEnabledMagic
    // :14369-14375, CheckMagicEnabled :14418-14420).
    const auto spell = [](const battle::BattleState& state) { return firstSpellPlace(state) + 1; };
    const auto cost = [](const battle::BattleState& state) {
        return state.at(BattlerSlot::character(0)).spells.magic[firstSpellPlace(state)]->mpCost;
    };
    rows.push_back({.name = "a spell at exactly the MP",
                    .setUp = [=](battle::BattleState& state) { state.at(first).mp = cost(state); },
                    .spellEntry = spell,
                    .grayed = false});
    rows.push_back({.name = "a spell one past the MP",
                    .setUp = [=](battle::BattleState& state) {
                        state.at(first).mp = static_cast<std::uint16_t>(cost(state) - 1);
                    },
                    .spellEntry = spell,
                    .grayed = true});
    rows.push_back({.name = "a spell with MP past 255",
                    .setUp = [=](battle::BattleState& state) { state.at(first).mp = 300; },
                    .spellEntry = spell,
                    .grayed = false});
    // The esper is grayed once summoned (UpdateEnabledMagic :14383-14387) and for an Imp, which can cast Imp
    // alone (CheckMagicEnabled :14411-14417).
    rows.push_back({.name = "the esper summoned",
                    .setUp = [=](battle::BattleState& state) {
                        state.at(first).mp = 999;
                        state.espersSummoned.add(first);
                    },
                    .spellEntry = [](const battle::BattleState&) { return std::size_t{0}; },
                    .grayed = true});
    rows.push_back({.name = "the esper for an Imp",
                    .setUp = [=](battle::BattleState& state) {
                        state.at(first).mp = 999;
                        state.espersSummoned.remove(first);
                        state.at(first).status.set(StatusId::IMP);
                    },
                    .spellEntry = [](const battle::BattleState&) { return std::size_t{0}; },
                    .grayed = true});
    rows.push_back({.name = "the esper castable",
                    .setUp = [=](battle::BattleState& state) {
                        state.at(first).mp = 999;
                        state.espersSummoned.remove(first);
                    },
                    .spellEntry = [](const battle::BattleState&) { return std::size_t{0}; },
                    .grayed = false});
    return rows;
}

// Each row's member worked out on both sides: the row or entry grayed or enabled as the listing says, the
// targeting where the row is about it, and the two sides the same throughout (checkCommandLists()).
TEST_F(EquipmentChangeOracleTest, EachCommandRowAndSpellIsGrayedAsTheListingSays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::LoopStep base = baseStep(oracle, content());
        const BattlerSlot first = BattlerSlot::character(0);
        for (const ListsRow& row : listsRows()) {
            SCOPED_TRACE(row.name);
            trace::CommandListsCase c{.step = base};
            row.setUp(c.step.state);
            const auto cell = [](const trace::BattleCells& cells, std::uint32_t at) { return cells[at - trace::cells::kWorkRam]; };
            if (row.commandRow) {
                const trace::RoutineOnAStep guest = oracle.commandList(c, first);
                const battle::BattleState port = trace::portCommandList(c, first);
                const std::uint32_t at = trace::cells::kCommandMenus + static_cast<std::uint32_t>(*row.commandRow) * trace::cells::kCommandRowSize;
                EXPECT_EQ((cell(guest.after, at + 1) & trace::cells::kGrayBit) != 0, row.grayed);
                EXPECT_EQ(port.at(first).commands[*row.commandRow].usable, !row.grayed);
                if (row.targeting) {
                    EXPECT_EQ(cell(guest.after, at + 2), *row.targeting);
                    EXPECT_EQ(port.at(first).commands[*row.commandRow].targeting.bits, *row.targeting);
                }
            } else {
                const trace::RoutineOnAStep guest = oracle.enabledMagic(c, first);
                const battle::BattleState port = trace::portEnabledMagic(c, first);
                const std::size_t entry = row.spellEntry(c.step.state);
                const std::uint32_t at = trace::cells::kSpellLists + static_cast<std::uint32_t>(entry) * trace::cells::kSpellEntrySize;
                EXPECT_EQ((cell(guest.after, at + 1) & trace::cells::kNotCastableBit) != 0, row.grayed);
                const battle::SpellList& list = port.at(first).spells;
                const bool castable = entry == 0 ? list.summon.castable : list.magic[entry - 1]->castable;
                EXPECT_EQ(castable, !row.grayed);
            }
            EXPECT_EQ(oracle.checkCommandLists(c), "");
        }
    });
}

// The write-set gate sees the routines' writes: a drawn refresh clears the flags it reads, the command rows'
// routine marks the member's menu, and every cell the refresh, the command after it and the two lists'
// routines write is one the comparison covers or lists; every cell they read that the laying did not write is
// one the step's state holds.
TEST_F(EquipmentChangeOracleTest, EveryCellTheRefreshAndTheListsWriteIsCovered) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        const trace::EquipmentChangeCase change = trace::drawEquipmentChangeCase(
            rng, content().text, content().monsterSprites, *content().noDanceBackground, oracle.cartridge());
        const DamageOracle::EquipmentChangeRun refresh = oracle.equipmentChange(change);
        const auto actor = static_cast<std::uint32_t>(change.actor.position());
        EXPECT_TRUE(refresh.refresh.writes.contains(trace::cells::kWorkRam + 0x2F30 + actor));
        const trace::PortEquipmentChange portRefresh = trace::portEquipmentChange(change);
        EXPECT_EQ(oracle.uncoveredWrites(portRefresh.refreshed, change.step.boosts, refresh.refresh.writes,
                                         &refresh.refresh.after),
                  "");
        EXPECT_EQ(oracle.carriedReads(change.step.state, change.step.boosts, refresh.refresh.reads,
                                      &refresh.refresh.before, DamageOracle::CarriedFrom::AStep),
                  "");

        const trace::CommandListsCase c = trace::drawCommandListsCase(
            rng, content().text, content().monsterSprites, *content().noDanceBackground, oracle.cartridge());
        const BattlerSlot member = trace::listedMembers(c).front();
        const trace::RoutineOnAStep rows = oracle.commandList(c, member);
        EXPECT_TRUE(rows.writes.contains(trace::cells::kMenusToRefresh));
        const battle::BattleState portRows = trace::portCommandList(c, member);
        EXPECT_EQ(oracle.uncoveredWrites(portRows, c.step.boosts, rows.writes, &rows.after), "");
        EXPECT_EQ(oracle.carriedReads(c.step.state, c.step.boosts, rows.reads, &rows.before,
                                      DamageOracle::CarriedFrom::AStep),
                  "");
        const trace::RoutineOnAStep spells = oracle.enabledMagic(c, member);
        const battle::BattleState portSpells = trace::portEnabledMagic(c, member);
        EXPECT_EQ(oracle.uncoveredWrites(portSpells, c.step.boosts, spells.writes, &spells.after), "");
        EXPECT_EQ(oracle.carriedReads(c.step.state, c.step.boosts, spells.reads, &spells.before,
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

TEST_F(EquipmentChangeOracleTest, DrawnRefreshesAndTheCommandsAfterThemRunAsThePortRunsThem) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        sweep(
            trace::equipmentChangeReachRows(),
            [&](std::mt19937& rng) {
                return trace::drawEquipmentChangeCase(rng, content().text, content().monsterSprites,
                                                      *content().noDanceBackground, oracle.cartridge());
            },
            [&](std::mt19937& rng, std::string_view row) {
                return trace::drawAimedEquipmentChangeCase(rng, content().text, content().monsterSprites,
                                                           *content().noDanceBackground, oracle.cartridge(), row);
            },
            [&](const trace::EquipmentChangeCase& c) { return oracle.checkEquipmentChange(c); },
            trace::equipmentChangeReached);
    });
}

TEST_F(EquipmentChangeOracleTest, DrawnCommandRowsAndSpellsAreGrayedAsThePortGraysThem) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        sweep(
            trace::commandListsReachRows(),
            [&](std::mt19937& rng) {
                return trace::drawCommandListsCase(rng, content().text, content().monsterSprites,
                                                   *content().noDanceBackground, oracle.cartridge());
            },
            [&](std::mt19937& rng, std::string_view row) {
                return trace::drawAimedCommandListsCase(rng, content().text, content().monsterSprites,
                                                        *content().noDanceBackground, oracle.cartridge(), row);
            },
            [&](const trace::CommandListsCase& c) { return oracle.checkCommandLists(c); },
            trace::commandListsReached);
    });
}

}  // namespace
}  // namespace ostinato::test
