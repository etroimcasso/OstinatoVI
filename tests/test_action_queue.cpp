// The lines battlers wait in, and adding and removing their actions. The expected values come
// from docs/contracts/battle_core.md, which cites the line of the original each one is read from.

#include <gtest/gtest.h>

#include <cstdint>
#include <variant>

#include "battle/action_queue.h"
#include "battle/actions.h"
#include "battle_test_support.h"
#include "battle/attack.h"
#include "data/ai_script_bytes.h"
#include "data/attack_properties.h"
#include "data/battle_commands.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;
using battle::BattleState;
using battle::CommandAction;

const BattlerSlot kHero = BattlerSlot::character(0);
const BattlerSlot kMonster = BattlerSlot::monster(0);

TEST(BattlerQueue, FirstInFirstOut) {
    battle::BattlerQueue queue;
    queue.push(BattlerSlot::monster(1));
    queue.push(kHero);
    queue.push(BattlerSlot::monster(1));
    EXPECT_EQ(queue.size(), 3u);
    EXPECT_EQ(queue.pop(), BattlerSlot::monster(1));
    EXPECT_EQ(queue.pop(), kHero);
    EXPECT_EQ(queue.pop(), BattlerSlot::monster(1));
    EXPECT_FALSE(queue.pop().has_value());
}

TEST(BattlerQueue, EraseTakesTheBattlerOutEverywhere) {
    // RemoveAllActions, :1583-1591, and QuetzEffect, :1788-1796, blank every entry for the battler.
    battle::BattlerQueue queue;
    queue.push(kMonster);
    queue.push(kHero);
    queue.push(kMonster);
    queue.erase(kMonster);
    EXPECT_FALSE(queue.contains(kMonster));
    EXPECT_EQ(queue.size(), 1u);
    EXPECT_EQ(queue.pop(), kHero);
}

TEST(AddAction, ActionsWaitInTheOrderTheyWereAdded) {
    // CreateNormalAction / CreateAction, :12928-12964: each new entry goes at the end of the chain.
    BattleState state = makeBattle();
    battle::addAction(state, kHero, CommandAction{.command = BattleCommandId::FIGHT});
    battle::addAction(state, kHero, CommandAction{.command = BattleCommandId::DEF});
    ASSERT_EQ(state.at(kHero).actions.size(), 2u);
    EXPECT_EQ(std::get<CommandAction>(state.at(kHero).actions[0]).command, BattleCommandId::FIGHT);
    EXPECT_EQ(std::get<CommandAction>(state.at(kHero).actions[1]).command, BattleCommandId::DEF);
    battle::removeAction(state, kHero);
    EXPECT_EQ(std::get<CommandAction>(state.at(kHero).actions[0]).command, BattleCommandId::DEF);
}

TEST(AddAction, AFirstCounterattackJoinsTheCounterLine) {
    // CreateRetalAction, :12910-12922: only a battler with nothing waiting joins the line.
    BattleState state = makeBattle();
    battle::addCounterAction(state, kMonster, battle::AiTurn{});
    battle::addCounterAction(state, kMonster, battle::AiTurn{});
    EXPECT_EQ(state.at(kMonster).counterActions.size(), 2u);
    EXPECT_EQ(state.counterQueue.size(), 1u);
}

TEST(AddAction, DefaultGoesToTheCounterListDuringACounterattack) {
    // CreateDefaultAction, :12900-12904.
    BattleState state = makeBattle();
    battle::addActionOrCounter(state, kMonster, battle::AiTurn{});
    EXPECT_EQ(state.at(kMonster).actions.size(), 1u);
    state.counterattackRunning = true;
    battle::addActionOrCounter(state, kMonster, battle::AiTurn{});
    EXPECT_EQ(state.at(kMonster).counterActions.size(), 1u);
}

TEST(AddAction, ImmediateActionsRunInTheOrderAdded) {
    // CreateImmediateAction, :12881-12894: a second one chains behind the first.
    BattleState state = makeBattle();
    battle::addImmediateAction(state, battle::PartyEscape{});
    battle::addImmediateAction(state, battle::ResetBattlePose{.character = kHero});
    ASSERT_EQ(state.immediateActions.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<battle::PartyEscape>(state.immediateActions[0]));
    EXPECT_TRUE(std::holds_alternative<battle::ResetBattlePose>(state.immediateActions[1]));
}

TEST(MpCost, MonstersPayTheSpellsBaseCost) {
    // GetMPCost, :13004-13009: a monster's spell costs MagicProp's MP byte.
    BattleState state = makeBattle();
    const CommandAction fire{.command = BattleCommandId::MAGIC, .attack = AttackId::FIRE};
    EXPECT_EQ(battle::commandMpCost(state, kMonster, fire), getAttackProperties(AttackId::FIRE).mpCost);
    EXPECT_GT(getAttackProperties(AttackId::FIRE).mpCost, 0);
    const CommandAction fight{.command = BattleCommandId::FIGHT, .attack = AttackId::FIRE};
    EXPECT_EQ(battle::commandMpCost(state, kMonster, fight), 0);
}

TEST(MpCost, PartyMembersPayWhatTheirSpellListSays) {
    // :12987-13003: the character's own list, byte 3 of the spell's entry; a spell not there is free.
    BattleState state = makeBattle();
    state.at(kHero).spells.magic[0] = battle::SpellListEntry{.spell = AttackId::FIRE, .mpCost = 2};
    for (BattleCommandId command :
         {BattleCommandId::MAGIC, BattleCommandId::X_MAGIC, BattleCommandId::LORE, BattleCommandId::SUMMON}) {
        EXPECT_EQ(battle::commandMpCost(state, kHero, CommandAction{.command = command, .attack = AttackId::FIRE}),
                  2);
    }
    EXPECT_EQ(battle::commandMpCost(state, kHero, CommandAction{.command = BattleCommandId::MAGIC,
                                                                 .attack = AttackId::ICE}),
              0);
}

TEST(MpCost, ASummonCostsWhatTheEquippedEsperDoes) {
    // :12993-13002 with InitSpellList :14052-14054: an esper's spell-list place is the list's first
    // entry, the equipped esper's, whichever esper the attack names. With no esper equipped the start
    // leaves that entry as its fill (ValidateSpellList :14217-14220), whose cost byte is 255.
    BattleState state = makeBattle();
    state.at(kHero).spells.esper = EsperId::SHIVA;
    state.at(kHero).spells.summon = battle::SpellListEntry{.spell = AttackId::SHIVA, .mpCost = 17};
    EXPECT_EQ(battle::commandMpCost(state, kHero, CommandAction{.command = BattleCommandId::SUMMON,
                                                                 .attack = AttackId::SHIVA}),
              17);
    EXPECT_EQ(battle::commandMpCost(state, kHero, CommandAction{.command = BattleCommandId::SUMMON,
                                                                 .attack = AttackId::RAMUH}),
              17);
    state.at(kHero).spells.esper.reset();
    EXPECT_EQ(battle::commandMpCost(state, kHero, CommandAction{.command = BattleCommandId::SUMMON,
                                                                 .attack = AttackId::SHIVA}),
              255);
}

TEST(MpCost, AnActionMimicAddsIsFreeAndTheMarkIsUsedOnce) {
    // :12975-12977: the mark is taken by the next action created, whatever it is.
    BattleState state = makeBattle();
    state.at(kHero).spells.magic[0] = battle::SpellListEntry{.spell = AttackId::FIRE, .mpCost = 2};
    const CommandAction fire{.command = BattleCommandId::MAGIC, .attack = AttackId::FIRE};
    state.mimicking = true;
    battle::addAction(state, kHero, fire);
    EXPECT_EQ(std::get<CommandAction>(state.at(kHero).actions.back()).mpCost, 0);
    EXPECT_FALSE(state.mimicking);
    battle::addAction(state, kHero, fire);
    EXPECT_EQ(std::get<CommandAction>(state.at(kHero).actions.back()).mpCost, 2);
    state.mimicking = true;
    battle::addImmediateAction(state, battle::PartyEscape{});
    EXPECT_FALSE(state.mimicking);
}

TEST(AdvanceWaitLength, EachCommandAddsItsWaitUpTo254) {
    // CalcCmdDelay, :614-647: the command's wait adds to the current one, capped at 254; an
    // unset wait (255) plus anything is 254.
    BattleState state = makeBattle();
    RecordingExecutor executor;
    CommandAction fight{.command = BattleCommandId::FIGHT};
    state.at(kHero).advanceWait = 0;
    battle::addAdvanceWait(state, executor, kHero, fight);
    EXPECT_EQ(state.at(kHero).advanceWait, commandAdvanceWait(BattleCommandId::FIGHT));
    EXPECT_EQ(commandAdvanceWait(BattleCommandId::FIGHT), 16);
    battle::addAdvanceWait(state, executor, kHero, fight);
    EXPECT_EQ(state.at(kHero).advanceWait, 32);
    state.at(kHero).advanceWait = 250;
    battle::addAdvanceWait(state, executor, kHero, fight);
    EXPECT_EQ(state.at(kHero).advanceWait, 254);
    state.at(kHero).advanceWait.reset();
    CommandAction item{.command = BattleCommandId::ITEM};
    ASSERT_EQ(commandAdvanceWait(BattleCommandId::ITEM), 16);
    battle::addAdvanceWait(state, executor, kHero, item);
    EXPECT_EQ(state.at(kHero).advanceWait, 254);
    EXPECT_EQ(executor.aimed.size(), 4u);
}

TEST(AdvanceWaitLength, ACommandPastTheMenusTakesNoWaitAndNoAim) {
    // CalcCmdDelay :621-622: a command of $1E or more returns before the wait and the aim.
    BattleState state = makeBattle();
    RecordingExecutor executor;
    state.at(kHero).advanceWait = 40;
    CommandAction past{.command = static_cast<BattleCommandId>(0x20)};
    battle::addAdvanceWait(state, executor, kHero, past);
    EXPECT_EQ(state.at(kHero).advanceWait, 40);
    EXPECT_TRUE(executor.aimed.empty());
}

TEST(AttackBeingMade, TheAimWritesTheCommandAndAttackEvenForACommandPastTheMenus) {
    // CalcCmdDelay :617-619 stores both bytes before its return at :621-622.
    BattleState state = makeBattle();
    RecordingExecutor executor;
    CommandAction past{.command = static_cast<BattleCommandId>(0x20), .attack = static_cast<AttackId>(0x41)};
    battle::addAdvanceWait(state, executor, kHero, past);
    EXPECT_EQ(state.commandBeingMade, static_cast<BattleCommandId>(0x20));
    EXPECT_EQ(state.attackBeingMade, 0x41);
}

TEST(AttackBeingMade, EveryAddedActionWritesItsStoredWord) {
    // CreateAction's and CreateImmediateAction's makers write $3A7A-$3A7B before the store (:12885-12886).
    BattleState state = makeBattle();
    battle::addAction(state, kHero, CommandAction{.command = BattleCommandId::MAGIC, .attack = AttackId::ICE});
    EXPECT_EQ(state.commandBeingMade, BattleCommandId::MAGIC);
    EXPECT_EQ(state.attackBeingMade, static_cast<std::uint8_t>(AttackId::ICE));
    battle::addCounterAction(state, kMonster, battle::DamageOverTime{.kind = battle::DamageOverTimeKind::Regen});
    EXPECT_EQ(state.commandBeingMade, battle::kDamageOverTimeCommand);
    EXPECT_EQ(state.attackBeingMade, 0x02);
    battle::addImmediateAction(state, battle::ScanAction{.target = BattlerSlot::monster(2)});
    EXPECT_EQ(state.commandBeingMade, battle::kScanCommand);
    EXPECT_EQ(state.attackBeingMade, 12);  // monster slot 2 is battler 6
}

TEST(AttackBeingMade, PalidorsJumpAtTheFrontWritesNothing) {
    // TargetEffect_13 :9217-9231 writes the place's word itself, never $3A7A.
    BattleState state = makeBattle();
    state.attackBeingMade = 0x33;
    battle::addActionAtFront(state, kHero, CommandAction{.command = BattleCommandId::JUMP});
    EXPECT_EQ(state.commandBeingMade, BattleCommandId::FIGHT);
    EXPECT_EQ(state.attackBeingMade, 0x33);
}

// --- the targets being made -------------------------------------------------------------------------

TEST(TargetsBeingMade, AnActionThatKnowsNoTargetsStoresTheOnesBeingMadeAndLeavesThem) {
    // A pose reset writes no $B8 (Cmd_2c :13373-13379): CreateAction stores the word as it stands (:12960-12961).
    BattleState state = makeBattle();
    const battle::TargetsBeingMade standing{.characters = 0x05, .monsters = 0x21};
    state.targetsBeingMade = standing;
    battle::addImmediateAction(state, battle::ResetBattlePose{.character = BattlerSlot::character(1)});
    EXPECT_EQ(std::get<battle::ResetBattlePose>(state.immediateActions[0]).targetsStored, standing);
    EXPECT_EQ(state.topActionSlot.targets.characters.bits, 0x05);
    EXPECT_EQ(state.topActionSlot.targets.monsters.bits, 0x21);
    EXPECT_EQ(state.targetsBeingMade, standing);
}

TEST(TargetsBeingMade, AnAddedCommandWritesItsTargetsAsTheOnesBeingMade) {
    // A command's maker writes its targets to $B8-$B9 before CreateAction stores them.
    BattleState state = makeBattle();
    state.targetsBeingMade = {.characters = 0x05, .monsters = 0x21};
    battle::addAction(state, kHero,
                      CommandAction{.command = BattleCommandId::FIGHT, .targets = battle::BattlerSet::of(BattlerSlot::monster(2))});
    EXPECT_EQ(state.targetsBeingMade, (battle::TargetsBeingMade{.characters = 0x00, .monsters = 0x04}));
}

TEST(TargetsBeingMade, ASpellNoOneCastStoresItsSpellOverTheMonstersByteBeingMade) {
    // CondemnDeath :15058-15060 writes the low byte alone; the high byte is the word's as it stood.
    BattleState state = makeBattle();
    state.targetsBeingMade = {.characters = 0x05, .monsters = 0x21};
    battle::addImmediateAction(state, battle::SpellWithoutCaster{.spell = AttackId::DOOM, .target = kHero});
    const auto& spell = std::get<battle::SpellWithoutCaster>(state.immediateActions[0]);
    EXPECT_EQ(spell.monstersByteStored, 0x21);
    EXPECT_EQ(state.targetsBeingMade,
              (battle::TargetsBeingMade{.characters = static_cast<std::uint8_t>(AttackId::DOOM), .monsters = 0x21}));
    EXPECT_EQ(state.topActionSlot.targets.monsters.bits, 0x21);
}

// The aim leaves the command's targets in $B8-$B9 as CalcCmdDelay returns (:640-644), whoever then
// stores them.
TEST(TargetsBeingMade, TheAimLeavesTheCommandsTargetsAsTheOnesBeingMade) {
    struct AimingExecutor : battle::NullExecutor {
        void aim(BattleState&, BattlerSlot, CommandAction& command) override {
            if (command.targets.empty()) {
                command.targets = battle::BattlerSet::of(BattlerSlot::monster(1));
            }
        }
    };
    BattleState state = makeBattle();
    AimingExecutor executor;
    state.targetsBeingMade = {.characters = 0x05, .monsters = 0x21};
    CommandAction unaimed{.command = BattleCommandId::FIGHT};
    battle::addAdvanceWait(state, executor, kHero, unaimed);
    EXPECT_EQ(state.targetsBeingMade, (battle::TargetsBeingMade{.characters = 0x00, .monsters = 0x02}));
    CommandAction aimed{.command = BattleCommandId::FIGHT, .targets = battle::BattlerSet::of(BattlerSlot::character(2))};
    battle::addAdvanceWait(state, executor, kHero, aimed);
    EXPECT_EQ(state.targetsBeingMade, (battle::TargetsBeingMade{.characters = 0x04, .monsters = 0x00}));
}

// --- what each action's place stores ----------------------------------------------------------------

TEST(StoredWord, ACommandStoresItsCommandAndAttack) {
    const battle::StoredWord word =
        battle::storedWord(CommandAction{.command = BattleCommandId::MAGIC, .attack = AttackId::ICE});
    EXPECT_EQ(word.command, BattleCommandId::MAGIC);
    EXPECT_EQ(word.attack, static_cast<std::uint8_t>(AttackId::ICE));
}

TEST(StoredWord, AnAiTurnStoresTheAttackItWasMadeWith) {
    // QueueAction :504-505, CheckRetal :12561-12562.
    const battle::StoredWord word = battle::storedWord(battle::AiTurn{.attack = 0x2C});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x1F));
    EXPECT_EQ(word.attack, 0x2C);
}

TEST(StoredWord, APoseResetStoresTwiceTheCharactersIndex) {
    // CancelAction :1595-1600: X, the character's offset.
    const battle::StoredWord word = battle::storedWord(battle::ResetBattlePose{.character = BattlerSlot::character(3)});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x2C));
    EXPECT_EQ(word.attack, 6);
}

TEST(StoredWord, ABattleMessageStoresTheMessage) {
    // InitBattle :6158-6161.
    const battle::StoredWord word = battle::storedWord(battle::BattleMessageAction{.message = 0x1B});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x25));
    EXPECT_EQ(word.attack, 0x1B);
}

TEST(StoredWord, ASpellNoOneCastStoresTwiceItsTargetsIndex) {
    // ReraiseEffect :1222-1225, NearFatalEffect :1630-1653, Doom :15060-15062.
    const battle::StoredWord word =
        battle::storedWord(battle::SpellWithoutCaster{.spell = AttackId::DOOM, .target = BattlerSlot::monster(1)});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x26));
    EXPECT_EQ(word.attack, 10);
}

TEST(StoredWord, ShowingOrHidingMonstersStoresHowTheyAreShown) {
    // :1255-1266, :9936-9937.
    const battle::StoredWord word = battle::storedWord(
        battle::MonsterVisibilityAction{.type = static_cast<MonsterEntranceType>(3)});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x24));
    EXPECT_EQ(word.attack, 3);
}

TEST(StoredWord, ScanStoresTwiceItsTargetsIndex) {
    // :9716-9718.
    const battle::StoredWord word = battle::storedWord(battle::ScanAction{.target = BattlerSlot::monster(0)});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x27));
    EXPECT_EQ(word.attack, 8);
}

TEST(StoredWord, DamageOverTimeStoresTheStatusBitThatSetItOff) {
    // rigenetimer :15000-15015.
    EXPECT_EQ(battle::storedWord(battle::DamageOverTime{.kind = battle::DamageOverTimeKind::Poison}).attack, 0x04);
    EXPECT_EQ(battle::storedWord(battle::DamageOverTime{.kind = battle::DamageOverTimeKind::Regen}).attack, 0x02);
    const battle::StoredWord sap = battle::storedWord(battle::DamageOverTime{.kind = battle::DamageOverTimeKind::Sap});
    EXPECT_EQ(sap.command, static_cast<BattleCommandId>(0x22));
    EXPECT_EQ(sap.attack, 0x40);
}

TEST(StoredWord, SeizesDrainStoresZero) {
    // :15025-15026: the word $002D.
    const battle::StoredWord word = battle::storedWord(battle::SeizeDrain{.seized = kHero});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x2D));
    EXPECT_EQ(word.attack, 0);
}

TEST(StoredWord, StatusTimersRunningOutStoreTwiceTheBattlersIndex) {
    // :14962.
    const battle::StoredWord word = battle::storedWord(battle::StatusTimersExpired{.battler = BattlerSlot::monster(5)});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x29));
    EXPECT_EQ(word.attack, 18);
}

TEST(StoredWord, AnEscapeAMemberSetOffStoresTwiceTheMembersIndex) {
    // actioncounter :2757-2766, CheckRunAway :15120-15132: X, the member's offset.
    const battle::StoredWord word = battle::storedWord(battle::PartyEscape{.member = BattlerSlot::character(3)});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x2A));
    EXPECT_EQ(word.attack, 6);
}

TEST(StoredWord, AnEscapeTheJobMakesStoresTheJobsOffset) {
    // DecCounters :14886-14891 leaves the job's table offset in X; CreateImmediateAction :12886 stores it.
    const battle::StoredWord word = battle::storedWord(battle::PartyEscape{});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x2A));
    EXPECT_EQ(word.attack, 0x0A);
}

TEST(StoredWord, AStoryEventStoresTheEvent) {
    // AICmd_f7 :4528-4531, _48c4 :12003-12006.
    const battle::StoredWord word = battle::storedWord(battle::BattleEventAction{.event = 11});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x23));
    EXPECT_EQ(word.attack, 11);
}

TEST(StoredWord, AMonsterAnimationStoresTheAnimation) {
    // AICmd_fa :4542-4545.
    const battle::StoredWord word =
        battle::storedWord(battle::MonsterAnimationAction{.animation = MonsterAnimation::MoveForwardSlowly});
    EXPECT_EQ(word.command, static_cast<BattleCommandId>(0x2B));
    EXPECT_EQ(word.attack, 2);
}

TEST(StoredWord, AScriptsOwnActionsStoreTheFirstByteAfterTheStepsCommand) {
    // AICmd_f2/f8/f9/fb :4510-4514: the step's first operand above the command.
    const battle::StoredWord dialog = battle::storedWord(battle::MonsterDialogAction{.dialog = 0x0123});
    EXPECT_EQ(dialog.command, static_cast<BattleCommandId>(0x21));
    EXPECT_EQ(dialog.attack, aiStepBytes(AiStep::dialog(0x0123))[1]);
    const battle::StoredWord variable = battle::storedWord(battle::BattleVariableAction{
        .variable = AiVariable::battle(3), .change = AiVariableChange::Add, .amount = 5});
    EXPECT_EQ(variable.command, static_cast<BattleCommandId>(0x2E));
    EXPECT_EQ(variable.attack,
              aiStepBytes(AiStep::addToVariable({.variable = AiVariable::battle(3), .amount = 5}))[1]);
}

TEST(RemoveAllActions, DropsTheChoicesButNotTheCounters) {
    // RemoveAllActions, :1579-1600.
    BattleState state = makeBattle();
    battle::Battler& hero = state.at(kHero);
    battle::addAction(state, kHero, CommandAction{});
    battle::addCounterAction(state, kHero, CommandAction{});
    state.advanceWaitQueue.push(kHero);
    hero.gauge.counter = 0x0040;
    hero.atbStopped = true;
    hero.inBattleMenu = true;
    hero.actionQueued = true;
    battle::removeAllActions(state, kHero);
    EXPECT_TRUE(hero.actions.empty());
    EXPECT_EQ(hero.counterActions.size(), 1u);
    EXPECT_FALSE(state.advanceWaitQueue.contains(kHero));
    EXPECT_EQ(hero.gauge.counter, 0xFF40);
    EXPECT_FALSE(hero.atbStopped);
    EXPECT_FALSE(hero.inBattleMenu);
    EXPECT_FALSE(hero.actionQueued);
    ASSERT_EQ(state.immediateActions.size(), 1u);
    EXPECT_EQ(std::get<battle::ResetBattlePose>(state.immediateActions[0]).character, kHero);
}

TEST(RemoveAllActions, AGaugeStillFillingIsLeftAlone) {
    BattleState state = makeBattle();
    state.at(kMonster).gauge.counter = 0x4000;
    state.at(kMonster).atbStopped = true;
    battle::removeAllActions(state, kMonster);
    EXPECT_EQ(state.at(kMonster).gauge.counter, 0x4000);
    EXPECT_TRUE(state.at(kMonster).atbStopped);
    EXPECT_TRUE(state.immediateActions.empty());  // only party members reset their pose
}

}  // namespace
}  // namespace ostinato::test
