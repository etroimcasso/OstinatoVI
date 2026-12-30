// A battle's start on the oracle (docs/contracts/battle_core.md § A battle's start): the battle
// program's entry is where the US cartridges hold it and an image without it is refused; the program is
// called whole, as the field calls it, from the first fight in Narshe as first-fight.inputs leaves the
// machine and from that fight's scenario written into a machine fresh from its reset code, and in both
// it opens, reaches the loop's first frame wait and returns; and a start scenario written reads back
// the same.
//
// Every test here asks the cartridge on the engine's machine, so a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h) skips them all.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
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
#include "battle/action_queue.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/past_the_records.h"
#include "battle/record_index.h"
#include "data/battle_tables.h"
#include "data/char_ai.h"
#include "data/formations.h"
#include "data/rng_table.h"
#include "game/character_record.h"
#include "machine/machine_state.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "ostinato/song_id.h"
#include "oracle/damage_oracle.h"
#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "ostinato/game_version.h"
#include "scenarios/battle/start_draw.h"
#include "retropp/guest_escape.h"
#include "retropp/memory_region.h"
#include "retropp/snes.h"
#include "retropp/vm.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

namespace fs = std::filesystem;
namespace cells = cartridge::cells;
using trace::DamageOracle;
using trace::StartResult;

// The battle program's entry, as the field's jump to it lands (battle/battle_main.asm:39-40).
constexpr std::uint32_t kBattleEntry = 0xC20000;
// How far past first-fight.inputs's last line a run looks for its battle.
constexpr std::uint64_t kRunOutFrames = 600;
// The formations, and a scripted setup's reach byte that leaves monster slot 0 out.
constexpr int kFormationCount = 576;
constexpr std::uint8_t kSlotZeroOutOfReach = 0xFE;
// Places in a StartResult's cells: the play clock's frames, the monsters standing, and the monsters
// the AI leaves in reach.
constexpr std::size_t kPlayClockFramesCell = 0x021E;
constexpr std::size_t kMonstersStandingCell = 0x2F2F;
constexpr std::size_t kMonsterReachCell = 0x2F46;
// Cells for the gates: one the comparison holds whole (the party slot 0's field flags, $3AA0), one
// no field determines and no row of the cells not compared lists (one of the field program's own,
// $0600), and one the comparison leaves out (which way the battlers face, $2F50).
constexpr std::uint32_t kWorkRam = 0x7E0000;
constexpr std::uint32_t kHeldCell = kWorkRam + 0x3AA0;
constexpr std::uint32_t kUncoveredCell = kWorkRam + 0x0600;
constexpr std::uint32_t kLeftOutCell = kWorkRam + 0x2F50;
// The byte after the last inventory slot's quantity, which the start reads sixteen bits wide.
constexpr std::uint32_t kQuantityHighByte = kWorkRam + 0x1A69;
// The play clock's frames run 1 to 60.
constexpr int kPlayClockFramesMost = 60;
// The battle types as $201F holds them (ChooseBattleType :7575-7577) and the formation's possible
// types (FormationAux::possibleBattleTypes()).
constexpr std::uint8_t kFrontAttack = 0;
constexpr std::uint8_t kBackAttack = 1;
constexpr std::uint8_t kPincerAttack = 2;
constexpr std::uint8_t kOnlyAFrontAttack = 0x10;
// $B1 bit 5, a back attack for the battle (InitBattleType_01 :7664-7665).
constexpr std::uint8_t kBackAttackBit = 0x20;
// The opening's battle messages (InitBattle :6138-6161), each an interrupting action of command $25
// with the message as its attack (CreateImmediateAction :12881-12894).
constexpr std::uint8_t kBattleMessageCommand = 0x25;
constexpr std::uint8_t kPreemptiveMessage = 0x22;
constexpr std::uint8_t kBackAttackMessage = 0x23;
constexpr std::uint8_t kPincerMessage = 0x25;
constexpr std::uint8_t kNoSlot = 0xFF;
// A record's offset where the start found none for a party slot; a record is $25 bytes.
constexpr std::uint16_t kNoRecordOffset = 0xFFFF;
constexpr std::uint16_t kRecordBytes = 0x25;
// The colosseum's last formation.
constexpr FormationId kColosseumFormation = FormationId::PUGS;
// How many drawn starts the sweep checks: as many as twenty seconds hold on the machine they were
// measured on (1,300 in 20.0 s), and never fewer than 100.
constexpr int kDrawnStarts = 1300;

class BattleStartOracleTest : public ::testing::Test {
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
        delete firstFight_;
        firstFight_ = nullptr;
    }

    static std::span<const std::uint8_t> image() { return assets::stripCopierHeader(*image_); }

    // The machine on the tick before the first fight in Narshe's battle program is entered, played from
    // power-on by first-fight.inputs.
    static const std::vector<std::uint8_t>& firstFight() {
        if (firstFight_ == nullptr) {
            std::ifstream inputs{fs::path{OSTINATO_DAMAGE_TRACE_RECORDINGS} / "../../../tools/damage-trace/inputs/first-fight.inputs"};
            if (!inputs) {
                throw std::runtime_error("first-fight.inputs could not be read");
            }
            const std::vector<trace::InputStep> script = trace::readInputScript(inputs);
            const std::uint64_t lastFrame = script.back().frame + kRunOutFrames;
            firstFight_ = new std::vector<std::uint8_t>{};
            trace::runOnLoop([&] {
                retropp::Vm::SNES machine{retropp::VmConfig{}};
                machine.hostRom(image());
                bool entered = false;
                machine.registerEscapes(retropp::escapes(retropp::GuestEscape{
                    .key = "battle entry", .at = kBattleEntry, .handler = [&](retropp::Vm&, std::uint32_t) { entered = true; }}));
                machine.run(retropp::Vm::Advance::OnTick);
                std::vector<std::uint8_t> kept;
                for (std::uint64_t frame = 0; !entered && frame <= lastFrame; ++frame) {
                    machine.buttons(retropp::snes::Ports{.one = trace::buttonsAt(script, frame), .two = std::nullopt});
                    machine.advanceTick();
                    if (!entered) {
                        kept = machine.state();
                    }
                }
                machine.stop();
                if (!entered) {
                    throw std::runtime_error("first-fight.inputs reached no battle");
                }
                *firstFight_ = std::move(kept);
            });
        }
        return *firstFight_;
    }

    static const assets::IngestedContent& content() { return *content_; }

    // The first fight's start, read off the machine as the field leaves it the tick before.
    static trace::StartScenario firstFightScenario() {
        const std::vector<std::uint8_t>& state = firstFight();
        trace::StartScenario scenario;
        trace::runOnLoop([&] {
            DamageOracle oracle{image()};
            oracle.start();
            if (!oracle.machine().restore(state)) {
                throw std::runtime_error("the first fight's state did not restore");
            }
            scenario = oracle.readStartScenario();
        });
        return scenario;
    }

    // An oracle fresh from the cartridge's reset code, with the text and sprites a start check reads.
    static void ready(DamageOracle& oracle) {
        oracle.start();
        oracle.useText(content().text);
        oracle.useMonsterSprites(content().monsterSprites);
    }

    // The first play clock frames, 1 to 60, whose start the port makes what `wanted` asks for.
    static std::optional<std::uint8_t> framesWhere(trace::StartScenario scenario,
                                                   const std::function<bool(const battle::BattleState&)>& wanted) {
        for (int frames = 1; frames <= kPlayClockFramesMost; ++frames) {
            scenario.start.playTimeFrames = static_cast<std::uint8_t>(frames);
            if (wanted(trace::portStart(scenario, content().text, content().monsterSprites))) {
                return static_cast<std::uint8_t>(frames);
            }
        }
        return std::nullopt;
    }

    // The cartridge's start over `scenario`, checked whole against the port's.
    static trace::StartCheck checked(const trace::StartScenario& scenario) {
        std::optional<trace::StartCheck> check;
        trace::runOnLoop([&] {
            DamageOracle oracle{image()};
            ready(oracle);
            check = oracle.checkStart(scenario);
        });
        return std::move(*check);
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
    static std::vector<std::uint8_t>* firstFight_;
};

std::vector<std::uint8_t>* BattleStartOracleTest::image_ = nullptr;
assets::IngestedContent* BattleStartOracleTest::content_ = nullptr;
std::vector<std::uint8_t>* BattleStartOracleTest::firstFight_ = nullptr;

// The battle program's entry for the field and BattleMain are where the US cartridges hold them, and
// an image without either is refused.
TEST_F(BattleStartOracleTest, TheBattleProgramsEntryIsWhereTheCartridgeHoldsIt) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::span<const std::uint8_t> cartridge = image();
    EXPECT_EQ(cartridge[0x020000], 0x4C);  // Battle_ext: jmp BattleMain
    EXPECT_EQ(cartridge[0x020001], 0x0C);
    EXPECT_EQ(cartridge[0x020002], 0x00);
    EXPECT_EQ(cartridge[0x02000C], 0x08);  // BattleMain: php; sep #$30
    EXPECT_EQ(cartridge[0x02000D], 0xE2);
    EXPECT_EQ(cartridge[0x02000E], 0x30);
    for (const std::size_t at : {std::size_t{0x020001}, std::size_t{0x02000D}}) {
        std::vector<std::uint8_t> other{cartridge.begin(), cartridge.end()};
        other[at] ^= 0xFF;
        trace::runOnLoop([&] {
            try {
                DamageOracle oracle{other};
                ADD_FAILURE() << "an image without the battle program's entry was taken";
            } catch (const std::runtime_error& refused) {
                const std::string why = refused.what();
                EXPECT_NE(why.find(at == 0x020001 ? "Battle_ext" : "BattleMain"), std::string::npos) << why;
            }
        });
    }
}

// The first fight's start, from the machine as the field left it: the battle opens (graphics command
// $00), reaches the loop's first frame wait ($01), and, ended there, closes ($09) and returns.
TEST_F(BattleStartOracleTest, TheFirstFightReachesTheLoopAndReturns) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        oracle.useMonsterSprites(content().monsterSprites);
        ASSERT_TRUE(oracle.machine().restore(state));
        const StartResult result = oracle.battleStartAsItStands();
        EXPECT_TRUE(result.reachedTheLoop);
        EXPECT_TRUE(result.returned);
        ASSERT_GE(result.calls.size(), 3u);
        EXPECT_EQ(result.calls[0].command, 0x00);
        EXPECT_EQ(result.calls[1].command, 0x01);
        EXPECT_EQ(result.calls.back().command, 0x09);
    });
}

// The battle runs on the field's stack, below the frame the field's call of it lays (field/reset.asm:127,
// field/battle.asm:71-80). From BattleMain's own status at $15F6 to the top of the field's stack: BattleMain's
// `php` (battle/battle_main.asm:56); the return of ExecBattle's `jsl Battle_ext` at $C0:C15E; ExecBattle's
// direct page, data bank and status (:77-79), the field's direct page and data bank zero (field/reset.asm:19-24);
// and the return of FieldMain's `jsr ExecBattle` at $C0:0113. Both statuses are the one PushCharFlags returns
// with, $27 (field/obj.asm:3664-3668), with the zero and negative bits ExecBattle's load of the party's z-level
// sets (field/battle.asm:75): $27 at 0, $25 from 1 to 127, $A5 from 128.
TEST_F(BattleStartOracleTest, TheBattleRunsBelowTheFieldsFrame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::size_t kFrameFirstCell = 0x15F6;
    constexpr std::uint32_t kPartyZLevel = kWorkRam + 0x00B2;
    struct ZLevel {
        std::uint8_t level;
        std::uint8_t status;
    };
    const trace::StartScenario scenario = firstFightScenario();
    for (const ZLevel z : {ZLevel{.level = 0, .status = 0x27}, ZLevel{.level = 2, .status = 0x25},
                           ZLevel{.level = 128, .status = 0xA5}}) {
        trace::runOnLoop([&] {
            DamageOracle oracle{image()};
            ready(oracle);
            oracle.writeStartScenario(scenario);
            const std::array<std::uint8_t, 1> level{z.level};
            oracle.machine().write(retropp::MemoryRegion{.at = kPartyZLevel, .size = 1}, level);
            const StartResult result = oracle.battleStartAsItStands();
            ASSERT_TRUE(result.reachedTheLoop);
            const std::array<std::uint8_t, 10> frame{z.status, 0x61, 0xC1, 0xC0, 0x00, 0x00, 0x00, z.status, 0x15, 0x01};
            for (std::size_t i = 0; i < frame.size(); ++i) {
                EXPECT_EQ(result.cells[kFrameFirstCell + i], frame[i])
                    << "z-level " << int{z.level} << ", $" << std::hex << kFrameFirstCell + i;
            }
        });
    }
}

// The first fight's scenario, read off the machine as the field left it, written into another
// machine and read back: the same scenario.
TEST_F(BattleStartOracleTest, AStartScenarioWrittenReadsBackTheSame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        ASSERT_TRUE(oracle.machine().restore(state));
        const trace::StartScenario read = oracle.readStartScenario();
        EXPECT_EQ(read.start.formation.raw, FormationRef::of(FormationId::GUARD_X2).raw);

        DamageOracle fresh{image()};
        fresh.start();
        fresh.writeStartScenario(read);
        EXPECT_EQ(trace::differences(read, fresh.readStartScenario()), "");
    });
}

// The first fight's scenario written into a machine fresh from its reset code, with nothing else of
// the game run: the battle program opens, reaches the loop's first frame wait and returns.
TEST_F(BattleStartOracleTest, AWrittenScenarioReachesTheLoopAndReturns) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        ASSERT_TRUE(oracle.machine().restore(state));
        const trace::StartScenario scenario = oracle.readStartScenario();

        DamageOracle fresh{image()};
        fresh.start();
        fresh.useMonsterSprites(content().monsterSprites);
        const StartResult result = fresh.battleStart(scenario);
        EXPECT_TRUE(result.reachedTheLoop);
        EXPECT_TRUE(result.returned);
        ASSERT_GE(result.calls.size(), 2u);
        EXPECT_EQ(result.calls[0].command, 0x00);
        EXPECT_EQ(result.calls[1].command, 0x01);
    });
}

// The first fight's start, from the machine as the field left it, against the port's start over the
// same scenario: every cell a BattleState field determines the same, the opening's monsters standing
// and the play clock's frames among them, and nothing read beyond the battle's cells that is not
// listed.
TEST_F(BattleStartOracleTest, TheFirstFightsStartIsThePorts) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        oracle.useMonsterSprites(content().monsterSprites);
        ASSERT_TRUE(oracle.machine().restore(state));
        const trace::StartScenario scenario = oracle.readStartScenario();
        const StartResult result = oracle.battleStartAsItStands();
        ASSERT_TRUE(result.reachedTheLoop);
        const battle::BattleState port = trace::portStart(scenario, content().text, content().monsterSprites);
        EXPECT_EQ(oracle.compareBattleState(port, result.cells), "");
        EXPECT_EQ(port.monstersStanding.monsters.bits, result.cells[kMonstersStandingCell]) << "the monsters standing";
        EXPECT_EQ(port.playClockFrames, result.cells[kPlayClockFramesCell]) << "the play clock's frames";
        for (const trace::UnwrittenRead& read : result.readsBeyondTheBattlesCells) {
            ADD_FAILURE() << "read beyond the battle's cells: " << std::hex << read.at;
        }
    });
}

// The same start from the first fight's scenario written into a machine fresh from its reset code:
// the port's start again.
TEST_F(BattleStartOracleTest, TheFirstFightsWrittenScenarioStartsAsThePortDoes) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        ASSERT_TRUE(oracle.machine().restore(state));
        const trace::StartScenario scenario = oracle.readStartScenario();

        DamageOracle fresh{image()};
        fresh.start();
        fresh.useMonsterSprites(content().monsterSprites);
        const StartResult result = fresh.battleStart(scenario);
        ASSERT_TRUE(result.reachedTheLoop);
        const battle::BattleState port = trace::portStart(scenario, content().text, content().monsterSprites);
        EXPECT_EQ(fresh.compareBattleState(port, result.cells), "");
    });
}

// The first fight's start reads, before anything writes them, only cells left as the machine has
// them; and the quantity's high byte it reads at $1A69 reaches nothing: written $00 and $FF, the
// cells at the loop's first frame wait are the same.
TEST_F(BattleStartOracleTest, TheFirstFightsStartReadsNothingItWasNotHanded) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        ASSERT_TRUE(oracle.machine().restore(state));
        const trace::StartScenario scenario = oracle.readStartScenario();

        std::optional<trace::BattleCells> first;
        for (const std::uint8_t quantityHighByte : {std::uint8_t{0x00}, std::uint8_t{0xFF}}) {
            DamageOracle fresh{image()};
            fresh.start();
            fresh.useMonsterSprites(content().monsterSprites);
            fresh.writeStartScenario(scenario);
            const std::array<std::uint8_t, 1> byte{quantityHighByte};
            fresh.machine().write(retropp::MemoryRegion{.at = kQuantityHighByte, .size = 1}, byte);
            const StartResult result = fresh.battleStartAsItStands();
            ASSERT_TRUE(result.reachedTheLoop);
            for (const trace::UnwrittenRead& read : result.unwrittenReads) {
                if (read.at != kQuantityHighByte) {
                    EXPECT_TRUE(trace::leftAsTheMachineHasIt(read.at)) << std::hex << read.at;
                }
            }
            if (first) {
                for (std::size_t cell = 0; cell < first->size(); ++cell) {
                    if (kWorkRam + cell != kQuantityHighByte) {
                        EXPECT_EQ((*first)[cell], result.cells[cell]) << "$7E:" << std::hex << cell;
                    }
                }
            } else {
                first = result.cells;
            }
        }
    });
}

// The two gates on the first fight's start, each on cells whose answer is known: the write-set gate
// names a cell neither compared nor listed and passes one the comparison holds; the carried-read gate
// names a read of a cell the comparison left out and passes a read of one it holds.
TEST_F(BattleStartOracleTest, TheGatesNameWhatTheComparisonDoesNotHold) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        oracle.useMonsterSprites(content().monsterSprites);
        ASSERT_TRUE(oracle.machine().restore(state));
        const trace::StartScenario scenario = oracle.readStartScenario();
        const StartResult result = oracle.battleStartAsItStands();
        ASSERT_TRUE(result.reachedTheLoop);
        ASSERT_TRUE(result.battleWrites.contains(kHeldCell));
        const battle::BattleState port = trace::portStart(scenario, content().text, content().monsterSprites);

        EXPECT_EQ(oracle.uncoveredWrites(port, {kHeldCell}), "");
        EXPECT_EQ(oracle.uncoveredWrites(port, {kUncoveredCell}),
                  "$7E:0600 written, bits FF not compared\n");
        // The fill's bits of $3205 are listed; its write is held whole between them.
        EXPECT_EQ(oracle.uncoveredWrites(port, {kWorkRam + 0x3205}), "");

        EXPECT_EQ(oracle.carriedReads(port, {trace::UnwrittenRead{.at = kHeldCell, .value = 0}}), "");
        EXPECT_EQ(oracle.carriedReads(port,
                                      {trace::UnwrittenRead{.at = kLeftOutCell, .value = 0xFF},
                                       trace::UnwrittenRead{.at = kLeftOutCell, .value = 0xFF}}),
                  "$7E:2F50 read after the comparison, FF, not compared\n");
    });
}

// The first fight's start, both gates whole: every cell the battle program writes up to the loop's
// first frame wait is compared or listed, and every listed cell the battle's end reads after it was
// written since.
TEST_F(BattleStartOracleTest, TheFirstFightsStartLeavesNoCellUncompared) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        oracle.useMonsterSprites(content().monsterSprites);
        ASSERT_TRUE(oracle.machine().restore(state));
        const trace::StartScenario scenario = oracle.readStartScenario();
        const StartResult result = oracle.battleStartAsItStands();
        ASSERT_TRUE(result.reachedTheLoop);
        const battle::BattleState port = trace::portStart(scenario, content().text, content().monsterSprites);
        EXPECT_EQ(oracle.uncoveredWrites(port, result.battleWrites), "");
        EXPECT_EQ(oracle.carriedReads(port, result.readsAfterThePoint), "");
    });
}

// A formation whose scripted setup keeps monster slot 0 out of reach (its validMonsterTargets $FE),
// started from the first fight's scenario: the opening lays the setup's byte into $2F46 and the port
// starts with that monster out of the AI's reach.
TEST_F(BattleStartOracleTest, AScriptedSetupKeepsItsMonstersOutOfReach) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::optional<FormationId> chosen;
    for (int id = 0; id < kFormationCount && !chosen; ++id) {
        const FormationAux& aux = getFormationAux(static_cast<FormationId>(id));
        if (aux.characterAiEnabled() &&
            charAiSetup(static_cast<CharAiId>(aux.characterAiIndex())).validMonsterTargets.bits == kSlotZeroOutOfReach) {
            chosen = static_cast<FormationId>(id);
        }
    }
    ASSERT_TRUE(chosen) << "no scripted setup keeps a monster out of reach";
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        oracle.useMonsterSprites(content().monsterSprites);
        ASSERT_TRUE(oracle.machine().restore(state));
        trace::StartScenario scenario = oracle.readStartScenario();
        scenario.start.formation = FormationRef::of(*chosen);
        // Each character the setup seats has a record, taken from one outside the party played.
        game::Party& party = scenario.cells.party;
        for (const CharAiSlot& cast : charAiSetup(static_cast<CharAiId>(getFormationAux(*chosen).characterAiIndex())).slots) {
            if (cast.isEmpty()) {
                continue;
            }
            const CharacterPropId actor = cast.character.characterProperties();
            if (std::any_of(party.characters.begin(), party.characters.end(),
                            [&](const game::CharacterRecord& record) { return record.actor == actor; })) {
                continue;
            }
            for (std::size_t record = game::kCharacterRecords; record-- > 0;) {
                if (party.membership[record].party != party.currentParty) {
                    party.characters[record].actor = actor;
                    break;
                }
            }
        }
        const StartResult result = oracle.battleStart(scenario);
        ASSERT_TRUE(result.reachedTheLoop);
        ASSERT_EQ(result.cells[kMonsterReachCell], kSlotZeroOutOfReach);
        const battle::BattleState port = trace::portStart(scenario, content().text, content().monsterSprites);
        EXPECT_EQ(static_cast<std::uint8_t>(~port.aiUntargetable.monsters.bits), result.cells[kMonsterReachCell])
            << "formation " << static_cast<int>(*chosen);
        EXPECT_EQ(oracle.compareBattleState(port, result.cells), "");
    });
}

// The same formation started from the first fight's party as it stands, so a character the setup seats has no
// record and no graphics byte: the start refreshes them through the record below the first, whose actor is the
// byte the field left below the first record, $AC on that map, and loads the rest through the record past the
// records, which holds the map's tiles (LoadCharProp :6602-6661, InitInventory :13919-13929, InitCmdList
// :13701-13711, ValidateSpellList :14217-14231) — commands and an esper past the battle's tables, read in place.
// The seat is compared whole: its record offset is the fill's $FFFF (:6063-6067, no `sta $3010,x` at :7910), its
// level the record past the records' (LoadCharProp :6611), and every cell as the port holds it.
TEST_F(BattleStartOracleTest, ASeatedCharacterWithNoRecordIsComparedWhole) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::optional<FormationId> chosen;
    for (int id = 0; id < kFormationCount && !chosen; ++id) {
        const FormationAux& aux = getFormationAux(static_cast<FormationId>(id));
        if (aux.characterAiEnabled() &&
            charAiSetup(static_cast<CharAiId>(aux.characterAiIndex())).validMonsterTargets.bits == kSlotZeroOutOfReach) {
            chosen = static_cast<FormationId>(id);
        }
    }
    ASSERT_TRUE(chosen) << "no scripted setup keeps a monster out of reach";
    const std::vector<std::uint8_t>& state = firstFight();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        oracle.start();
        oracle.useMonsterSprites(content().monsterSprites);
        ASSERT_TRUE(oracle.machine().restore(state));
        trace::StartScenario scenario = oracle.readStartScenario();
        scenario.start.formation = FormationRef::of(*chosen);
        EXPECT_EQ(scenario.start.actorBelowTheRecords, 0xAC);
        const StartResult result = oracle.battleStart(scenario);
        ASSERT_TRUE(result.reachedTheLoop);
        const battle::BattleState port = trace::portStart(scenario, content().text, content().monsterSprites);
        std::optional<int> seat;
        for (int position = 0; position < battle::kPartySlots && !seat; ++position) {
            const battle::Battler& member = port.at(battle::BattlerSlot::character(position));
            if (member.actor && !member.record) {
                seat = position;
            }
        }
        ASSERT_TRUE(seat) << "the setup seats no character without a record";
        const auto at = static_cast<std::uint32_t>(2 * *seat);
        const std::uint32_t offset = cartridge::cells::kRecordOffset - kWorkRam + at;
        EXPECT_EQ(static_cast<std::uint16_t>(result.cells[offset] | result.cells[offset + 1] << 8), kNoRecordOffset);
        EXPECT_EQ(port.at(battle::BattlerSlot::character(*seat)).level,
                  scenario.start.pastTheRecords.recordForNoRecord.level);
        EXPECT_EQ(oracle.compareBattleState(port, result.cells), "");
        // The graphics program matches the setup's entries to slots a record match wrote, so it matches none to
        // the seat: shown in the party and not as an enemy, given no place, with no graphics and no line
        // (scene_init :41294-41330, _c2be6e :41384-41386, InitCharMenuOrder :2090-2112).
        const auto cell = [&](std::uint32_t at) { return result.cells[at - kWorkRam]; };
        const std::uint32_t block = cartridge::cells::kPartyBlock + static_cast<std::uint32_t>(*seat) * cartridge::cells::kPartyBlockBytes;
        EXPECT_EQ(cell(cartridge::cells::kSlotShownAsAnEnemy), 0);
        EXPECT_EQ(cell(block + cartridge::cells::kPartyBlockPlaced), 0);
        EXPECT_EQ(cell(cartridge::cells::kSlotsWithGraphics) & 1u << *seat, 0u);
        EXPECT_EQ(result.shownParty.slotsShownInTheParty & 1u << *seat, 1u << *seat);
        EXPECT_EQ(result.shownParty.castPositions[static_cast<std::size_t>(*seat)], trace::CastPosition{});
        EXPECT_EQ(std::count(result.shownParty.hudLineOrder.begin(), result.shownParty.hudLineOrder.end(),
                             static_cast<std::uint8_t>(*seat)),
                  0);
        EXPECT_EQ(trace::differences(trace::shownPartyOf(port), result.shownParty), "");
    });
}

// --- the field's equipment effects ------------------------------------------------------------------

// The first formation of plain monsters with no scripted setup that leaves the last monster slot empty: Gau can
// come back from the Veldt to it (InitParty :7775-7792).
FormationId aFormationLeavingTheLastMonsterSlot() {
    for (int id = 0; id < kFormationCount; ++id) {
        const auto formation = static_cast<FormationId>(id);
        const Formation& record = getFormation(formation);
        if (getFormationAux(formation).characterAiEnabled() || !record.slotEmpty(battle::kMonsterSlots - 1)) {
            continue;
        }
        bool anyMonster = false;
        bool plainMonsters = true;
        for (std::size_t slot = 0; slot < battle::kMonsterSlots; ++slot) {
            if (record.slotEmpty(slot)) continue;
            anyMonster = true;
            plainMonsters = plainMonsters && static_cast<int>(record.monsterId(slot)) < 256;
        }
        if (anyMonster && plainMonsters) {
            return formation;
        }
    }
    throw std::runtime_error("no formation leaves the last monster slot");
}

// Gau coming back from the Veldt is seated out of the party and refreshed with everyone else (InitParty
// :7786-7844, InitChars :6107), and his relics' field effects reach the field's byte ($11DF, CalcEquipEffect
// :2487-2488) though the field never summed them: a Moogle Charm in his record sets bit 1 over the byte the field
// handed in, which the start clears none of. Three ways: the rule, the cartridge's cell and the port's state.
TEST_F(BattleStartOracleTest, GauComingBackOrsHisRelicsIntoTheFieldsEquipmentEffects) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(aFormationLeavingTheLastMonsterSlot());
    scenario.start.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, /*onTheVeldt=*/true, false);
    scenario.start.gauRecruited = false;
    scenario.start.fieldEquipmentEffects = FieldEffectSet{};
    game::Party& party = scenario.cells.party;
    std::optional<std::size_t> gausRecord;
    for (std::size_t record = game::kCharacterRecords; record-- > 0 && !gausRecord;) {
        if (party.membership[record].party != party.currentParty) {
            gausRecord = record;
        }
    }
    ASSERT_TRUE(gausRecord) << "every record is in the party played";
    party.characters[*gausRecord] = game::startingRecord(CharacterPropId::GAU);
    party.characters[*gausRecord].relic1 = ItemId::MOOGLE_CHARM;

    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    std::optional<int> gau;
    for (int position = 0; position < battle::kPartySlots && !gau; ++position) {
        if (check.port.at(battle::BattlerSlot::character(position)).actor == CharacterPropId::GAU) {
            gau = position;
        }
    }
    ASSERT_TRUE(gau) << "Gau did not come back";
    EXPECT_FALSE(check.port.at(battle::BattlerSlot::character(*gau)).present);
    const auto moogleCharm = static_cast<std::uint8_t>(FieldEffect::MOOGLE_CHARM);
    EXPECT_NE(check.cartridge.cells[cartridge::cells::kFieldEquipmentEffectsCell - kWorkRam] & moogleCharm, 0);
    EXPECT_TRUE(check.port.fieldEquipmentEffects.has(FieldEffect::MOOGLE_CHARM));
    EXPECT_EQ(check.port.fieldEquipmentEffects.bits, check.cartridge.cells[cartridge::cells::kFieldEquipmentEffectsCell - kWorkRam]);
}

// --- a seat no record holds, refreshed through its place --------------------------------------------

// Formations whose scripted setup seats a character no record of the first fight's party holds, with the setup's
// graphics byte the seat keeps as its record index (measured, InitParty :7829-7833, :7875-7878): 485 seats Kefka
// in slot 0 ($15), 393 Locke with Gestahl's graphics in slot 1 ($16), 60 Cyan in slot 3 ($02).
constexpr auto kKefkasFormation = static_cast<FormationId>(485);
constexpr auto kLockeWithGestahlsGraphicsFormation = static_cast<FormationId>(393);
constexpr auto kCyansFormation = static_cast<FormationId>(60);
constexpr int kCyansSlot = 3;
constexpr std::size_t kCyansRecord = 2;
// Kefka's graphics byte names record 21 and Gestahl's record 22, past the sixteen: the inventory's item ids from
// slot 160 and from slot 197 (37 × index − 617). The refresh rewrites the bytes it reads as the maxima's high bytes,
// record bytes 12 and 16, and reads the relics at record bytes 35 and 36 (UpdateEquip :2305-2310, :2349-2362).
constexpr std::size_t kKefkasMaxHpSlot = 172;
constexpr std::size_t kKefkasMaxMpSlot = 176;
constexpr std::size_t kKefkasRelic1Slot = 195;
constexpr std::size_t kKefkasRelic2Slot = 196;
constexpr std::size_t kGestahlsMaxHpSlot = 209;
constexpr std::size_t kGestahlsMaxMpSlot = 213;
// The inventory's item ids in the cells (InitInventory reads them at $1869 + slot).
constexpr std::uint32_t kInventoryItemIds = kWorkRam + 0x1869;
// The rewrite keeps a byte's low six bits and puts the boost in the top two: the maximum's word shift, within
// its high byte.
constexpr std::uint8_t kBelowTheBoost = 0x3F;
constexpr int kBoostShiftInTheHighByte = cartridge::cells::kBoostShift - 8;
// What the first fight's state holds in an empty inventory slot's item id, and what the rewrite leaves there:
// the Magical Brush.
constexpr std::uint8_t kEmptyItemId = 0xFF;
constexpr std::uint8_t kMagicalBrushId = 0x3F;
// A relic pair giving both boosts, and the bytes the rewrite makes of two patterned bytes under it (measured).
constexpr std::uint8_t kPatternedMaxHpHighByte = 0xC5;
constexpr std::uint8_t kPatternedMaxMpHighByte = 0x45;
constexpr std::uint8_t kPatternedRewritten = 0x85;
// The record below the first's speed and armor are the status the field's call saves: $27 for the party at z-level
// 0, $25 at 1 to 127, $A5 at 128 and up (field/battle.asm:71-77, field/obj.asm:3666-3667).
constexpr std::uint8_t kStatusAtZLevelZero = 0x27;
constexpr std::uint8_t kStatusAtALowZLevel = 0x25;
constexpr std::uint8_t kStatusAtAHighZLevel = 0xA5;

// The setup formation that keeps monster slot 0 out of reach: from the first fight's party it seats a character
// no record holds and gives the seat no graphics byte, so the start refreshes it through the record below the
// first.
FormationId aSetupSeatingThroughTheRecordBelowTheFirst() {
    for (int id = 0; id < kFormationCount; ++id) {
        const FormationAux& aux = getFormationAux(static_cast<FormationId>(id));
        if (aux.characterAiEnabled() &&
            charAiSetup(static_cast<CharAiId>(aux.characterAiIndex())).validMonsterTargets.bits == kSlotZeroOutOfReach) {
            return static_cast<FormationId>(id);
        }
    }
    throw std::runtime_error("no scripted setup keeps a monster out of reach");
}

std::uint8_t itemIdIn(const StartResult& result, std::size_t slot) {
    return result.cells[kInventoryItemIds + slot - kWorkRam];
}

// The first slot whose seat no record holds, in the port's start.
std::optional<int> seatWithNoRecord(const battle::BattleState& port) {
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = port.at(battle::BattlerSlot::character(position));
        if (member.actor && !member.record) {
            return position;
        }
    }
    return std::nullopt;
}

// Kefka seated with no record (formation 485): his graphics byte $15 names record 21, the inventory's item ids from
// slot 160, and the start's refresh rewrites slots 172 and 176 as his maxima's high bytes. Over the first fight's
// inventory, whose slots there are empty ($FF), both become the Magical Brush ($3F), quantity untouched, in the
// party's inventory and in the battle's list.
TEST_F(BattleStartOracleTest, AKefkaSeatRewritesTwoInventorySlotsAsHisMaxima) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(kKefkasFormation);
    const game::Party& party = scenario.cells.party;
    ASSERT_EQ(static_cast<std::uint8_t>(party.inventory[kKefkasMaxHpSlot].item), kEmptyItemId);
    ASSERT_EQ(static_cast<std::uint8_t>(party.inventory[kKefkasMaxMpSlot].item), kEmptyItemId);
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    for (const std::size_t slot : {kKefkasMaxHpSlot, kKefkasMaxMpSlot}) {
        EXPECT_EQ(itemIdIn(check.cartridge, slot), kMagicalBrushId) << slot;
        EXPECT_EQ(static_cast<std::uint8_t>(check.port.party.inventory[slot].item), kMagicalBrushId) << slot;
        EXPECT_EQ(check.port.party.inventory[slot].quantity, party.inventory[slot].quantity) << slot;
    }
}

// The same seat over a patterned record 21: a Muscle Belt and a Crystal Orb in its relic places give both boosts,
// and the rewrite makes $C5 and $45 the same $85 (measured).
TEST_F(BattleStartOracleTest, APatternedRecordPastTheRecordsTakesItsRelicsBoosts) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(kKefkasFormation);
    game::Party& party = scenario.cells.party;
    party.inventory[kKefkasMaxHpSlot] = game::InventorySlot{.item = static_cast<ItemId>(kPatternedMaxHpHighByte), .quantity = 1};
    party.inventory[kKefkasMaxMpSlot] = game::InventorySlot{.item = static_cast<ItemId>(kPatternedMaxMpHighByte), .quantity = 1};
    party.inventory[kKefkasRelic1Slot] = game::InventorySlot{.item = ItemId::MUSCLE_BELT, .quantity = 1};
    party.inventory[kKefkasRelic2Slot] = game::InventorySlot{.item = ItemId::CRYSTAL_ORB, .quantity = 1};
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    for (const std::size_t slot : {kKefkasMaxHpSlot, kKefkasMaxMpSlot}) {
        EXPECT_EQ(itemIdIn(check.cartridge, slot), kPatternedRewritten) << slot;
        EXPECT_EQ(static_cast<std::uint8_t>(check.port.party.inventory[slot].item), kPatternedRewritten) << slot;
    }
}

// Locke seated with Gestahl's graphics and no record (formation 393): $16 names record 22, the item ids from slot
// 197, and the refresh rewrites slots 209 and 213, each keeping its low six bits under no boost.
TEST_F(BattleStartOracleTest, LockeWithGestahlsGraphicsRewritesRecord22sMaxima) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(kLockeWithGestahlsGraphicsFormation);
    const game::Party& party = scenario.cells.party;
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    for (const std::size_t slot : {kGestahlsMaxHpSlot, kGestahlsMaxMpSlot}) {
        const auto expected = static_cast<std::uint8_t>(static_cast<std::uint8_t>(party.inventory[slot].item) & kBelowTheBoost);
        EXPECT_EQ(itemIdIn(check.cartridge, slot), expected) << slot;
        EXPECT_EQ(static_cast<std::uint8_t>(check.port.party.inventory[slot].item), expected) << slot;
    }
}

// Cyan seated with no record (formation 60, slot 3): his graphics byte $02 names record 2, empty in the first
// fight's state (actor $FF, its properties read past the character properties' table). The refresh reads record 2
// whoever it holds and writes record 2's boosts: a Muscle Belt in its relic place gives the HP boost.
TEST_F(BattleStartOracleTest, CyanWithNoRecordIsRefreshedThroughRecord2) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(kCyansFormation);
    game::Party& party = scenario.cells.party;
    ASSERT_EQ(static_cast<std::uint8_t>(party.characters[kCyansRecord].actor), kEmptyItemId);
    party.characters[kCyansRecord].relic1 = ItemId::MUSCLE_BELT;
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    const battle::Battler& cyan = check.port.at(battle::BattlerSlot::character(kCyansSlot));
    EXPECT_FALSE(cyan.record);
    EXPECT_EQ(cyan.recordIndex, battle::RecordIndex::ofRecord(kCyansRecord));
    const std::uint32_t maxHpHighByte =
        cartridge::cells::kCharacterRecords + static_cast<std::uint32_t>(kCyansRecord * cartridge::cells::kRecordSize + cartridge::cells::kRecordMaxHp + 1);
    const auto boostBits = static_cast<std::uint8_t>(check.cartridge.cells[maxHpHighByte - kWorkRam] & ~kBelowTheBoost);
    EXPECT_NE(boostBits, 0);
    EXPECT_EQ(game::topBitsOfARecordsMaximum(check.port.party.characters[kCyansRecord].maxHpBoost),
              boostBits >> kBoostShiftInTheHighByte);
}

// A seat no record holds and no graphics byte names is refreshed through the record below the first, whose speed
// and armor are the status the field's call saves, by the party's z-level: $27 at 0, $25 at 1 to 127, $A5 at 128
// and up. Each start is the port's whole.
TEST_F(BattleStartOracleTest, TheRecordBelowTheFirstTakesItsSpeedAndArmorFromTheZLevel) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(aSetupSeatingThroughTheRecordBelowTheFirst());
    const std::array<std::pair<std::uint8_t, std::uint8_t>, 3> zLevels{
        {{0, kStatusAtZLevelZero}, {0x40, kStatusAtALowZLevel}, {0x90, kStatusAtAHighZLevel}}};
    for (const auto& [zLevel, status] : zLevels) {
        scenario.start.partyZLevel = zLevel;
        const battle::RecordBelowTheFirst below =
            battle::recordBelowTheFirstAtTheStart(scenario.start.actorBelowTheRecords, zLevel, GameVersion::US_1_1);
        EXPECT_EQ(below.speed, status) << int{zLevel};
        EXPECT_EQ(static_cast<std::uint8_t>(below.armor), status) << int{zLevel};
        const trace::StartCheck check = checked(scenario);
        EXPECT_EQ(check.differences, "") << int{zLevel};
        EXPECT_TRUE(seatWithNoRecord(check.port)) << int{zLevel};
    }
}

// The record below the first's weapon lies past the bank, in the record past the records' place: an item there (the
// first fight's map holds $A0) is the weapon the refresh derives the seat's hands from, and 0 the Dirk. Its actor is
// the byte the field leaves below the first record, read as a place in the character properties past their table:
// 0, $AC (the first fight's) and $FF. Each start is the port's whole.
TEST_F(BattleStartOracleTest, TheRecordBelowTheFirstsWeaponAndActorAreTheFieldsBytes) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(aSetupSeatingThroughTheRecordBelowTheFirst());
    EXPECT_EQ(static_cast<std::uint8_t>(scenario.start.pastTheRecords.weaponBelowTheFirst), 0xA0);
    for (const std::uint8_t weapon : {std::uint8_t{0xA0}, std::uint8_t{0x00}}) {
        trace::StartScenario armed = scenario;
        armed.start.pastTheRecords.weaponBelowTheFirst = static_cast<ItemId>(weapon);
        EXPECT_EQ(checked(armed).differences, "") << "weapon " << int{weapon};
    }
    for (const std::uint8_t actor : {std::uint8_t{0x00}, std::uint8_t{0xAC}, std::uint8_t{0xFF}}) {
        trace::StartScenario acted = scenario;
        acted.start.actorBelowTheRecords = actor;
        EXPECT_EQ(checked(acted).differences, "") << "actor " << int{actor};
    }
}

// The refresh through the record below the first writes the seat's boosts into the high bytes of its maxima, which
// lie past the bank ($7F:15E7, $7F:15EB): a byte's low six bits kept, the boost in its top two. The bytes are read as
// the battle program hands them to the opening's graphics command, whose sheet load then lays the first party slot's
// sheet over them.
TEST_F(BattleStartOracleTest, TheRecordBelowTheFirstsBoostsAreWrittenPastTheBank) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(aSetupSeatingThroughTheRecordBelowTheFirst());
    scenario.start.pastTheRecords.maxHpHighByteBelowTheFirst = kPatternedMaxHpHighByte;
    scenario.start.pastTheRecords.maxMpHighByteBelowTheFirst = kPatternedMaxMpHighByte;
    const battle::BattleState port = trace::portStart(scenario, content().text, content().monsterSprites);
    std::uint8_t hpHighByte = 0;
    std::uint8_t mpHighByte = 0;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const StartResult result = oracle.battleStart(scenario);
        ASSERT_TRUE(result.reachedTheLoop);
        hpHighByte = result.pastTheRecordsAtTheOpening.maxHpHighByteBelowTheFirst;
        mpHighByte = result.pastTheRecordsAtTheOpening.maxMpHighByteBelowTheFirst;
    });
    EXPECT_EQ(port.pastTheRecords.maxHpHighByteBelowTheFirst, hpHighByte);
    EXPECT_EQ(port.pastTheRecords.maxMpHighByteBelowTheFirst, mpHighByte);
    EXPECT_EQ(hpHighByte & kBelowTheBoost, kPatternedMaxHpHighByte & kBelowTheBoost);
    EXPECT_EQ(mpHighByte & kBelowTheBoost, kPatternedMaxMpHighByte & kBelowTheBoost);
}

// --- how the graphics program shows the party ------------------------------------------------------

// The cells that show the party, as a start leaves them on the cartridge and in the port, against what the lines
// give: the slot shown as an enemy ($2F47), the slots shown in the party ($7E:6192), each block's place flag
// ($2EC7 + 32k) and the HUD's lines ($7E:64D6).
void expectThePartyShown(const trace::StartCheck& check, std::uint8_t enemyBit, std::uint8_t shownInTheParty,
                         const std::array<std::uint8_t, battle::kPartySlots>& placed,
                         const std::array<std::uint8_t, cartridge::cells::kHudLines>& lines) {
    EXPECT_EQ(check.differences, "");
    const auto cell = [&](std::uint32_t at) { return check.cartridge.cells[at - kWorkRam]; };
    EXPECT_EQ(cell(cartridge::cells::kSlotShownAsAnEnemy), enemyBit);
    EXPECT_EQ(check.cartridge.shownParty.slotsShownInTheParty, shownInTheParty);
    EXPECT_EQ(check.cartridge.shownParty.hudLineOrder, lines);
    for (std::size_t slot = 0; slot < placed.size(); ++slot) {
        EXPECT_EQ(cell(cartridge::cells::kPartyBlock + static_cast<std::uint32_t>(slot) * cartridge::cells::kPartyBlockBytes +
                       cartridge::cells::kPartyBlockPlaced),
                  placed[slot])
            << "slot " << slot;
    }
    const trace::ShownPartyCells port = trace::shownPartyOf(check.port);
    EXPECT_EQ(check.port.slotShownAsAnEnemy ? static_cast<std::uint8_t>(1u << check.port.slotShownAsAnEnemy->position()) : 0,
              enemyBit);
    EXPECT_EQ(port.slotsShownInTheParty, shownInTheParty);
    EXPECT_EQ(port.hudLineOrder, lines);
}

constexpr auto kKefkaAtTheImperialCamp = static_cast<FormationId>(504);
constexpr std::uint8_t kNoLine = cartridge::cells::kNoHudLine;
constexpr std::uint8_t kEveryoneShownInTheParty = 0xFF;

// Formation 504's setup (4) seats Kefka (actor $29) as an enemy at (32, 48) in the first free slot, 3. From the
// first fight's party no record holds him: the walk matches no slot, so nothing is shown as an enemy, every slot is
// shown in the party, no slot is placed, and the three members with graphics take the lines.
TEST_F(BattleStartOracleTest, KefkaWithNoRecordIsShownByNoEntryOfTheSetup) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(kKefkaAtTheImperialCamp);
    const trace::StartCheck check = checked(scenario);
    ASSERT_TRUE(check.port.at(battle::BattlerSlot::character(3)).actor == CharacterPropId::KEFKA_1);
    EXPECT_TRUE(check.port.at(battle::BattlerSlot::character(3)).actsAsEnemy);
    expectThePartyShown(check, 0, kEveryoneShownInTheParty, {0, 0, 0, 0}, {0, 1, 2, kNoLine});
}

// The same with a record for Kefka outside the party: the block's actor is written, the walk matches slot 3, shows
// it as the enemy and stands it on the entry's place, doubled, and an enemy takes no line.
TEST_F(BattleStartOracleTest, KefkaWithARecordIsShownAsTheEnemyOnTheSetupsPlace) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(kKefkaAtTheImperialCamp);
    game::Party& party = scenario.cells.party;
    std::optional<std::size_t> kefkasRecord;
    for (std::size_t record = game::kCharacterRecords; record-- > 0 && !kefkasRecord;) {
        if (party.membership[record].party != party.currentParty) {
            kefkasRecord = record;
        }
    }
    ASSERT_TRUE(kefkasRecord) << "every record is in the party played";
    party.characters[*kefkasRecord] = game::startingRecord(CharacterPropId::KEFKA_1);
    const trace::StartCheck check = checked(scenario);
    expectThePartyShown(check, 0x08, kEveryoneShownInTheParty, {0, 0, 0, 1}, {0, 1, 2, kNoLine});
    const CharAiSlot& entry = charAiSetup(CharAiId::KEFKA_IMP_CAMP_1).slots[0];
    const trace::CastPosition place{.x = static_cast<std::uint16_t>(2 * entry.x),
                                    .y = static_cast<std::uint16_t>(2 * entry.y)};
    EXPECT_EQ(check.cartridge.shownParty.castPositions[3], place);
    EXPECT_EQ(trace::shownPartyOf(check.port).castPositions[3], place);
}

// Formation 485's setup (2) hides the party and the names: entry 0, Kefka out of the party, goes to slot 0 and
// entry 1, Terra, to slot 1, neither with a place (x $FF); no line is shown.
TEST_F(BattleStartOracleTest, AHiddenPartySetupMatchesEntriesBySlotAndShowsNoLines) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(kKefkasFormation);
    const trace::StartCheck check = checked(scenario);
    expectThePartyShown(check, 0, 0xFE, {0, 0, 0, 0}, {kNoLine, kNoLine, kNoLine, kNoLine});
}

// Gau coming back from the Veldt (setup 10, absent and an enemy at (48, 52)) with no record for him: the walk matches
// no slot. With his record outside the party it matches slot 3, shown as the enemy and out of the party, placed.
TEST_F(BattleStartOracleTest, GauComingBackIsShownByTheSetupOnlyThroughHisRecord) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation = FormationRef::of(aFormationLeavingTheLastMonsterSlot());
    scenario.start.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, /*onTheVeldt=*/true, false);
    scenario.start.gauRecruited = false;
    {
        const trace::StartCheck check = checked(scenario);
        ASSERT_EQ(check.port.at(battle::BattlerSlot::character(3)).actor, CharacterPropId::GAU);
        expectThePartyShown(check, 0, kEveryoneShownInTheParty, {0, 0, 0, 0}, {0, 1, 2, kNoLine});
    }
    game::Party& party = scenario.cells.party;
    std::optional<std::size_t> gausRecord;
    for (std::size_t record = game::kCharacterRecords; record-- > 0 && !gausRecord;) {
        if (party.membership[record].party != party.currentParty) {
            gausRecord = record;
        }
    }
    ASSERT_TRUE(gausRecord) << "every record is in the party played";
    party.characters[*gausRecord] = game::startingRecord(CharacterPropId::GAU);
    const trace::StartCheck check = checked(scenario);
    expectThePartyShown(check, 0x08, 0xF7, {0, 0, 0, 1}, {0, 1, 2, kNoLine});
}

// The opening's two calls of the sound program (scene_init :41271-41341): the formation's song at full volume —
// command $10, BattleSongTbl's song for the formation's song bits (:41281-41288, :41464-41465) — then command $82,
// unless the field asks the music to go on ($11E4 bit 3).
TEST_F(BattleStartOracleTest, TheOpeningAsksTheSoundProgramForTheFormationsSong) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::array<SongId, 6> kBattleSongTbl{SongId::BATTLE_THEME, SongId::DECISIVE_BATTLE,
                                                   SongId::FIERCE_BATTLE, SongId::RETURNERS,
                                                   SongId::SAVE_THEM,    SongId::DANCING_MAD_1_2_3};
    constexpr std::uint8_t kLoadSong = 0x10;
    constexpr std::uint8_t kSecondCommand = 0x82;
    constexpr std::uint8_t kFullVolume = 0xFF;
    const trace::StartScenario scenario = firstFightScenario();
    const FormationAux& aux = getFormationAux(static_cast<FormationId>(scenario.start.formation.raw & 0x1FF));
    ASSERT_FALSE(aux.continueCurrentMusic());
    ASSERT_LT(static_cast<std::size_t>(aux.song()), kBattleSongTbl.size());
    const trace::StartCheck check = checked(scenario);
    const std::vector<trace::SoundCall> expected{
        {.command = kLoadSong,
         .song = static_cast<std::uint8_t>(kBattleSongTbl[static_cast<std::size_t>(aux.song())]),
         .volume = kFullVolume},
        {.command = kSecondCommand, .song = 0, .volume = kFullVolume}};
    EXPECT_EQ(check.cartridge.soundCalls, expected);
}

// --- the start swept -----------------------------------------------------------------------------

std::uint8_t at(const trace::StartResult& result, std::uint32_t cell) { return result.cells[cell - kWorkRam]; }

std::uint16_t wordAt(const trace::StartResult& result, std::uint32_t cell) {
    return static_cast<std::uint16_t>(at(result, cell) | at(result, cell + 1) << 8);
}

// The first formation of the field's for which `keep` holds and which no scripted setup changes.
FormationId formationWhere(bool (*keep)(const FormationAux&)) {
    for (int id = 0; id < kFormationCount; ++id) {
        const FormationAux& aux = getFormationAux(static_cast<FormationId>(id));
        if (!aux.characterAiEnabled() && keep(aux)) {
            return static_cast<FormationId>(id);
        }
    }
    throw std::runtime_error("no formation holds what the case asks for");
}

// The opening message the cartridge's start left at the head of the interrupting actions, if any.
std::optional<std::uint8_t> openingMessage(const trace::StartResult& result) {
    const std::uint8_t slot = at(result, cartridge::cells::kFirstImmediateAction);
    if (slot == kNoSlot || at(result, cartridge::cells::kActionCommand + 2u * slot) != kBattleMessageCommand) {
        return std::nullopt;
    }
    return at(result, cartridge::cells::kActionCommand + 2u * slot + 1);
}

// The first fight in Narshe: a formation that allows a front attack only, so ChooseBattleType
// (:7556-7578) has nothing else to choose, and a play clock that draws no preemptive strike, so the
// opening shows no message (:6138-6161).
TEST_F(BattleStartOracleTest, AnOrdinaryBattleOpensAsAFrontAttackWithNoMessage) {
    OSTINATO_SKIP_WHEN_BRIEF();
    ASSERT_EQ(getFormationAux(FormationId::GUARD_X2).possibleBattleTypes(), kOnlyAFrontAttack);
    const trace::StartCheck check = checked(firstFightScenario());
    EXPECT_EQ(check.differences, "");
    EXPECT_EQ(at(check.cartridge, cartridge::cells::kBattleType), kFrontAttack);
    EXPECT_EQ(check.port.battleType, battle::BattleType::Front);
    EXPECT_EQ(at(check.cartridge, cartridge::cells::kBattleFlags0) & cartridge::cells::kPreemptiveBit, 0);
    EXPECT_FALSE(check.port.preemptive);
    EXPECT_FALSE(openingMessage(check.cartridge));
    EXPECT_TRUE(check.port.immediateActions.empty());
}

// A front attack whose draw falls below 32 (InitBattleType_00 :7621-7641) is a preemptive strike: $B0
// bit 6 (:7639-7640) and battle message 34 ahead of everything (:6154-6161).
TEST_F(BattleStartOracleTest, APreemptiveStrikeOpensWithItsMessage) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    const std::optional<std::uint8_t> frames =
        framesWhere(scenario, [](const battle::BattleState& s) { return s.preemptive; });
    ASSERT_TRUE(frames) << "no play clock frames give the first fight a preemptive strike";
    scenario.start.playTimeFrames = *frames;
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    EXPECT_NE(at(check.cartridge, cartridge::cells::kBattleFlags0) & cartridge::cells::kPreemptiveBit, 0);
    EXPECT_EQ(openingMessage(check.cartridge), kPreemptiveMessage);
    ASSERT_FALSE(check.port.immediateActions.empty());
    const auto* message = std::get_if<battle::BattleMessageAction>(&check.port.immediateActions.front());
    ASSERT_NE(message, nullptr);
    EXPECT_EQ(message->message, kPreemptiveMessage);
}

// A back attack (InitBattleType_01 :7657-7666) swaps every party member's row and is a back attack for
// the battle ($B1 bit 5); its opening message is 35.
TEST_F(BattleStartOracleTest, ABackAttackSwapsThePartysRows) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation =
        FormationRef::of(formationWhere([](const FormationAux& aux) { return aux.frontPossible() && aux.backPossible(); }));
    const std::optional<std::uint8_t> frames =
        framesWhere(scenario, [](const battle::BattleState& s) { return s.battleType == battle::BattleType::Back; });
    ASSERT_TRUE(frames);
    scenario.start.playTimeFrames = *frames;
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    EXPECT_EQ(at(check.cartridge, cartridge::cells::kBattleType), kBackAttack);
    EXPECT_NE(at(check.cartridge, cartridge::cells::kRunningCell) & kBackAttackBit, 0);
    EXPECT_EQ(openingMessage(check.cartridge), kBackAttackMessage);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = check.port.at(battle::BattlerSlot::character(position));
        if (!member.record) {
            continue;
        }
        const bool backRow = scenario.cells.party.membership[*member.record].backRow;
        EXPECT_EQ((at(check.cartridge, cartridge::cells::kStance + 2u * position) & cartridge::cells::kBackRowBit) != 0, !backRow) << position;
        EXPECT_EQ(member.backRow, !backRow) << position;
    }
}

// A pincer (InitBattleType_02 :7646-7653) puts every party member in the front row and is a back
// attack for the battle; its opening message is 37, and the opening lays the monsters on each side.
TEST_F(BattleStartOracleTest, APincerPutsThePartyInTheFrontRow) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    scenario.start.formation =
        FormationRef::of(formationWhere([](const FormationAux& aux) { return aux.frontPossible() && aux.pincerPossible(); }));
    const std::optional<std::uint8_t> frames =
        framesWhere(scenario, [](const battle::BattleState& s) { return s.battleType == battle::BattleType::Pincer; });
    ASSERT_TRUE(frames);
    scenario.start.playTimeFrames = *frames;
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    EXPECT_EQ(at(check.cartridge, cartridge::cells::kBattleType), kPincerAttack);
    EXPECT_NE(at(check.cartridge, cartridge::cells::kRunningCell) & kBackAttackBit, 0);
    EXPECT_EQ(openingMessage(check.cartridge), kPincerMessage);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (check.port.at(battle::BattlerSlot::character(position)).record) {
            EXPECT_EQ(at(check.cartridge, cartridge::cells::kStance + 2u * position) & cartridge::cells::kBackRowBit, 0) << position;
        }
    }
    EXPECT_NE(at(check.cartridge, cartridge::cells::kPincerFirstSide), 0);
    EXPECT_NE(at(check.cartridge, cartridge::cells::kPincerSecondSide), 0);
}

// A colosseum match (InitParty :7748-7756): the fighter stands alone in the first slot, and every
// monster slot whose monster number is below 256 holds the opponent (InitMonsters :7697).
TEST_F(BattleStartOracleTest, AColosseumMatchSeatsTheFighterAloneAgainstTheOpponent) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    const game::Party& party = scenario.cells.party;
    std::optional<CharacterPropId> fighter;
    for (std::size_t r = 0; r < game::kCharacterRecords && !fighter; ++r) {
        if (party.membership[r].party == party.currentParty) {
            fighter = party.characters[r].actor;
        }
    }
    ASSERT_TRUE(fighter);
    constexpr MonsterId opponent = MonsterId::GUARD;
    scenario.start.formation = FormationRef::of(kColosseumFormation);
    scenario.start.colosseum =
        battle::ColosseumMatch{.wager = ItemId::POTION, .prize = ItemId::ELIXIR, .opponent = opponent, .fighter = *fighter};
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    EXPECT_TRUE(check.port.colosseum);
    EXPECT_EQ(check.port.at(battle::BattlerSlot::character(0)).actor, *fighter);
    EXPECT_NE(wordAt(check.cartridge, cartridge::cells::kRecordOffset), kNoRecordOffset);
    for (int position = 1; position < battle::kPartySlots; ++position) {
        EXPECT_EQ(wordAt(check.cartridge, cartridge::cells::kRecordOffset + 2u * position), kNoRecordOffset) << position;
        EXPECT_FALSE(check.port.at(battle::BattlerSlot::character(position)).actor) << position;
    }
    const Formation& formation = getFormation(kColosseumFormation);
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        if ((formation.monsterIdHigh & (1u << position)) == 0) {
            const std::uint32_t index = cartridge::cells::kMonsterIndex + 2u * static_cast<std::uint32_t>(battle::kPartySlots + position);
            EXPECT_EQ(wordAt(check.cartridge, index), static_cast<std::uint16_t>(opponent)) << position;
            EXPECT_EQ(check.port.at(battle::BattlerSlot::monster(position)).monster, opponent) << position;
        }
    }
}

// The final battle's first stage (InitParty :7721-7747): each party slot takes the next character in
// line, and each place taken holds $FF.
TEST_F(BattleStartOracleTest, TheFinalBattlesFirstStageSeatsTheFirstInLine) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    const game::Party& party = scenario.cells.party;
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (party.membership[r].party == party.currentParty) {
            scenario.start.finalBattleOrder.push_back(r);
        }
    }
    ASSERT_FALSE(scenario.start.finalBattleOrder.empty());
    scenario.start.formation = FormationRef::of(kFinalBattleFormations[0]);
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    EXPECT_TRUE(check.port.finalBattleChain);
    for (std::size_t k = 0; k < scenario.start.finalBattleOrder.size(); ++k) {
        const std::size_t record = scenario.start.finalBattleOrder[k];
        EXPECT_EQ(wordAt(check.cartridge, cartridge::cells::kRecordOffset + 2u * static_cast<std::uint32_t>(k)), record * kRecordBytes)
            << k;
        EXPECT_EQ(check.port.at(battle::BattlerSlot::character(static_cast<int>(k))).record, record) << k;
        EXPECT_EQ(at(check.cartridge, cartridge::cells::kFinalBattleLine + static_cast<std::uint32_t>(k)), cartridge::cells::kEndOfLine) << k;
    }
    EXPECT_TRUE(check.port.finalBattleReserve.empty());
}

// A formation asked for with its randomize flag becomes itself plus the low two bits of the first draw
// after the seed (LoadBattleProp :7956-7965); the seed is four times the play clock's frames (:6088-6090).
TEST_F(BattleStartOracleTest, ARandomizedFormationIsOneOfFour) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    constexpr FormationId asked = FormationId::GUARD_X2;
    scenario.start.formation = FormationRef::of(asked, true);
    const std::optional<std::uint8_t> frames =
        framesWhere(scenario, [](const battle::BattleState& s) { return s.formation != asked; });
    ASSERT_TRUE(frames);
    scenario.start.playTimeFrames = *frames;
    const int added = rngByte(static_cast<std::uint8_t>(*frames * 4 + 1)) & 3;
    ASSERT_NE(added, 0);
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    const auto chosen = static_cast<FormationId>(static_cast<int>(asked) + added);
    EXPECT_EQ(check.port.formation, chosen);
    EXPECT_EQ(wordAt(check.cartridge, cartridge::cells::kFormationCell), static_cast<std::uint16_t>(chosen));
}

// A party with a slot left empty (InitParty :7848-7850 skips it): the slot's record offset keeps the
// fill's $FFFF and the slot is not on the field.
TEST_F(BattleStartOracleTest, AnEmptyPartySlotIsLeftOffTheField) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::StartScenario scenario = firstFightScenario();
    game::Party& party = scenario.cells.party;
    std::optional<std::uint8_t> emptied;
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (party.membership[r].party == party.currentParty && party.membership[r].slot != 0) {
            emptied = party.membership[r].slot;
            party.membership[r].party = 0;
            break;
        }
    }
    ASSERT_TRUE(emptied);
    const trace::StartCheck check = checked(scenario);
    EXPECT_EQ(check.differences, "");
    EXPECT_EQ(wordAt(check.cartridge, cartridge::cells::kRecordOffset + 2u * *emptied), kNoRecordOffset);
    EXPECT_EQ(at(check.cartridge, cartridge::cells::kOnTheField + 2u * *emptied) & 1, 0);
    EXPECT_FALSE(check.port.at(battle::BattlerSlot::character(*emptied)).present);
}

// Every formation once, from the first fight's party: the colosseum's with a match for its first
// member, the final battle's first stage with its members in line, and every scripted setup's cast given
// a record. Each start is the port's.
TEST_F(BattleStartOracleTest, EveryFormationStartsAsThePortDoes) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const trace::StartScenario first = firstFightScenario();
    const game::Party& party = first.cells.party;
    std::vector<std::size_t> members;
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (party.membership[r].party == party.currentParty) {
            members.push_back(r);
        }
    }
    ASSERT_FALSE(members.empty());
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        for (int id = 0; id < kFormationCount; ++id) {
            const auto formation = static_cast<FormationId>(id);
            trace::StartScenario scenario = first;
            scenario.start.formation = FormationRef::of(formation);
            if (id >= static_cast<int>(FormationId::UNUSED_574)) {
                scenario.start.colosseum = battle::ColosseumMatch{.wager = ItemId::POTION,
                                                                  .prize = ItemId::ELIXIR,
                                                                  .opponent = MonsterId::GUARD,
                                                                  .fighter = party.characters[members.front()].actor};
            }
            if (formation == kFinalBattleFormations[0]) {
                scenario.start.finalBattleOrder = members;
            }
            trace::giveTheCastRecords(scenario);
            EXPECT_EQ(oracle.checkStart(scenario).differences, "") << "formation " << id;
        }
    });
}

// Drawn starts (trace::drawStartScenario()), each the port's, and between them every row of the reach
// table taken: each battle type, a preemptive strike, the colosseum, the final battle, a scripted setup,
// Gau's return, an empty slot, a morphed member, a randomized formation, a conditional battle, each
// branch of the battle type's choice a Back Guard, a Gale Hairpin and a party of fewer than three take, the
// menus shut against a preemptive strike, and a spell order of 6 or 7 placing a spell past the spell list
// and one over the field's battle flags (InitSpellList :14101-14121).
TEST_F(BattleStartOracleTest, DrawnStartsAreThePortsAndReachEveryRow) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::map<std::string_view, int> reached;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        for (int draw = 0; draw < kDrawnStarts; ++draw) {
            const trace::StartScenario scenario =
                trace::drawStartScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                         oracle.cartridge());
            const trace::StartCheck check = oracle.checkStart(scenario);
            EXPECT_EQ(check.differences, "") << "draw " << draw << ": " << trace::describe(scenario);
            if (check.cartridge.reachedTheLoop) {
                for (const std::string_view row : trace::startReached(scenario, check.port, check.cartridge.cells)) {
                    ++reached[row];
                }
            }
        }
    });
    for (const std::string_view row : trace::startReachRows()) {
        EXPECT_GT(reached[row], 0) << row;
    }
}

}  // namespace
}  // namespace ostinato::test
