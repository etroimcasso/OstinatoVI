// The battle types the start draws, read off the running cartridge over every formation that allows them: a pincer's
// two sides ($2EAC-$2EAD) over every formation whose types allow a pincer, and the facings ($2F50-$2F51) over every
// formation that allows a side attack, each beside the battle type byte ($201F), against the port's start over the same
// battle (BattleState::pincerSides, facingRight, battleType). For each formation the first fight's state is restored on
// a machine of its own, the formation and the play clock's frames are written before the entry's tick so the draw comes
// out the type wanted, and the whole console runs — the battle program, the graphics program and the interrupt their
// own — until the battle loop reaches its first frame wait, where the three cells are read. Every test asks the
// cartridge on the engine's machine and is skipped by a brief run (OSTINATO_CARTRIDGE_CHECKS=brief,
// tests/with_cartridge.h).
//
// Authority: docs/contracts/battle_core.md § The start.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "retropp/guest_escape.h"
#include "retropp/memory_region.h"
#include "retropp/snes.h"
#include "retropp/vm.h"

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/battle_state.h"
#include "cartridge/cells/cell_writers.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/routines.h"
#include "data/formations.h"
#include "machine/machine_state.h"
#include "oracle/battle/measured_start.h"
#include "oracle/damage_oracle.h"
#include "ostinato/formation_id.h"
#include "ostinato/formation_ref.h"
#include "scenarios/battle/start.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using cartridge::cells::kWorkRam;

// The play clock's frames run 0 to 59; the start seeds its random numbers from them.
constexpr std::uint8_t kPlayClockValues = 60;
constexpr std::uint32_t kFormationCell = kWorkRam + 0x11E0;
constexpr std::uint32_t kPlayClockFrames = kWorkRam + 0x021E;
constexpr std::uint32_t kBattleType = kWorkRam + 0x201F;
constexpr std::uint32_t kPincerSides = kWorkRam + 0x2EAC;
constexpr std::uint32_t kFacings = kWorkRam + 0x2F50;
// The first fight reaches the loop's first frame wait on frame 162 and the pincer's on 167; a start that reaches none
// by here is no battle this test can read.
constexpr std::uint64_t kFramesToTheLoopsWait = 600;

class PincerSidesTest : public ::testing::Test {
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

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
};

std::vector<std::uint8_t>* PincerSidesTest::image_ = nullptr;
assets::IngestedContent* PincerSidesTest::content_ = nullptr;

// The three cells as the loop's first frame wait finds them on the running cartridge.
struct StartCells {
    std::uint8_t battleType = 0;
    std::array<std::uint8_t, 2> pincerSides{};
    std::uint16_t facings = 0;
};

// The cartridge run from `state` (the tick before the first fight's entry) with `formation` and `frames` written into
// the formation word and the play clock's frames before that tick, as the trace tool's --write-at 0 writes them, to the
// battle loop's first frame wait ($C2:0023, cartridge::routines::kLoopFrameWait). Nothing is pressed. Throws
// std::runtime_error when the state does not restore or no wait is reached in kFramesToTheLoopsWait frames.
StartCells runToTheLoopsFirstWait(std::span<const std::uint8_t> image, const std::vector<std::uint8_t>& state,
                                  FormationId formation, std::uint8_t frames) {
    retropp::Vm::SNES machine{retropp::VmConfig{}};
    machine.hostRom(image);
    bool reached = false;
    machine.registerEscapes(retropp::escapes(
        retropp::GuestEscape{.key = "the loop's frame wait",
                             .at = cartridge::routines::kLoopFrameWait,
                             .handler = [&](retropp::Vm&, std::uint32_t) { reached = true; }}));
    if (!machine.restore(state)) {
        throw std::runtime_error("the first fight's state did not restore");
    }
    const trace::WorkRamBytes::Map ram = trace::declareWorkRamBytes(machine);
    const auto word = static_cast<std::uint16_t>(formation);
    const std::vector<trace::CellWrite> writes{
        {.frame = 0, .at = kFormationCell, .bytes = {static_cast<std::uint8_t>(word), static_cast<std::uint8_t>(word >> 8)}},
        {.frame = 0, .at = kPlayClockFrames, .bytes = {frames}},
    };
    machine.run(retropp::Vm::Advance::OnTick);
    for (std::uint64_t frame = 0; !reached && frame < kFramesToTheLoopsWait; ++frame) {
        trace::writeCells(machine, ram, writes, frame);
        machine.buttons(retropp::snes::Ports{.one = retropp::snes::Buttons{}, .two = std::nullopt});
        machine.advanceTick();
    }
    if (!reached) {
        machine.stop();
        throw std::runtime_error("formation " + std::to_string(word) + " reached no loop frame wait in " +
                                 std::to_string(kFramesToTheLoopsWait) + " frames");
    }
    // A place built on the spot is read off a stopped machine.
    machine.stop();
    StartCells cells;
    cells.battleType = machine.read(retropp::MemoryRegion{.at = kBattleType, .size = 1}).at(0);
    const std::vector<std::uint8_t> sides = machine.read(retropp::MemoryRegion{.at = kPincerSides, .size = 2});
    cells.pincerSides = {sides.at(0), sides.at(1)};
    const std::vector<std::uint8_t> facings = machine.read(retropp::MemoryRegion{.at = kFacings, .size = 2});
    cells.facings = static_cast<std::uint16_t>(facings.at(0) | facings.at(1) << 8);
    return cells;
}

// What one run over the formations of a type found.
struct TypeRun {
    int formations = 0;        // formations whose types allow it
    int drawn = 0;             // of them, those a play clock value made the port's start draw it for
    std::string differences;   // every cell where the cartridge's start parted from the port's
};

// Over every formation whose possible types hold `type`: the first fight's start with the formation and the play
// clock's frames that make the port's start draw `type`, the cartridge run on the same state to its loop's first wait,
// and the battle type byte, the pincer's sides and the facings compared with the port's start.
TypeRun runOver(std::span<const std::uint8_t> image, const assets::IngestedContent& content, battle::BattleType type) {
    TypeRun run;
    const assets::HiRomImage hiRom{image};
    const trace::StartScenario measured =
        trace::measuredBattleStart(hiRom, cartridge::cells::MeasuredBattle::TheFirstFight);
    const std::vector<std::uint8_t>& state =
        trace::measuredStateBeforeTheEntry(hiRom, cartridge::cells::MeasuredBattle::TheFirstFight);
    const std::span<const FormationAuxEntry> aux = formationAux();
    for (std::size_t index = 0; index < aux.size(); ++index) {
        const FormationAux& formation = aux[index].record;
        const bool allowed = type == battle::BattleType::Pincer ? formation.pincerPossible() : formation.sidePossible();
        if (!allowed) {
            continue;
        }
        ++run.formations;
        const auto id = static_cast<FormationId>(index);
        trace::StartScenario scenario = measured;
        scenario.start.formation = FormationRef::of(id);
        std::optional<battle::BattleState> port;
        for (std::uint8_t frames = 0; frames < kPlayClockValues && !port; ++frames) {
            scenario.start.playTimeFrames = frames;
            battle::BattleState started = trace::portStart(scenario, content.text, content.monsterSprites);
            if (started.battleType == type) {
                port = std::move(started);
            }
        }
        if (!port) {
            continue;
        }
        ++run.drawn;
        const StartCells cartridge = runToTheLoopsFirstWait(image, state, id, scenario.start.playTimeFrames);
        const std::string at = "formation " + std::to_string(index) + ": ";
        char text[80];
        if (cartridge.battleType != static_cast<std::uint8_t>(port->battleType)) {
            std::snprintf(text, sizeof text, "the battle type byte: port %u cartridge %u\n",
                          static_cast<unsigned>(port->battleType), static_cast<unsigned>(cartridge.battleType));
            run.differences += at + text;
        }
        if (cartridge.pincerSides[0] != port->pincerSides[0].bits || cartridge.pincerSides[1] != port->pincerSides[1].bits) {
            std::snprintf(text, sizeof text, "the pincer's sides: port %02X %02X cartridge %02X %02X\n",
                          port->pincerSides[0].bits, port->pincerSides[1].bits, cartridge.pincerSides[0],
                          cartridge.pincerSides[1]);
            run.differences += at + text;
        }
        if (cartridge.facings != cartridge::detail::maskOf(port->facingRight)) {
            std::snprintf(text, sizeof text, "the facings: port %04X cartridge %04X\n",
                          cartridge::detail::maskOf(port->facingRight), cartridge.facings);
            run.differences += at + text;
        }
    }
    return run;
}

TEST_F(PincerSidesTest, EveryFormationThatAllowsAPincerLaysItsSidesAsThePortDoes) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const auto began = std::chrono::steady_clock::now();
    TypeRun run;
    trace::runOnLoop([&] { run = runOver(image(), content(), battle::BattleType::Pincer); });
    EXPECT_EQ(run.differences, "");
    EXPECT_GT(run.formations, 0);
    EXPECT_EQ(run.drawn, run.formations) << "every formation that allows a pincer draws one for some play clock value";
    RecordProperty("formations", run.formations);
    RecordProperty("seconds", static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(
                                                   std::chrono::steady_clock::now() - began)
                                                   .count()));
}

TEST_F(PincerSidesTest, EveryFormationThatAllowsASideAttackFacesThePartyAsThePortDoes) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const auto began = std::chrono::steady_clock::now();
    TypeRun run;
    trace::runOnLoop([&] { run = runOver(image(), content(), battle::BattleType::Side); });
    EXPECT_EQ(run.differences, "");
    EXPECT_GT(run.formations, 0);
    EXPECT_EQ(run.drawn, run.formations) << "every formation that allows a side attack draws one for some play clock value";
    RecordProperty("formations", run.formations);
    RecordProperty("seconds", static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(
                                                   std::chrono::steady_clock::now() - began)
                                                   .count()));
}

}  // namespace
}  // namespace ostinato::test
