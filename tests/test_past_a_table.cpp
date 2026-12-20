// Which battles can reach a jump past a table (battle/past_a_table.h): a seat no record holds, a record's esper byte
// past the espers, or a record's command row past the command bodies; and no other.

#include <gtest/gtest.h>

#include <cstdint>

#include "battle/battle_hooks.h"
#include "battle/battle_sim.h"
#include "battle/command_executor.h"
#include "battle/past_a_table.h"
#include "battle_test_support.h"
#include "ostinato/equipped_esper.h"
#include "party_test_support.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;
using battle::BattleState;

// A battle with Lobo started for Terra and Locke, seated from their records.
class JumpsArePossible : public ::testing::Test {
protected:
    JumpsArePossible()
        : executor_(hooks_, blankMonsterNames(), noMonsterSprites()),
          battle_(startAt(), battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE}).party, {},
                  blankMonsterNames(), noMonsterSprites(), executor_) {}

    static battle::BattleStart startAt() {
        battle::BattleStart start;
        start.formation = FormationRef::of(FormationId::LOBO);
        return start;
    }

    BattleState& state() { return battle_.state(); }

private:
    battle::BattleHooks hooks_;
    battle::CommandExecutor executor_;
    battle::BattleSim battle_;
};

TEST_F(JumpsArePossible, ABattleWithNoneCannot) {
    ASSERT_TRUE(state().at(BattlerSlot::character(0)).record);
    EXPECT_FALSE(battle::jumpsArePossible(state()));
}

TEST_F(JumpsArePossible, ASeatNoRecordHoldsCan) {
    state().at(BattlerSlot::character(1)).record.reset();
    EXPECT_TRUE(battle::jumpsArePossible(state()));
}

TEST_F(JumpsArePossible, AnEsperBytePastTheEspersCan) {
    // A record the battle does not seat counts as well: a final battle's next stage can seat it.
    state().party.characters[5].esper = EquippedEsper::fromByte(27);
    EXPECT_TRUE(battle::jumpsArePossible(state()));
    state().party.characters[5].esper = EquippedEsper::fromByte(26);
    EXPECT_FALSE(battle::jumpsArePossible(state()));
    state().party.characters[5].esper = EquippedEsper::fromByte(127);
    EXPECT_TRUE(battle::jumpsArePossible(state()));
    state().party.characters[5].esper = EquippedEsper::fromByte(128);
    EXPECT_FALSE(battle::jumpsArePossible(state()));
}

TEST_F(JumpsArePossible, ACommandRowPastTheTableCan) {
    state().party.characters[0].commands[3] = static_cast<BattleCommandId>(battle::kCommandTableRows);
    EXPECT_TRUE(battle::jumpsArePossible(state()));
    state().party.characters[0].commands[3] = static_cast<BattleCommandId>(battle::kCommandTableRows - 1);
    EXPECT_FALSE(battle::jumpsArePossible(state()));
    state().party.characters[0].commands[3] = static_cast<BattleCommandId>(0x7F);
    EXPECT_TRUE(battle::jumpsArePossible(state()));
    state().party.characters[0].commands[3] = BattleCommandId::NONE;
    EXPECT_FALSE(battle::jumpsArePossible(state()));
}

}  // namespace
}  // namespace ostinato::test
