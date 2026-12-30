// The battle as the picture reads it, read off a machine's cells (cartridge::shownBattleFrom()): a battle's state laid
// into the cells as the run kept in step lays it at a loop frame wait reads back as the port's own view of that state,
// field by field, for the fields the battle program keeps.

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/battle_hooks.h"
#include "battle/battle_sim.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/command_executor.h"
#include "battle/shown_battle.h"
#include "cartridge/calls.h"
#include "cartridge/lay/script_places.h"
#include "cartridge/lay/state_layer.h"
#include "cartridge/machine.h"
#include "cartridge/machine_cells.h"
#include "cartridge/read/shown_battle.h"
#include "oracle/damage_oracle.h"
#include "ostinato/formation_id.h"
#include "ostinato/status_id.h"
#include "party_test_support.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;

// A machine with nothing of a battle run on it: every escape hands back the stack pointer it was given.
class NoHooks final : public cartridge::MachineHooks {
public:
    std::uint16_t enterTheBattle(std::uint16_t stackPointer) override { return stackPointer; }
    void battleProgramBegan() override {}
    void loopResumed() override {}
    void reachedTheFrameWait() override {}
    std::uint16_t endTheStep(std::uint16_t stackPointer, bool) override { return stackPointer; }
    std::uint16_t leaveTheStep(std::uint16_t stackPointer) override { return stackPointer; }
    std::uint16_t graphicsCalled(const cartridge::GraphicsCall& call) override { return call.stackPointer; }
    std::uint16_t resetVectorReached(std::uint16_t stackPointer) override { return stackPointer; }
    void soundCalled(const cartridge::SoundCall&) override {}
};

// Every field the battle program keeps held away from what a started battle holds: a party member fighting for the
// other side, in the back row as the picture shows it and with a Morph meter and statuses; a monster whose name the
// list leaves out; the sets, the configuration and the statuses told to the presentation.
battle::BattleState aBattleWithEveryFieldSet(battle::BattleState state) {
    state.colosseum = true;
    state.battleType = battle::BattleType::Pincer;
    state.config.gaugeShown = false;
    state.party.config.messageSpeed = 4;
    battle::Battler& member = state.at(BattlerSlot::character(0));
    member.actsAsEnemy = true;
    member.backRowShown = true;
    member.morphGauge = 0x40;
    member.gauge.counter = 0x1234;
    member.hp = 123;
    member.maxHp = 456;
    member.status.set(StatusId::POISON);
    state.at(BattlerSlot::monster(0)).nameHidden = true;
    state.awayFromTheField.add(BattlerSlot::character(0));
    state.monstersFallen.add(BattlerSlot::monster(3));
    state.countedInBattle.remove(BattlerSlot::monster(4));
    state.statusesForThePresentation[2].set(StatusId::IMP);
    state.pastTheRecords.maxHpHighByteBelowTheFirst = 0xC0;
    return state;
}

TEST(CartridgeShownBattle, ALaidStateReadsBackAsThePortsView) {
    const IngestedCartridge cartridge = ingestVanilla();
    OSTINATO_REQUIRE_CARTRIDGE(cartridge);
    const assets::IngestedContent& content = *cartridge.content;
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, content.text, content.monsterSprites);
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    const battle::BattleSim sim(start, battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE}).party, {},
                                content.text, content.monsterSprites, executor);
    const battle::BattleState state = aBattleWithEveryFieldSet(sim.state());

    battle::ShownBattle read;
    trace::runOnLoop([&] {
        NoHooks noHooks;
        cartridge::Machine machine{assets::stripCopierHeader(cartridge.image), noHooks};
        machine.start();
        cartridge::MachineCells cells{machine};
        const cartridge::ScriptPlaces places{content.aiScriptPointers};
        cartridge::StateLayer layer{cells, places};
        layer.writeBattleState(state);
        layer.writePastTheRecords(state.pastTheRecords);
        read = cartridge::shownBattleFrom(machine, state.version, std::nullopt);
    });

    // The graphics program's own cells — the status window's lines and the background shown — are its own writes, not
    // the battle state's, and are laid by nothing here.
    battle::ShownBattle expected = battle::shownBattleOf(state);
    expected.hudLines = read.hudLines;
    expected.backgroundShown = read.backgroundShown;
    EXPECT_EQ(battle::shownBattleDifferences(read, expected), "");
}

}  // namespace
}  // namespace ostinato::test
