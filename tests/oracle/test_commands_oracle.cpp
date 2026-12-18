// The battle commands' bodies (CmdTbl, battle/battle_main.asm:4157-4209), each run on the cartridge by its
// body alone over a loop step of a drawn battle and against the port (tools/damage-trace/README.md
// § Checking): the table the bodies are found through, hand cases whose expectations are read from the
// listing and checked on both sides, every cell a body writes covered by the comparison, and 500 drawn
// cases of the commands with an attack of their own, every row of the reach table reached.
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
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/actions.h"
#include "battle/attack.h"
#include "battle/battle_state.h"
#include "battle/battle_rng.h"
#include "battle/battler_set.h"
#include "battle/commands.h"
#include "battle/links.h"
#include "data/battle_commands.h"
#include "data/battle_tables.h"
#include "data/dance_properties.h"
#include "data/monster_attacks.h"
#include "data/monster_properties.h"
#include "data/monster_special_anim.h"
#include "data/text_corpus.h"
#include "game/battle_switches.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_flags.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/dance_id.h"
#include "ostinato/item_effects.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "ostinato/status_id.h"

#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "oracle/damage_oracle.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/commands.h"
#include "scenarios/battle/script_shown.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using trace::DamageOracle;
using battle::BattlerSet;
using battle::BattlerSlot;
using Id = BattleCommandId;

// The draws the sweep makes (the house count).
constexpr int kSweepDraws = 500;

// The command bodies' table and the bodies it points at on the US cartridges; a HiROM image holds bank $C2
// from offset $020000.
constexpr std::uint32_t kCommandTable = 0xC219C7;
constexpr std::size_t kCommandBodies = 31;
constexpr std::size_t offsetOf(std::uint32_t at) {
    return at - 0xC00000;
}

// The battle program's copy of the story's switches, a bit each from $3EB4 (game::kTerraMagicSceneSwitch's
// is $3EBC bit 1, which Cmd_02 :3665-3667 clears).
constexpr std::uint32_t kStorySwitches = 0x7E3EB4;
// The Dragon Horn's flag ($3A8E, Cmd_16 :3880) and the extra multiplier ($BD, :3873 and SpearEffect :3284).
constexpr std::uint32_t kDragonHorn = 0x7E3A8E;
constexpr std::uint32_t kExtraMultiplier = 0x7E00BD;
// A status 3 and 4 pair per battler: Dance is status 3's bit 0 (:3708-3710, STATUS3::DANCE), Rage status 4's
// bit 0 (:3347-3349) and Hide its bit 5 (:3889-3891).
constexpr std::uint8_t kDanceBit = 0x01;
constexpr std::uint8_t kRageBit = 0x01;
constexpr std::uint8_t kHideBit = 0x20;
// $3A46 bit 4: the caster's turn ends once the action is over.
constexpr std::uint32_t kTurnFlags = 0x7E3A46;
constexpr std::uint8_t kSonicDiveBit = 0x10;
// The battlefield, a word whose low byte is the background (BATTLE_BG).
constexpr std::uint32_t kBattlefield = 0x7E11E2;
// Joker Doom's name, the attack-name entry ShowAttackName_07 queues (:8760-8762).
constexpr int kJokerDoomName = 0x55;

// The first monster on the field and standing.
std::optional<BattlerSlot> firstMonster(const battle::BattleState& state) {
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        const battle::Battler& monster = state.at(BattlerSlot::monster(position));
        if (monster.present && !monster.status.has(StatusId::DEAD)) {
            return BattlerSlot::monster(position);
        }
    }
    return std::nullopt;
}

class CommandsOracleTest : public ::testing::Test {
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
    // standing, the first holding a spell and one Morph can be put on (a battle with Terra's morph made
    // permanent can put it on no one: refreshStatusImmunity()), and a monster standing; the party members'
    // Muddled, Zombie, Imp, Charm, Hide and actions taken off, so each case sets its own.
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
                const auto& spells = step.state.at(BattlerSlot::character(0)).spells.magic;
                const bool holdsASpell =
                    std::any_of(spells.begin(), spells.end(), [](const auto& entry) { return entry.has_value(); });
                const bool morphable =
                    step.state.at(BattlerSlot::character(0)).inflictableStatuses.has(StatusId::MORPH);
                if (standing != battle::kPartySlots || !firstMonster(step.state) || !holdsASpell || !morphable) {
                    continue;
                }
                for (int position = 0; position < battle::kPartySlots; ++position) {
                    battle::Battler& member = step.state.at(BattlerSlot::character(position));
                    for (const StatusId status :
                         {StatusId::CONFUSE, StatusId::ZOMBIE, StatusId::IMP, StatusId::HIDE, StatusId::CHANT}) {
                        member.status.clear(status);
                    }
                    member.charmedBy.reset();
                    member.actions.clear();
                    member.counterActions.clear();
                }
                base_ = new trace::LoopStep{std::move(step)};
            }
        }
        return *base_;
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
    static trace::LoopStep* base_;
};

std::vector<std::uint8_t>* CommandsOracleTest::image_ = nullptr;
assets::IngestedContent* CommandsOracleTest::content_ = nullptr;
trace::LoopStep* CommandsOracleTest::base_ = nullptr;

// --- the table -----------------------------------------------------------------------------------

// The table the bodies are found through, and an image whose table points elsewhere refused.
TEST_F(CommandsOracleTest, TheTableOfCommandBodiesPointsAtTheThirtyOneBodiesAndAnotherIsRefused) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        const std::vector<std::uint8_t> table =
            oracle.machine().read(retropp::MemoryRegion{.at = kCommandTable, .size = kCommandBodies * 2});
        const auto word = [&](Id command) {
            const auto at = static_cast<std::size_t>(command) * 2;
            return static_cast<std::uint16_t>(table[at] | table[at + 1] << 8);
        };
        EXPECT_EQ(word(Id::FIGHT), 0x15C8);                 // Cmd_00
        EXPECT_EQ(word(Id::X_MAGIC), word(Id::MAGIC));      // Cmd_02 and Cmd_17 are one body
        EXPECT_EQ(word(Id::MAGITEK), word(Id::LORE));       // Cmd_0c and Cmd_1d
        EXPECT_EQ(word(Id::MIMIC), 0x151E);                 // CmdNoEffect
        EXPECT_EQ(word(battle::kRouletteCommand), 0x19B2);  // Cmd_1e
    });
    for (const Id command : {Id::FIGHT, Id::BUSHIDO, battle::kRouletteCommand}) {
        trace::runOnLoop([&] {
            const std::span<const std::uint8_t> original = image();
            std::vector<std::uint8_t> other(original.begin(), original.end());
            other[offsetOf(kCommandTable) + static_cast<std::size_t>(command) * 2] ^= 0xFF;
            EXPECT_THROW(DamageOracle{other}, std::runtime_error) << static_cast<int>(command);
        });
    }
}

// --- the hand cases ------------------------------------------------------------------------------

std::string name(int kind, int number) {
    return "name " + std::to_string(kind) + " " + std::to_string(number);
}

std::string animation(Id command, int attack) {
    return "animation " + std::to_string(static_cast<int>(command)) + " " + std::to_string(attack);
}

int raw(AttackId attack) {
    return static_cast<int>(attack);
}

int raw(ItemId item) {
    return static_cast<int>(item);
}

// Each of `wanted` among `shown`, in order: a line that is the wanted one, or starts with it and a space.
void expectLines(const std::vector<std::string>& shown, const std::vector<std::string>& wanted, const char* who) {
    std::size_t next = 0;
    for (const std::string& line : shown) {
        if (next < wanted.size() && (line == wanted[next] || line.starts_with(wanted[next] + " "))) {
            ++next;
        }
    }
    std::string all;
    for (const std::string& line : shown) {
        all += "\n  " + line;
    }
    EXPECT_EQ(next, wanted.size()) << who << " did not show \"" << (next < wanted.size() ? wanted[next] : "")
                                   << "\" in order; it showed:" << all;
}

// The bits `mask` of a cell, as the listing says the body leaves them.
struct CellBits {
    std::uint32_t at;
    std::uint8_t mask;
    std::uint8_t value;
};

// One body read against the listing: what the case is given, the script lines both sides show in order, the
// cartridge's cells after the body, and what the port's state holds after it.
struct CommandRow {
    const char* name;
    std::function<void(trace::CommandCase&, BattlerSlot monster)> setUp;
    std::function<std::vector<std::string>(const trace::CommandCase&)> lines;
    std::function<std::vector<CellBits>(const trace::CommandCase&)> cells;
    std::function<void(const battle::BattleState&, const trace::CommandCase&)> port;
};

constexpr BattlerSlot kMember = BattlerSlot::character(0);

battle::SpellListEntry& firstMagicEntry(battle::BattleState& state) {
    for (std::optional<battle::SpellListEntry>& entry : state.at(kMember).spells.magic) {
        if (entry) {
            return *entry;
        }
    }
    throw std::logic_error("the base step's member holds no spell");
}

// The case's command for the member: the command, its attack, one target.
void command(trace::CommandCase& c, Id id, AttackId attack, BattlerSet targets) {
    c.actor = kMember;
    c.command = battle::CommandAction{.command = id, .attack = attack, .targets = targets};
    c.command.mpCost = battle::commandMpCost(c.step.state, c.actor, c.command);
}

std::uint32_t at(std::uint32_t base, BattlerSlot slot) {
    return base + static_cast<std::uint32_t>(slot.index()) * 2;
}

const auto noCells = [](const trace::CommandCase&) { return std::vector<CellBits>{}; };
const auto noPort = [](const battle::BattleState&, const trace::CommandCase&) {};

// The random numbers' position set to the first whose next draw `wanted` accepts.
void aimTheDraw(battle::BattleState& state, const std::function<bool(std::uint8_t)>& wanted) {
    for (int position = 0; position < 256; ++position) {
        if (wanted(battle::kRngTableEntries[static_cast<std::uint8_t>(position + 1)])) {
            state.rng = battle::BattleRng{static_cast<std::uint8_t>(position)};
            return;
        }
    }
    ADD_FAILURE() << "no position draws what the case wants";
}

std::vector<CommandRow> commandRows() {
    std::vector<CommandRow> rows;
    // Magic (Cmd_02 :3658-3682, _1765 :3691-3701): named by the spell (kind 0, ShowAttackName_00 :8707-8710)
    // and shown as Magic with the spell; its cost taken from the caster's MP (:8161-8183).
    rows.push_back({.name = "Magic",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        battle::SpellListEntry& spell = firstMagicEntry(c.step.state);
                        spell.mpCost = 7;
                        c.step.state.at(kMember).mp = 99;
                        command(c, Id::MAGIC, spell.spell, BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase& c) {
                        const int spell = raw(c.command.attack);
                        return std::vector{name(0, spell), animation(Id::MAGIC, spell)};
                    },
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kMp, kMember), 0xFF, 92}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) { EXPECT_EQ(s.at(kMember).mp, 92); }});
    // The same with too little MP (:8163-8178): the animation, then battle message $28, and no MP taken.
    rows.push_back({.name = "Magic with its MP not met",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        battle::SpellListEntry& spell = firstMagicEntry(c.step.state);
                        spell.mpCost = 7;
                        c.step.state.at(kMember).mp = 3;
                        command(c, Id::MAGIC, spell.spell, BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase& c) {
                        return std::vector<std::string>{animation(Id::MAGIC, raw(c.command.attack)), "message 40"};
                    },
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kMp, kMember), 0xFF, 3}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) { EXPECT_EQ(s.at(kMember).mp, 3); }});
    // X-Magic runs Magic's body (Cmd_17 :3659) and is shown as X-Magic.
    rows.push_back({.name = "X-Magic",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        c.step.state.at(kMember).mp = 999;
                        command(c, Id::X_MAGIC, firstMagicEntry(c.step.state).spell, BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase& c) {
                        const int spell = raw(c.command.attack);
                        return std::vector{name(0, spell), animation(Id::X_MAGIC, spell)};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Terra's spell while the story asks for her scene (:3660-3672): the switch cleared, battle event 6 queued.
    rows.push_back({.name = "Terra's scene",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        battle::Battler& member = c.step.state.at(kMember);
                        member.actor = CharacterPropId::TERRA;
                        member.mp = 999;
                        c.step.state.switches.set(game::kTerraMagicSceneSwitch);
                        command(c, Id::MAGIC, firstMagicEntry(c.step.state).spell, BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase& c) { return std::vector{name(0, raw(c.command.attack))}; },
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{kStorySwitches + game::kTerraMagicSceneSwitch / 8,
                                                      static_cast<std::uint8_t>(1u << game::kTerraMagicSceneSwitch % 8), 0}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_FALSE(s.switches.isSet(game::kTerraMagicSceneSwitch));
                    }});
    // Lore and Magitek share a body (Cmd_0c, Cmd_1d :3678-3682): named by the attack, shown as the command.
    rows.push_back({.name = "Lore",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        c.step.state.at(kMember).mp = 999;
                        command(c, Id::LORE, AttackId::AQUA_RAKE, BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, raw(AttackId::AQUA_RAKE)), animation(Id::LORE, raw(AttackId::AQUA_RAKE))};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "Magitek",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::MAGITEK, AttackId::FIRE_BEAM, BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, raw(AttackId::FIRE_BEAM)), animation(Id::MAGITEK, raw(AttackId::FIRE_BEAM))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Summon (Cmd_19 :3688-3689): named by the esper's index (kind 2, ShowAttackName_02 :8724-8728).
    rows.push_back({.name = "Summon",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        c.step.state.at(kMember).mp = 999;
                        command(c, Id::SUMMON, AttackId::RAMUH, BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(2, 0), animation(Id::SUMMON, raw(AttackId::RAMUH))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Palidor's Sonic Dive (AttackerEffect_13 :10763-10766) sets $3A46 bit 4, which ends the caster's turn
    // once the action is over (ExecAction :271-273).
    rows.push_back({.name = "Palidor's Sonic Dive",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        c.step.state.at(kMember).mp = 999;
                        command(c, Id::SUMMON, AttackId::PALIDOR, BattlerSet{BattleSlotMask{0x0F}, BattleSlotMask{}});
                    },
                    .lines = [](const trace::CommandCase&) { return std::vector{animation(Id::SUMMON, raw(AttackId::PALIDOR))}; },
                    .cells = [](const trace::CommandCase&) { return std::vector<CellBits>{{kTurnFlags, kSonicDiveBit, kSonicDiveBit}}; },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) { EXPECT_TRUE(s.endTurnAfterAction); }});
    // Slot (Cmd_0f :3639-3652): Joker Doom named $55 (kind 0, ShowAttackName_07 :8754-8763); a reel's esper
    // through Summon's body, shown as Slot; Lagomorph with battle message 7, which ExecAttack queues after
    // the attack (:8111-8118); any other through Magic's body.
    rows.push_back({.name = "a Joker Doom",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        command(c, Id::SLOT, AttackId::L5_DOOM, BattlerSet{BattleSlotMask{}, BattleSlotMask{0x3F}});
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, kJokerDoomName), animation(Id::SLOT, raw(AttackId::L5_DOOM))};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "a reel's esper",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::SLOT, AttackId::RAMUH, BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(2, 0), animation(Id::SLOT, raw(AttackId::RAMUH))};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "Lagomorph",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::SLOT, AttackId::LAGOMORPH, BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector<std::string>{name(0, raw(AttackId::LAGOMORPH)), animation(Id::SLOT, raw(AttackId::LAGOMORPH)),
                                                        "message 7"};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "another reel",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::SLOT, AttackId::H_BOMB, BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, raw(AttackId::H_BOMB)), animation(Id::SLOT, raw(AttackId::H_BOMB))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Health and Shock (Cmd_1a, Cmd_1b :3619-3633): Cure 2 and Shock, named by the command (kind 5,
    // ShowAttackName_05 :8734-8736).
    rows.push_back({.name = "Health",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        command(c, Id::HEALTH, static_cast<AttackId>(0), BattlerSet::of(BattlerSlot::character(1)));
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(5, static_cast<int>(Id::HEALTH)), animation(Id::HEALTH, raw(AttackId::CURE_2))};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "Shock",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::SHOCK, static_cast<AttackId>(0), BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(5, static_cast<int>(Id::SHOCK)), animation(Id::SHOCK, raw(AttackId::SHOCK))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Item (Cmd_01 :3954-4005): named by the item (kind 1, ShowAttackName_01 :8716-8718), the user's hand
    // emptied ($32F4 set to $FF, :3963-3967) for an item that is used up.
    rows.push_back({.name = "Item",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        c.step.state.at(kMember).itemInHand = ItemId::POTION;
                        command(c, Id::ITEM, static_cast<AttackId>(ItemId::POTION), BattlerSet::of(BattlerSlot::character(1)));
                    },
                    .lines = [](const trace::CommandCase&) { return std::vector{name(1, raw(ItemId::POTION))}; },
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kItemInHand, kMember), 0xFF, 0xFF}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_FALSE(s.at(kMember).itemInHand.has_value());
                    }});
    // Throw (Cmd_08 :3943-3948) shows the thrown item; an edge casts its spell and still shows the item, the
    // spell swapped in for Item alone (:3991-3995).
    rows.push_back({.name = "Throw",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        c.step.state.at(kMember).itemInHand = ItemId::DIRK;
                        command(c, Id::THROW, static_cast<AttackId>(ItemId::DIRK), BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(1, raw(ItemId::DIRK)), animation(Id::THROW, raw(ItemId::DIRK))};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "a thrown edge",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        c.step.state.at(kMember).itemInHand = ItemId::FIRE_SKEAN;
                        command(c, Id::THROW, static_cast<AttackId>(ItemId::FIRE_SKEAN), BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(1, raw(ItemId::FIRE_SKEAN)), animation(Id::THROW, raw(ItemId::FIRE_SKEAN))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Tools (Cmd_09 :3933-3937): shown by the tool's index among the tools', the item less $A3.
    rows.push_back({.name = "Tools",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        command(c, Id::TOOLS, static_cast<AttackId>(ItemId::DRILL), BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(1, raw(ItemId::DRILL)),
                                           animation(Id::TOOLS, raw(ItemId::DRILL) - raw(ItemId::NOISEBLASTER))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Dance (Cmd_13 :3707-3736) on its own field: Dance set, no background change ($FF), the step through
    // Magic's body; a dancer with no dance of its own takes the last one chosen ($3A6F into $32E1, :3713-3716).
    for (const bool ownDance : {true, false}) {
        rows.push_back({.name = ownDance ? "a dance on its own field" : "a dancer with no dance of its own",
                        .setUp = [ownDance](trace::CommandCase& c, BattlerSlot m) {
                            battle::BattleState& s = c.step.state;
                            s.background = BattleBackgroundId::FIELD_WOB;
                            battle::Battler& member = s.at(kMember);
                            if (ownDance) {
                                member.dance = DanceId::WIND_SONG;
                            } else {
                                member.dance.reset();
                                s.lastDance = DanceId::WIND_SONG;
                            }
                            command(c, Id::DANCE, getDanceProperties(DanceId::WIND_SONG).attacks[0], BattlerSet::of(m));
                        },
                        .lines = [](const trace::CommandCase& c) {
                            return std::vector{name(0, raw(c.command.attack)), animation(Id::DANCE, raw(c.command.attack)) + " 255"};
                        },
                        .cells = [](const trace::CommandCase&) {
                            return std::vector<CellBits>{
                                {at(cartridge::cells::kDanceDanced, kMember), 0xFF, static_cast<std::uint8_t>(DanceId::WIND_SONG)},
                                {at(cartridge::cells::kStatus34, kMember), kDanceBit, kDanceBit}};
                        },
                        .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                            EXPECT_EQ(s.at(kMember).dance, DanceId::WIND_SONG);
                            EXPECT_TRUE(s.at(kMember).status.has(StatusId::DANCE));
                        }});
    }
    // A dance of none with no last dance (Cmd_13 :3713-3736): $32E1 and $3A6F both $FF, as a member who has
    // never danced mimicking a Dance while the last dance is none carries them, so A stays $FF and matches no
    // field's dance (:3717-3719). On heads (RandCarry's carry set, :3720-3721) the field becomes the byte $FF
    // past DanceBG (:3722-3725), $00 on this cartridge, and the step goes through Magic's body; on tails the
    // stumble: Dance cleared, the stumble's animation $20, then battle message $06 (:3727-3736; the attack
    // frame queues the message after the animation, :8111-8118).
    for (const bool heads : {true, false}) {
        rows.push_back({.name = heads ? "a dance of none with no last dance, heads" : "a dance of none with no last dance, tails",
                        .setUp = [heads](trace::CommandCase& c, BattlerSlot m) {
                            battle::BattleState& s = c.step.state;
                            s.background = BattleBackgroundId::SNOWFIELDS;
                            s.at(kMember).dance.reset();
                            s.lastDance.reset();
                            aimTheDraw(s, [heads](std::uint8_t draw) { return ((draw & 1) != 0) == heads; });
                            command(c, Id::DANCE, getDanceProperties(DanceId::WIND_SONG).attacks[0], BattlerSet::of(m));
                        },
                        .lines = [heads](const trace::CommandCase& c) {
                            if (heads) {
                                return std::vector{name(0, raw(c.command.attack)),
                                                   animation(Id::DANCE, raw(c.command.attack)) + " " +
                                                       std::to_string(static_cast<int>(BattleBackgroundId::FIELD_WOB))};
                            }
                            return std::vector<std::string>{"animation 32", "message 6"};
                        },
                        .cells = [heads](const trace::CommandCase&) {
                            const BattleBackgroundId field = heads ? BattleBackgroundId::FIELD_WOB : BattleBackgroundId::SNOWFIELDS;
                            return std::vector<CellBits>{
                                {kBattlefield, 0xFF, static_cast<std::uint8_t>(field)},
                                {at(cartridge::cells::kDanceDanced, kMember), 0xFF, 0xFF},
                                {at(cartridge::cells::kStatus34, kMember), kDanceBit, heads ? kDanceBit : std::uint8_t{0}}};
                        },
                        .port = [heads](const battle::BattleState& s, const trace::CommandCase&) {
                            EXPECT_EQ(s.background, heads ? BattleBackgroundId::FIELD_WOB : BattleBackgroundId::SNOWFIELDS);
                            EXPECT_FALSE(s.at(kMember).dance.has_value());
                            EXPECT_EQ(s.at(kMember).status.has(StatusId::DANCE), heads);
                        }});
    }
    // Blitz (Cmd_0a :3371-3392): a blitz named by its attack (kind 0 from $3A7D, ShowAttackName_08
    // :8769-8773), shown by its index; one the party has not learned ($EE) is Pummel's, hitting no one, with
    // battle message $43 (:3372-3380).
    rows.push_back({.name = "a Blitz",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        command(c, Id::BLITZ, static_cast<AttackId>(raw(AttackId::PUMMEL) + 2), BattlerSet{});
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, raw(AttackId::PUMMEL) + 2), animation(Id::BLITZ, 2)};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "a Blitz not known",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        command(c, Id::BLITZ, static_cast<AttackId>(0xEE), BattlerSet{});
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector<std::string>{animation(Id::BLITZ, 0), "message 67"};
                    },
                    .cells = noCells,
                    .port = noPort});
    // Bushido (Cmd_07 :3898-3927): named and shown by the technique's index (kind 4); Retort readied shows
    // only the stance ($B6 rotated to $80, no name) and sets the trigger, Retort answered clears it and is
    // named.
    rows.push_back({.name = "a Bushido technique",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        command(c, Id::BUSHIDO, static_cast<AttackId>(raw(AttackId::DISPATCH) + 2), BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase&) { return std::vector{name(4, 2), animation(Id::BUSHIDO, 2)}; },
                    .cells = noCells,
                    .port = noPort});
    for (const bool up : {false, true}) {
        rows.push_back({.name = up ? "Retort answered" : "Retort readied",
                        .setUp = [up](trace::CommandCase& c, BattlerSlot) {
                            c.step.state.at(kMember).triggers.retort = up;
                            command(c, Id::BUSHIDO, AttackId::RETORT, BattlerSet::of(kMember));
                        },
                        .lines = [up](const trace::CommandCase&) {
                            return up ? std::vector{name(4, 1), animation(Id::BUSHIDO, 1)}
                                      : std::vector{animation(Id::BUSHIDO, trace::kBushidoStanceOnlyBit)};
                        },
                        .cells = [up](const trace::CommandCase&) {
                            return std::vector<CellBits>{{at(cartridge::cells::kTriggers, kMember), cartridge::cells::kRetortBit,
                                                          static_cast<std::uint8_t>(up ? 0 : cartridge::cells::kRetortBit)}};
                        },
                        .port = [up](const battle::BattleState& s, const trace::CommandCase&) {
                            EXPECT_EQ(s.at(kMember).triggers.retort, !up);
                        }});
    }
    // Jump (Cmd_16 :3860-3892): the jumper out of hiding; the multiplier one more ($BD), two with a spear in
    // either hand (SpearEffect :3279-3286); a Dragon Horn sets its flag ($3A8E counted down from 0).
    for (const int kind : {0, 1, 2}) {
        rows.push_back({.name = kind == 0 ? "a jump" : kind == 1 ? "a jump with a spear" : "a jump with a Dragon Horn",
                        .setUp = [kind](trace::CommandCase& c, BattlerSlot m) {
                            battle::Battler& member = c.step.state.at(kMember);
                            member.status.set(StatusId::HIDE);
                            member.weaponHand.item = kind == 1 ? ItemId::MITHRIL_PIKE : ItemId::DIRK;
                            member.shieldHand.item = ItemId::EMPTY;
                            member.relicEffects2.clear(RelicEffect2::CONTINUOUS_JUMP);
                            if (kind == 2) {
                                member.relicEffects2.set(RelicEffect2::CONTINUOUS_JUMP);
                            }
                            command(c, Id::JUMP, static_cast<AttackId>(0), BattlerSet::of(m));
                        },
                        .lines = [](const trace::CommandCase&) { return std::vector<std::string>{}; },
                        .cells = [kind](const trace::CommandCase&) {
                            std::vector<CellBits> cells{{at(cartridge::cells::kStatus34 + 1, kMember), kHideBit, 0},
                                                        {kExtraMultiplier, 0xFF, static_cast<std::uint8_t>(kind == 1 ? 2 : 1)}};
                            if (kind == 2) {
                                cells.push_back({kDragonHorn, 0xFF, 0xFF});
                            }
                            return cells;
                        },
                        .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                            EXPECT_FALSE(s.at(kMember).status.has(StatusId::HIDE));
                        }});
    }
    // Rage (Cmd_10 :3334-3354): Rage set; a rager with no monster of its own ($FF) takes the last rager's
    // ($3A93, :3335-3345). With no one having raged, the last rager is slot 0, and a copy of its $FF rages as
    // monster 255 with the high byte zero (SetRage :1001-1013): Pugs' animation and attack graphic in both
    // hands, and the attack the action holds, 0, cast as Magic.
    rows.push_back({.name = "a rage no one has chosen",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        battle::BattleState& s = c.step.state;
                        for (int position = 0; position < battle::kPartySlots; ++position) {
                            s.at(BattlerSlot::character(position)).fightsAs.reset();
                        }
                        s.lastRager.reset();
                        command(c, Id::RAGE, AttackId{}, BattlerSet{});
                    },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{}; },
                    .cells = [](const trace::CommandCase&) {
                        const auto graphic = static_cast<std::uint8_t>(getMonsterProperties(MonsterId::PUGS).attackGraphic);
                        const std::uint32_t named = at(cartridge::cells::kNamedMonster, kMember);
                        const std::uint32_t hands = at(cartridge::cells::kHandItems, kMember);
                        return std::vector<CellBits>{
                            {named, 0xFF, battle::kNoRage},
                            {named + 1, 0xFF, 0},
                            {hands, 0xFF, graphic},
                            {hands + 1, 0xFF, graphic},
                            {at(cartridge::cells::kSpecialAttackAnimation, kMember), 0xFF,
                             static_cast<std::uint8_t>(monsterSpecialAnim(MonsterId::PUGS))},
                            {at(cartridge::cells::kStatus34 + 1, kMember), kRageBit, kRageBit}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        const ItemId graphic = getMonsterProperties(MonsterId::PUGS).attackGraphic;
                        EXPECT_EQ(s.at(kMember).fightsAs, MonsterId::PUGS);
                        EXPECT_EQ(s.at(kMember).weaponHand.item, graphic);
                        EXPECT_EQ(s.at(kMember).shieldHand.item, graphic);
                        EXPECT_EQ(s.at(kMember).specialAttackAnimation, monsterSpecialAnim(MonsterId::PUGS));
                        EXPECT_EQ(s.lastRager, kMember);
                        EXPECT_TRUE(s.at(kMember).status.has(StatusId::RAGE));
                    }});
    for (const bool own : {true, false}) {
        rows.push_back({.name = own ? "a rage named" : "a rage taken from the last rager",
                        .setUp = [own](trace::CommandCase& c, BattlerSlot) {
                            battle::BattleState& s = c.step.state;
                            const MonsterId rage{};
                            if (own) {
                                s.at(kMember).fightsAs = rage;
                            } else {
                                s.at(kMember).fightsAs.reset();
                                s.at(BattlerSlot::character(1)).fightsAs = rage;
                                s.lastRager = BattlerSlot::character(1);
                            }
                            command(c, Id::RAGE, getMonsterRage(rage).attacks[0], BattlerSet{});
                        },
                        .lines = [](const trace::CommandCase&) { return std::vector<std::string>{}; },
                        .cells = [](const trace::CommandCase&) {
                            return std::vector<CellBits>{{at(cartridge::cells::kNamedMonster, kMember), 0xFF, 0},
                                                         {at(cartridge::cells::kStatus34 + 1, kMember), kRageBit, kRageBit}};
                        },
                        .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                            EXPECT_EQ(s.at(kMember).fightsAs, MonsterId{});
                            EXPECT_TRUE(s.at(kMember).status.has(StatusId::RAGE));
                        }});
    }
    // Sketch (Cmd_0d :3299-3328): the plain hit with special effect $55, shown as Sketch.
    rows.push_back({.name = "Sketch",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::SKETCH, static_cast<AttackId>(0), BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{"animation 13"}; },
                    .cells = noCells,
                    .port = noPort});
    // Control (Cmd_0e :4099-4115): the plain hit with special effect $53, shown as Control; a party member
    // holding a monster resets its pose and has the monster make the attack (:4100-4106).
    rows.push_back({.name = "Control",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::CONTROL, static_cast<AttackId>(0), BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{"animation 14"}; },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "a monster held by Control",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        battle::BattleState& s = c.step.state;
                        battle::Battler& member = s.at(kMember);
                        member.status.set(StatusId::CHANT);
                        member.controlling = m;
                        member.triggers.usesControlMenu = true;
                        s.at(m).controlledBy = kMember;
                        battle::controlMenu(s, kMember, m);
                        command(c, Id::CONTROL, AttackId::FIRE, BattlerSet::of(BattlerSlot::character(1)));
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{std::string{"pose reset 0"}, animation(Id::MAGIC, raw(AttackId::FIRE))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // The command $1E (Cmd_1e :4136-4143): Lore's path, then the roulette's cursor (animation $21).
    rows.push_back({.name = "the command $1E",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        command(c, battle::kRouletteCommand, AttackId::ROULETTE, BattlerSet{});
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector<std::string>{name(0, raw(AttackId::ROULETTE)), animation(Id::LORE, raw(AttackId::ROULETTE)),
                                                        "animation 33"};
                    },
                    .cells = noCells,
                    .port = noPort});
    // A monster's spell (GetCmdForAI :5006-5032): Magic's body, named and shown as for a party member.
    rows.push_back({.name = "a monster's Magic",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        c.step.state.at(m).mp = 999;
                        c.actor = m;
                        c.command = battle::CommandAction{.command = Id::MAGIC, .attack = AttackId::FIRE, .targets = BattlerSet::of(kMember)};
                        c.command.mpCost = battle::commandMpCost(c.step.state, c.actor, c.command);
                    },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, raw(AttackId::FIRE)), animation(Id::MAGIC, raw(AttackId::FIRE))};
                    },
                    .cells = noCells,
                    .port = noPort});
    // An Imp may use the commands whose properties carry the Imp flag; the body is the same.
    rows.push_back({.name = "an Imp actor",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        const auto imp = std::find_if(trace::kCommandsWithAnAttackOfTheirOwn.begin(), trace::kCommandsWithAnAttackOfTheirOwn.end(),
                                                      [](Id id) {
                                                          return id != battle::kRouletteCommand &&
                                                                 battleCommandProperties(id).flags.has(BattleCommandFlags::IMP);
                                                      });
                        ASSERT_NE(imp, trace::kCommandsWithAnAttackOfTheirOwn.end());
                        c.step.state.at(kMember).status.set(StatusId::IMP);
                        c.step.state.at(kMember).itemInHand = ItemId::POTION;
                        command(c, *imp, *imp == Id::ITEM ? static_cast<AttackId>(ItemId::POTION) : AttackId::FIRE, BattlerSet::of(m));
                    },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{}; },
                    .cells = noCells,
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) { EXPECT_TRUE(s.at(kMember).status.has(StatusId::IMP)); }});
    return rows;
}

// --- the plain hit and the self commands ---------------------------------------------------------

constexpr BattlerSlot kAlly = BattlerSlot::character(1);

// The member's Fight at the monster with the desperation attack's conditions met (Cmd_00 :3399-3413): Terra,
// late enough in the battle, Near Fatal with none of its bars; the attack used or not, and the draw's low
// four bits clear or not (:3414-3416).
void desperateFight(trace::CommandCase& c, BattlerSlot m, bool used, bool lowBitsClear) {
    battle::BattleState& s = c.step.state;
    battle::Battler& member = s.at(kMember);
    member.actor = CharacterPropId::TERRA;
    member.status.set(StatusId::NEAR_FATAL);
    for (const StatusId bar : {StatusId::IMAGE, StatusId::CONFUSE, StatusId::ZOMBIE, StatusId::INVISIBLE}) {
        member.status.clear(bar);
    }
    s.turnCounter = battle::kTimeUpdatesBeforeDesperation;
    if (used) {
        s.desperationUsed.add(kMember);
    } else {
        s.desperationUsed.remove(kMember);
    }
    aimTheDraw(s, [lowBitsClear](std::uint8_t draw) { return ((draw & 0x0F) == 0) == lowBitsClear; });
    command(c, Id::FIGHT, static_cast<AttackId>(0), BattlerSet::of(m));
}

// Umaro's Fight at the monster, a Rage Ring and a Blizzard Orb worn, the random numbers' position set so
// that he takes `wanted` (the port picks it; both sides must then show it).
void umaroFight(trace::CommandCase& c, BattlerSlot m, trace::UmaroAttackTaken wanted) {
    battle::BattleState& s = c.step.state;
    battle::Battler& umaro = s.at(kMember);
    umaro.actor = CharacterPropId::UMARO;
    umaro.relics = {ItemId::RAGE_RING, ItemId::BLIZZARD_ORB};
    s.desperationUsed.add(kMember);
    command(c, Id::FIGHT, static_cast<AttackId>(0), BattlerSet::of(m));
    for (int position = 0; position < 256; ++position) {
        s.rng = battle::BattleRng{static_cast<std::uint8_t>(position)};
        if (trace::umaroAttackTaken(trace::portCommand(c).script) == wanted) {
            return;
        }
    }
    ADD_FAILURE() << "no position has Umaro take the attack";
}

// The plain hit's body and the self commands' (CmdTbl, battle/battle_main.asm:4157-4209), and the monsters'
// commands among them, each read against the listing.
std::vector<CommandRow> plainHitAndSelfRows() {
    std::vector<CommandRow> rows;
    const auto plainAt = [](Id id) {
        return [id](trace::CommandCase& c, BattlerSlot m) { command(c, id, static_cast<AttackId>(0), BattlerSet::of(m)); };
    };
    const auto shownAs = [](int command) {
        return [command](const trace::CommandCase&) { return std::vector<std::string>{"animation " + std::to_string(command)}; };
    };
    // Fight (Cmd_00 :3398-3431, falling through to FightAttack :3445-3459): the plain hit, shown as Fight.
    rows.push_back({.name = "Fight", .setUp = plainAt(Id::FIGHT), .lines = shownAs(0x00), .cells = noCells, .port = noPort});
    // The desperation attack (:3420-3431, DesperationAttack :3591-3594): Terra's, $F0, cast as Magic under its
    // own name; her bit set in $3F2F (:3417-3418).
    rows.push_back({.name = "a desperation attack",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { desperateFight(c, m, false, true); },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, raw(AttackId::RIOT_BLADE)), animation(Id::MAGIC, raw(AttackId::RIOT_BLADE))};
                    },
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{cartridge::cells::kDesperationUsed, 0x01, 0x01}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_TRUE(s.desperationUsed.has(kMember));
                    }});
    // A draw whose low four bits are not clear (:3414-3416): the plain hit, the attack still unused.
    rows.push_back({.name = "a desperation attack's draw lost",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { desperateFight(c, m, false, false); },
                    .lines = shownAs(0x00),
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{cartridge::cells::kDesperationUsed, 0x01, 0x00}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_FALSE(s.desperationUsed.has(kMember));
                    }});
    // The attack already used (:3417-3419): the plain hit.
    rows.push_back({.name = "a desperation attack already used",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { desperateFight(c, m, true, true); },
                    .lines = shownAs(0x00),
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{cartridge::cells::kDesperationUsed, 0x01, 0x01}};
                    },
                    .port = noPort});
    // Umaro's four attacks (UmaroAttackTbl :3493-3497): the plain hit; the tackle, shown as $23 by him; Storm,
    // $54 cast as Magic (UmaroAttack_01 :3581-3585); the throw, shown as $24 and made by the ally thrown, the
    // one asleep, whose Sleep is set to clear (UmaroAttack_00 :3518-3575) and is gone once the attack has
    // applied its statuses.
    rows.push_back({.name = "Umaro's plain hit",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { umaroFight(c, m, trace::UmaroAttackTaken::Fight); },
                    .lines = shownAs(0x00),
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "Umaro's tackle",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { umaroFight(c, m, trace::UmaroAttackTaken::Tackle); },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{"animation 35 0 | attacker 0"}; },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "Umaro's Storm",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { umaroFight(c, m, trace::UmaroAttackTaken::Storm); },
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(0, raw(AttackId::STORM)), animation(Id::MAGIC, raw(AttackId::STORM))};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "Umaro's throw",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) {
                        for (int position = 0; position < battle::kPartySlots; ++position) {
                            c.step.state.at(BattlerSlot::character(position)).status.clear(StatusId::SLEEP);
                        }
                        c.step.state.at(kAlly).status.set(StatusId::SLEEP);
                        umaroFight(c, m, trace::UmaroAttackTaken::Throw);
                    },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{"animation 36 0 | attacker 1"}; },
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kStatus12 + 1, kAlly), 0x80, 0x00}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_FALSE(s.at(kAlly).status.has(StatusId::SLEEP));
                    }});
    // Capture (Cmd_06 :3438-3459): the plain hit, shown as Capture.
    rows.push_back({.name = "Capture", .setUp = plainAt(Id::CAPTURE), .lines = shownAs(0x06), .cells = noCells, .port = noPort});
    // Steal (Cmd_05 :3360-3365), GP Rain (Cmd_18 :4011-4024), Possess (Cmd_1c :3847-3854) and Leap (Cmd_11
    // :4121-4130): an attack with the command's special effect, shown as the command.
    rows.push_back({.name = "Steal", .setUp = plainAt(Id::STEAL), .lines = shownAs(0x05), .cells = noCells, .port = noPort});
    rows.push_back({.name = "GP Rain", .setUp = plainAt(Id::GP_RAIN), .lines = shownAs(0x18), .cells = noCells, .port = noPort});
    rows.push_back({.name = "Possess", .setUp = plainAt(Id::POSSESS), .lines = shownAs(0x1C), .cells = noCells, .port = noPort});
    rows.push_back({.name = "Leap", .setUp = plainAt(Id::LEAP), .lines = shownAs(0x11), .cells = noCells, .port = noPort});
    // Morph (Cmd_03 :4046-4058): an attack on the user setting Morph, status 4 bit 3 ($11AD), set once the
    // attack has applied its statuses.
    rows.push_back({.name = "Morph",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        c.step.state.at(kMember).status.clear(StatusId::MORPH);
                        command(c, Id::MORPH, static_cast<AttackId>(0), BattlerSet{});
                    },
                    .lines = shownAs(0x03),
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kStatus34 + 1, kMember), 0x08, 0x08}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_TRUE(s.at(kMember).status.has(StatusId::MORPH));
                    }});
    // Revert while morphed (Cmd_04 :4030-4033): Morph's body lifting the status ($11A4 bit 2).
    rows.push_back({.name = "Revert while morphed",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        battle::BattleState& s = c.step.state;
                        s.at(kMember).status.set(StatusId::MORPH);
                        s.morphedBattler = kMember;
                        command(c, Id::REVERT, static_cast<AttackId>(0), BattlerSet{});
                    },
                    .lines = shownAs(0x04),
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kStatus34 + 1, kMember), 0x08, 0x00}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_FALSE(s.at(kMember).status.has(StatusId::MORPH));
                    }});
    // Revert with no Morph (_c2192e :4035-4040): battle script command $0E for the user alone, its pose reset.
    rows.push_back({.name = "Revert with no Morph",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        c.step.state.at(kMember).status.clear(StatusId::MORPH);
                        command(c, Id::REVERT, static_cast<AttackId>(0), BattlerSet{});
                    },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{"pose reset 0"}; },
                    .cells = noCells,
                    .port = noPort});
    // Row (Cmd_14 :4064-4070): the row bit, $3AA1 bit 5, turned over; shown as Row.
    rows.push_back({.name = "Row",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        c.step.state.at(kMember).backRow = false;
                        command(c, Id::ROW, static_cast<AttackId>(0), BattlerSet{});
                    },
                    .lines = shownAs(0x14),
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kStance, kMember), 0x20, 0x20}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) { EXPECT_TRUE(s.at(kMember).backRow); }});
    // Runic (Cmd_0b :4076-4082): $3E4C bit 2 set; shown as Runic.
    rows.push_back({.name = "Runic",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        c.step.state.at(kMember).triggers.runic = false;
                        command(c, Id::RUNIC, static_cast<AttackId>(0), BattlerSet{});
                    },
                    .lines = shownAs(0x0B),
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kTriggers, kMember), cartridge::cells::kRunicBit,
                                                      cartridge::cells::kRunicBit}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) {
                        EXPECT_TRUE(s.at(kMember).triggers.runic);
                    }});
    // Def (Cmd_15 :4088-4093): $3AA1 bit 1 set; shown as Def.
    rows.push_back({.name = "Def",
                    .setUp = [](trace::CommandCase& c, BattlerSlot) {
                        c.step.state.at(kMember).defending = false;
                        command(c, Id::DEF, static_cast<AttackId>(0), BattlerSet{});
                    },
                    .lines = shownAs(0x15),
                    .cells = [](const trace::CommandCase&) {
                        return std::vector<CellBits>{{at(cartridge::cells::kStance, kMember), 0x02, 0x02}};
                    },
                    .port = [](const battle::BattleState& s, const trace::CommandCase&) { EXPECT_TRUE(s.at(kMember).defending); }});
    // Mimic's body (CmdNoEffect :3292-3293) does nothing.
    rows.push_back({.name = "Mimic",
                    .setUp = [](trace::CommandCase& c, BattlerSlot m) { command(c, Id::MIMIC, static_cast<AttackId>(0), BattlerSet::of(m)); },
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{}; },
                    .cells = noCells,
                    .port = noPort});
    // A monster's commands: the plain hit its script names as Battle ($EE, GetCmdForAI :5006-5032), and
    // Steal, Capture, GP Rain and Jump, which scripts name outright with attack 0 (AICmd_f4 :4413-4416). A
    // monster's GP Rain is named by its command (kind 5, $3412 = 5, :4018-4021).
    const auto monsterMakes = [](Id id, AttackId attack) {
        return [id, attack](trace::CommandCase& c, BattlerSlot m) {
            c.actor = m;
            c.command = battle::CommandAction{.command = id, .attack = attack, .targets = BattlerSet::of(kMember)};
            c.command.mpCost = battle::commandMpCost(c.step.state, c.actor, c.command);
        };
    };
    rows.push_back({.name = "a monster's Fight", .setUp = monsterMakes(Id::FIGHT, AttackId::BATTLE), .lines = shownAs(0x00),
                    .cells = noCells, .port = noPort});
    rows.push_back({.name = "a monster's Steal", .setUp = monsterMakes(Id::STEAL, static_cast<AttackId>(0)), .lines = shownAs(0x05),
                    .cells = noCells, .port = noPort});
    rows.push_back({.name = "a monster's Capture", .setUp = monsterMakes(Id::CAPTURE, static_cast<AttackId>(0)), .lines = shownAs(0x06),
                    .cells = noCells, .port = noPort});
    rows.push_back({.name = "a monster's GP Rain",
                    .setUp = monsterMakes(Id::GP_RAIN, static_cast<AttackId>(0)),
                    .lines = [](const trace::CommandCase&) {
                        return std::vector{name(5, static_cast<int>(Id::GP_RAIN)), std::string{"animation 24"}};
                    },
                    .cells = noCells,
                    .port = noPort});
    rows.push_back({.name = "a monster's Jump", .setUp = monsterMakes(Id::JUMP, static_cast<AttackId>(0)),
                    .lines = [](const trace::CommandCase&) { return std::vector<std::string>{}; }, .cells = noCells, .port = noPort});
    return rows;
}

// Each row's command run by its body on both sides: the script lines, the cells and the state the listing
// gives, and the two sides the same throughout (checkCommand()).
void runRows(DamageOracle& oracle, const trace::LoopStep& step, const std::vector<CommandRow>& rows,
             const TextCorpus& text) {
    for (const CommandRow& row : rows) {
        SCOPED_TRACE(row.name);
        trace::CommandCase c{.step = step};
        row.setUp(c, *firstMonster(c.step.state));
        const DamageOracle::CommandRun guest = oracle.command(c);
        const trace::PortCommand port = trace::portCommand(c);
        const std::vector<std::string> wanted = row.lines(c);
        expectLines(trace::scriptShown(guest.script, text), wanted, "the cartridge");
        expectLines(trace::scriptShown(port.script, text), wanted, "the port");
        for (const CellBits& cell : row.cells(c)) {
            EXPECT_EQ(guest.cells.after[cell.at - cartridge::cells::kWorkRam] & cell.mask, cell.value)
                << "cartridge's " << std::hex << cell.at;
        }
        row.port(port.state, c);
        EXPECT_EQ(oracle.checkCommand(c), "");
    }
}

TEST_F(CommandsOracleTest, EachBodyRunsAsTheListingSays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        runRows(oracle, base(oracle), commandRows(), content().text);
    });
}

TEST_F(CommandsOracleTest, ThePlainHitAndTheSelfCommandsRunAsTheListingSays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        runRows(oracle, base(oracle), plainHitAndSelfRows(), content().text);
    });
}

// The Row body turns the member's row bit over ($3AA1 bit 5) and the port's back row with it, and leaves the row byte
// the graphics program keeps in the member's party block ($2EC5): the Row command's animation toggles that byte as its
// script plays (CmdAnim_14 btlgfx_main.asm:27184-27197), which no routine check runs. The check holds the byte to what
// the body found.
TEST_F(CommandsOracleTest, TheRowsBodyLeavesTheGraphicsProgramsRowByte) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::uint8_t kRowBit = 0x20;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::CommandCase c{.step = base(oracle)};
        c.step.state.at(kMember).backRow = false;
        command(c, Id::ROW, static_cast<AttackId>(0), BattlerSet{});
        const DamageOracle::CommandRun guest = oracle.command(c);
        const trace::PortCommand port = trace::portCommand(c);
        const std::uint32_t rowByte = cartridge::cells::kPartyBlock + cartridge::cells::kPartyBlockRow - cartridge::cells::kWorkRam;
        const std::uint32_t stance = at(cartridge::cells::kStance, kMember) - cartridge::cells::kWorkRam;
        EXPECT_EQ(guest.cells.before[rowByte], 0);
        EXPECT_EQ(guest.cells.after[rowByte], guest.cells.before[rowByte]);
        EXPECT_EQ(guest.cells.before[stance] & kRowBit, 0);
        EXPECT_EQ(guest.cells.after[stance] & kRowBit, kRowBit);
        EXPECT_TRUE(port.state.at(kMember).backRow);
        EXPECT_EQ(oracle.checkCommand(c), "");
    });
}

// The write-set gate sees a body's writes: a Magic writes the caster's MP, and every cell a drawn body writes
// is one the comparison covers or lists; every cell it reads that the laying did not write is one the step
// holds.
TEST_F(CommandsOracleTest, EveryCellABodyWritesIsCovered) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::CommandCase c{.step = base(oracle)};
        battle::SpellListEntry& spell = firstMagicEntry(c.step.state);
        spell.mpCost = 7;
        c.step.state.at(kMember).mp = 99;
        command(c, Id::MAGIC, spell.spell, BattlerSet::of(*firstMonster(c.step.state)));
        const DamageOracle::CommandRun guest = oracle.command(c);
        EXPECT_TRUE(guest.cells.writes.contains(at(cartridge::cells::kMp, kMember)));
        const trace::PortCommand port = trace::portCommand(c);
        EXPECT_EQ(oracle.uncoveredWrites(port.state, guest.cells.writes, &guest.cells.after), "");
        EXPECT_EQ(oracle.carriedReads(c.step.state, guest.cells.reads, &guest.cells.before,
                                      DamageOracle::CarriedFrom::AStep),
                  "");
    });
}

TEST_F(CommandsOracleTest, DrawnCommandsRunAsThePortRunsThem) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        std::map<std::string_view, int> counts;
        int agreed = 0;
        for (int i = 0; i < kSweepDraws; ++i) {
            const trace::CommandCase c = trace::drawCommandCase(rng, content().text, content().monsterSprites,
                                                                *content().noDanceBackground, oracle.cartridge(),
                                                                trace::kCommandsWithABody);
            const std::string differences = oracle.checkCommand(c);
            if (differences.empty()) {
                ++agreed;
                for (const std::string_view row : trace::commandReached(c)) {
                    ++counts[row];
                }
            } else {
                ADD_FAILURE() << "draw " << i << ": " << trace::describe(c) << "\n" << differences;
            }
        }
        EXPECT_EQ(agreed, kSweepDraws);
        // A row no unaimed draw reached is drawn for, and the case the aim reaches it with checked and counted.
        for (const std::string_view row : trace::commandReachRows()) {
            if (counts[row] > 0) {
                continue;
            }
            const trace::AimedCommandCase drawn = trace::drawAimedCommandCase(
                rng, content().text, content().monsterSprites, *content().noDanceBackground,
                oracle.cartridge(), trace::kCommandsWithABody, row);
            if (!drawn.reached) {
                ADD_FAILURE() << "no case of " << trace::kAimTries << " aimed at " << row << " reached it";
                continue;
            }
            const std::string differences = oracle.checkCommand(drawn.c);
            if (differences.empty()) {
                ++counts[row];
            } else {
                ADD_FAILURE() << "aimed at " << row << ": " << trace::describe(drawn.c) << "\n" << differences;
            }
        }
        for (const std::string_view row : trace::commandReachRows()) {
            EXPECT_GT(counts[row], 0) << row;
        }
    });
}

}  // namespace
}  // namespace ostinato::test
