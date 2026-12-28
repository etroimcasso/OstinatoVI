// The attack frame: Fight's swings, the MP a spell costs, Runic, Air Anchor, a weapon's spell, the
// name shown, a monster's special attack, the critical hit, the hit-in-the-back steps, what a hit
// target records, and the executor that runs it all. Behaviors and their sources:
// docs/contracts/battle_commands.md § The attack frame.

#include <gtest/gtest.h>

#include <optional>
#include <variant>
#include <vector>

#include "battle/attack.h"
#include "battle/battle_hooks.h"
#include "battle/battle_layout.h"
#include "battle/command_executor.h"
#include "battle/commands.h"
#include "battle/targeting.h"
#include "battle_test_support.h"
#include "data/attack_properties.h"
#include "data/monster_properties.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "ostinato/status_id.h"

namespace ostinato::test {
namespace {

using battle::AttackAnimation;
using battle::AttackInFlight;
using battle::BattlerSet;
using battle::BattlerSlot;
using battle::BattleScriptBuilder;
using battle::BattleScriptCommand;
using battle::BattleState;
using battle::CommandAction;

const BattlerSlot kTerra = BattlerSlot::character(0);
const BattlerSlot kLocke = BattlerSlot::character(1);
const BattlerSlot kGuard = BattlerSlot::monster(0);
const BattlerSlot kSoldier = BattlerSlot::monster(1);

// A party member armed in both hands and a battle where every blow lands.
BattleState armedBattle(std::uint8_t shieldHandPower = 40) {
    BattleState state = makeAimableBattle();
    battle::Battler& terra = state.at(kTerra);
    terra.vigor = 60;
    terra.level = 10;
    terra.weaponHand = battle::Hand{.item = ItemId::DIRK, .battlePower = 50, .hitRate = 255};
    terra.shieldHand = battle::Hand{.item = ItemId::FIRE_ROD, .battlePower = shieldHandPower, .hitRate = 255};
    state.at(kGuard).weaponHand = battle::Hand{.battlePower = 30, .hitRate = 255};
    return state;
}

std::vector<AttackAnimation> animations(const std::vector<BattleScriptCommand>& script) {
    std::vector<AttackAnimation> found;
    for (const BattleScriptCommand& command : script) {
        if (const auto* animation = std::get_if<AttackAnimation>(&command)) {
            found.push_back(*animation);
        }
    }
    return found;
}

template <typename T>
int countOf(const std::vector<BattleScriptCommand>& script) {
    int n = 0;
    for (const BattleScriptCommand& command : script) {
        n += std::holds_alternative<T>(command) ? 1 : 0;
    }
    return n;
}

std::vector<BattleScriptCommand> fight(BattleState& state, battle::AttackHooks& hooks, BattlerSlot actor,
                                       BattlerSet targets, BattleCommandId command = BattleCommandId::FIGHT) {
    AttackInFlight attack = battle::startAttack(CommandAction{.command = command, .targets = targets});
    BattleScriptBuilder script;
    battle::fightAttack(state, hooks, script, attack, actor);
    return script.take();
}

// A spell cast by `caster`, set up as the Magic command sets it up.
std::vector<BattleScriptCommand> cast(BattleState& state, battle::AttackHooks& hooks, BattlerSlot caster,
                                      AttackId spell, BattlerSet targets, std::uint8_t mpCost = 0,
                                      void (*adjust)(AttackInFlight&) = nullptr) {
    AttackInFlight attack = battle::startAttack(
        CommandAction{.command = BattleCommandId::MAGIC, .attack = spell, .targets = targets, .mpCost = mpCost});
    battle::initTargeting(attack, BattleCommandId::MAGIC, spell);
    attack.record.flags2.set(AttackFlag2::UNDODGEABLE);
    if (adjust != nullptr) {
        adjust(attack);
    }
    BattleScriptBuilder script;
    battle::runAttack(state, hooks, script, attack, caster);
    return script.take();
}

// --- Fight -----------------------------------------------------------------------------------

TEST(AttackFrame, FightSwingsTheWeaponHandThenTheShieldHand) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    rngWhere(state, {any, atLeast(8), any, atLeast(8)});
    const auto swings = animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard)));
    ASSERT_EQ(swings.size(), 2u);
    EXPECT_EQ(swings[0].what, (std::variant<BattleCommandId, battle::SpecialAnimation>{BattleCommandId::FIGHT}));
    EXPECT_FALSE(swings[0].offHand);
    EXPECT_EQ(swings[0].secondary, static_cast<std::uint8_t>(ItemId::DIRK) + 1);
    EXPECT_TRUE(swings[1].offHand);
    EXPECT_EQ(swings[1].secondary, static_cast<std::uint8_t>(ItemId::FIRE_ROD) + 1);
    EXPECT_EQ(swings[0].params.attacker, kTerra);
    EXPECT_EQ(swings[0].params.targetsHit, BattlerSet::of(kGuard));
}

TEST(AttackFrame, AHandWithNoPowerMakesNoSwing) {
    BattleState state = armedBattle(0);
    battle::AttackHooks hooks;
    EXPECT_EQ(animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard))).size(), 1u);
}

TEST(AttackFrame, AMonsterSwingsOnce) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    const auto swings = animations(fight(state, hooks, kGuard, BattlerSet::of(kTerra)));
    ASSERT_EQ(swings.size(), 1u);
    EXPECT_TRUE(swings[0].params.attackerIsMonster);
}

TEST(AttackFrame, AnOfferingMakesEightBlowsThatAreNeverCritical) {
    BattleState state = armedBattle();
    state.at(kTerra).relicEffects4.set(RelicEffect4::FIGHT_TO_X_FIGHT);
    battle::AttackHooks hooks;
    const auto swings = animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard)));
    ASSERT_EQ(swings.size(), 8u);
    for (const AttackAnimation& swing : swings) {
        EXPECT_FALSE(swing.params.criticalFlash);
    }
}

TEST(AttackFrame, CaptureIsAFightThatSteals) {
    BattleState state = armedBattle(0);
    RecordingHooks hooks;
    fight(state, hooks, kTerra, BattlerSet::of(kGuard), BattleCommandId::CAPTURE);
    ASSERT_EQ(hooks.effectsAtBaseDamage.size(), 1u);
    EXPECT_EQ(hooks.effectsAtBaseDamage[0], battle::SpecialEffect::of(battle::CommandEffect::Steal));
}

TEST(AttackFrame, TheFirstSwingMayReAimAndTheSecondMayNot) {
    BattleState state = armedBattle();
    RecordingHooks hooks;
    fight(state, hooks, kTerra, BattlerSet::of(kGuard));
    ASSERT_EQ(hooks.rulesAtBaseDamage.size(), 2u);
    EXPECT_FALSE(hooks.rulesAtBaseDamage[0].keepTargetsThatAreGone);
    EXPECT_TRUE(hooks.rulesAtBaseDamage[1].keepTargetsThatAreGone);
}

TEST(AttackFrame, ABlowWithNoTargetLeftIsAimedAgain) {
    BattleState state = armedBattle(0);
    state.at(kGuard).status.set(StatusId::DEAD);
    battle::AttackHooks hooks;
    const auto swings = animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard)));
    ASSERT_EQ(swings.size(), 1u);
    EXPECT_EQ(swings[0].params.targets, BattlerSet::of(kSoldier));
}

// --- the critical hit --------------------------------------------------------------------------

TEST(AttackFrame, OneBlowInThirtyTwoIsCritical) {
    BattleState state = armedBattle(0);
    RecordingHooks hooks;
    const auto exactly = [](int n) { return [n](std::uint8_t r) { return r == n; }; };
    rngWhere(state, {any, exactly(7)});
    const auto critical = animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard)));
    ASSERT_EQ(critical.size(), 1u);
    EXPECT_TRUE(critical[0].params.criticalFlash);
    EXPECT_EQ(hooks.multipliers.back(), 2);

    rngWhere(state, {any, exactly(8)});
    const auto plain = animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard)));
    EXPECT_FALSE(plain[0].params.criticalFlash);
    EXPECT_EQ(hooks.multipliers.back(), 0);
}

TEST(AttackFrame, ABlowAtTheAttackersOwnSideIsNeverCritical) {
    BattleState state = armedBattle(0);
    battle::AttackHooks hooks;
    const std::uint8_t before = state.rng.position();
    fight(state, hooks, kTerra, BattlerSet::of(kLocke));
    EXPECT_EQ(state.rng.position(), static_cast<std::uint8_t>(before + 1));  // the pick, no roll
}

TEST(AttackFrame, AnImpWithTheImpCriticalAlwaysLandsOne) {
    BattleState state = armedBattle();
    state.at(kGuard).impCritical = true;
    state.at(kGuard).status.set(StatusId::IMP);
    battle::AttackHooks hooks;
    const auto swings = animations(fight(state, hooks, kGuard, BattlerSet::of(kTerra)));
    ASSERT_EQ(swings.size(), 1u);
    EXPECT_TRUE(swings[0].params.criticalFlash);
}

TEST(AttackFrame, AnImpMonsterWithoutItHitsWithPowerOne) {
    BattleState state = armedBattle();
    state.at(kGuard).status.set(StatusId::IMP);
    AttackInFlight attack;
    battle::loadWeaponAttack(state, attack, kGuard, false);
    EXPECT_EQ(attack.record.power, 1);
    state.at(kGuard).impCritical = true;
    battle::loadWeaponAttack(state, attack, kGuard, false);
    EXPECT_EQ(attack.record.power, 30);
}

// --- MP ------------------------------------------------------------------------------------------

TEST(AttackFrame, AMutedCastersSpellFizzles) {
    BattleState state = armedBattle();
    state.at(kTerra).mp = 50;
    state.at(kTerra).status.set(StatusId::SILENCE);
    battle::AttackHooks hooks;
    const auto script = cast(state, hooks, kTerra, AttackId::FIRE, BattlerSet::of(kGuard), 4);
    ASSERT_EQ(script.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<battle::PoseReset>(script[0]));
    EXPECT_EQ(std::get<battle::PoseReset>(script[0]).battler, kTerra);
    EXPECT_EQ(state.at(kTerra).mp, 50);
}

TEST(AttackFrame, AMutedMonstersQueuedSpellFizzlesWithTheTargetsBeingMadeCleared) {
    // ExecAttack :8070-8076 clears $B8-$B9 for the AI's queued command, and the fizzle (:8077-8093)
    // leaves before the final store (:8106-8107) writes them again.
    BattleState state = armedBattle();
    state.at(kGuard).mp = 50;
    state.at(kGuard).status.set(StatusId::SILENCE);
    state.targetsBeingMade = battle::TargetsBeingMade{.characters = 0x05, .monsters = 0x21};
    battle::AttackHooks hooks;
    const auto script = cast(state, hooks, kGuard, AttackId::FIRE, BattlerSet::of(kTerra), 4,
                             [](AttackInFlight& attack) { attack.queuedCommand = battle::kRouletteCommand; });
    ASSERT_EQ(countOf<battle::PoseReset>(script), 1);
    EXPECT_EQ(state.targetsBeingMade, (battle::TargetsBeingMade{}));
}

TEST(AttackFrame, AnImpFizzlesUnlessItCastsImp) {
    BattleState state = armedBattle();
    state.at(kTerra).mp = 50;
    state.at(kTerra).status.set(StatusId::IMP);
    battle::AttackHooks hooks;
    EXPECT_EQ(countOf<battle::PoseReset>(cast(state, hooks, kTerra, AttackId::FIRE, BattlerSet::of(kGuard), 4)), 1);
    const auto imp = cast(state, hooks, kTerra, AttackId::IMP, BattlerSet::of(kGuard), 4);
    EXPECT_EQ(countOf<battle::PoseReset>(imp), 0);
    EXPECT_EQ(animations(imp).size(), 1u);
}

TEST(AttackFrame, NotEnoughMpShowsTheMessageAndNothingElse) {
    BattleState state = armedBattle();
    state.at(kGuard).mp = 2;
    RecordingHooks hooks;
    const auto script = cast(state, hooks, kGuard, AttackId::FIRE, BattlerSet::of(kTerra), 4);
    const auto shown = animations(script);
    ASSERT_EQ(shown.size(), 1u);
    EXPECT_EQ(shown[0].what, (std::variant<BattleCommandId, battle::SpecialAnimation>{battle::kNothingShown}));
    EXPECT_TRUE(shown[0].params.targets.empty());
    EXPECT_EQ(countOf<battle::BattleMessage>(script), 1);
    EXPECT_TRUE(hooks.damaged.empty());
    EXPECT_EQ(state.at(kGuard).mp, 2);
}

TEST(AttackFrame, PaidMpRefreshesTheCastersSpells) {
    BattleState state = armedBattle();
    state.at(kTerra).mp = 10;
    battle::AttackHooks hooks;
    cast(state, hooks, kTerra, AttackId::FIRE, BattlerSet::of(kGuard), 4);
    EXPECT_EQ(state.at(kTerra).mp, 6);
    EXPECT_TRUE(state.at(kTerra).pendingUpdates.enabledMagic);
}

// --- Runic, Air Anchor, the weapon's spell -------------------------------------------------------

TEST(AttackFrame, RunicDrawsInASpellAndShowsItsOwnAnimationFirst) {
    ASSERT_TRUE(getAttackProperties(AttackId::FIRE).flags1.has(AttackFlag1::ENABLE_RUNIC));
    BattleState state = armedBattle();
    state.at(kLocke).triggers.runic = true;
    state.at(kGuard).mp = 50;
    RecordingHooks hooks;
    const auto script = cast(state, hooks, kGuard, AttackId::FIRE, BattlerSet::of(kTerra));
    const auto shown = animations(script);
    ASSERT_EQ(shown.size(), 2u);
    EXPECT_EQ(shown[0].what,
              (std::variant<BattleCommandId, battle::SpecialAnimation>{battle::SpecialAnimation::RunicAbsorbsSpell}));
    EXPECT_EQ(shown[1].params.targets, BattlerSet::of(kLocke));
    EXPECT_FALSE(state.at(kLocke).triggers.runic);
}

TEST(AttackFrame, ASleepingRunicUserLosesRunicWithoutDrawingTheSpellIn) {
    BattleState state = armedBattle();
    state.at(kLocke).triggers.runic = true;
    state.at(kLocke).status.set(StatusId::SLEEP);
    battle::AttackHooks hooks;
    const auto shown = animations(cast(state, hooks, kGuard, AttackId::FIRE, BattlerSet::of(kTerra)));
    ASSERT_EQ(shown.size(), 1u);
    EXPECT_EQ(shown[0].params.targets, BattlerSet::of(kTerra));
    EXPECT_FALSE(state.at(kLocke).triggers.runic);
}

TEST(AttackFrame, RunicRestoresTheCostSharedBetweenTheAbsorbers) {
    BattleState state = armedBattle();
    state.at(kTerra).triggers.runic = true;
    state.at(kLocke).triggers.runic = true;
    struct Power : battle::AttackHooks {
        int power = -1;
        bool restoresMp = false;
        void baseDamage(BattleState&, AttackInFlight& attack, BattlerSlot) override {
            power = attack.record.power;
            restoresMp = attack.record.flags1.has(AttackFlag1::AFFECT_MP) &&
                         attack.record.flags2.has(AttackFlag2::RESTORE_HP_MP);
        }
    } hooks;
    cast(state, hooks, kGuard, AttackId::FIRE, BattlerSet::of(kTerra), 0,
         [](AttackInFlight& attack) { attack.record.mpCost = 9; });
    EXPECT_EQ(hooks.power, 4);
    EXPECT_TRUE(hooks.restoresMp);
}

TEST(AttackFrame, AnAirAnchoredAttackerIsSetToDie) {
    BattleState state = armedBattle(0);
    state.at(kTerra).airAnchored = true;
    battle::AttackHooks hooks;
    fight(state, hooks, kTerra, BattlerSet::of(kGuard));
    EXPECT_FALSE(state.at(kTerra).airAnchored);
    EXPECT_TRUE(state.at(kTerra).statusesToSet.has(StatusId::DEAD));
}

TEST(AttackFrame, AWeaponCastsItsSpellOneTimeInFour) {
    BattleState state = armedBattle(0);
    state.at(kTerra).weaponHand.spellCast = ItemSpellCast::of(AttackId::FIRE, SpellCastMode::RANDOM_ON_ATTACK);
    battle::AttackHooks hooks;
    rngWhere(state, {any, atLeast(8), below(0x40)});
    const auto shown = animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard)));
    ASSERT_EQ(shown.size(), 2u);
    EXPECT_EQ(shown[1].what, (std::variant<BattleCommandId, battle::SpecialAnimation>{BattleCommandId::MAGIC}));
    EXPECT_EQ(shown[1].attack, AttackId::FIRE);
    EXPECT_EQ(shown[1].params.targets, BattlerSet::of(kGuard));

    rngWhere(state, {any, atLeast(8), atLeast(0x40)});
    EXPECT_EQ(animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard))).size(), 1u);
}

// --- names and monsters' special attacks ---------------------------------------------------------

TEST(AttackFrame, TheNameIsShownOncePerCommand) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    AttackInFlight attack = battle::startAttack(CommandAction{.command = BattleCommandId::FIGHT,
                                                              .targets = BattlerSet::of(kGuard)});
    attack.scratch.nameKind = battle::AttackNameKind::Command;
    BattleScriptBuilder script;
    battle::fightAttack(state, hooks, script, attack, kTerra);
    const auto commands = script.take();
    EXPECT_EQ(countOf<battle::CommandNameShown>(commands), 1);
    EXPECT_TRUE(std::holds_alternative<battle::CommandNameShown>(commands.front()));
}

TEST(AttackFrame, AMonstersSpecialAttackShowsItsNameAndItsBand) {
    BattleState state = armedBattle();
    battle::Battler& guard = state.at(kGuard);
    guard.monster = MonsterId{7};
    guard.fightsAs = MonsterId{7};
    guard.specialAttack = MonsterSpecialAttack::damageBoost(2);
    guard.specialAttackAnimation = MonsterAttackAnimation::WING;
    RecordingHooks hooks;
    AttackInFlight attack = battle::startAttack(CommandAction{.command = BattleCommandId::FIGHT,
                                                              .attack = AttackId::SPECIAL,
                                                              .targets = BattlerSet::of(kTerra)});
    BattleScriptBuilder script;
    battle::fightAttack(state, hooks, script, attack, kGuard);
    const auto commands = script.take();
    ASSERT_TRUE(std::holds_alternative<battle::MonsterSpecialAttackNameShown>(commands.front()));
    EXPECT_EQ(std::get<battle::MonsterSpecialAttackNameShown>(commands.front()).monster, MonsterId{7});
    const auto shown = animations(commands);
    ASSERT_EQ(shown.size(), 1u);
    EXPECT_TRUE(shown[0].params.monsterAttack);
    EXPECT_EQ(shown[0].secondary, static_cast<std::uint8_t>(MonsterAttackAnimation::WING));
    // Band step 2, plus the one the band's compare carries in.
    EXPECT_EQ(hooks.multipliers.back(), 3);
}

// A party member no monster's record has loaded makes the Special attack with the special attack the
// battle's start leaves it (InitBattle :6061-6067, CalcAttackEffect :8185-8235): no damage, cannot be
// dodged, Reflect lifted, named for no monster (ShowAttackName_06 :8742-8748). The Sealed Gate's Kefka
// makes it.
BattleState specialAttackBattle() {
    BattleState state = armedBattle(0);
    state.at(kTerra).weaponHand.hitRate = 200;
    // Magic block evades a physical hit (the hit check), so this guard evades every hit that can be dodged.
    // It holds Reflect, so an attack that deals no damage has a status to take off it and is not a miss.
    state.at(kGuard).magicBlockFactor = 1;
    state.at(kGuard).status.set(StatusId::REFLECT);
    return state;
}

std::vector<BattleScriptCommand> fightWith(BattleState& state, AttackId attack) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    return executor.execute(state, kTerra,
                            battle::Action{CommandAction{.command = BattleCommandId::FIGHT,
                                                         .attack = attack,
                                                         .targets = BattlerSet::of(kGuard)}});
}

TEST(AttackFrame, ASpecialWithNoMonsterDealsNoDamageAndCannotBeDodged) {
    BattleState plain = specialAttackBattle();
    ASSERT_TRUE(animations(fightWith(plain, AttackId::NONE))[0].params.targetsHit.empty());

    BattleState state = specialAttackBattle();
    const auto script = fightWith(state, AttackId::SPECIAL);
    EXPECT_EQ(animations(script)[0].params.targetsHit, BattlerSet::of(kGuard));
    EXPECT_EQ(state.at(kGuard).hp, 100);
}

TEST(AttackFrame, ASpecialWithNoMonsterLiftsReflect) {
    BattleState state = specialAttackBattle();
    fightWith(state, AttackId::SPECIAL);
    EXPECT_FALSE(state.at(kGuard).status.has(StatusId::REFLECT));
}

TEST(AttackFrame, ASpecialWithNoMonsterIsNamedForNone) {
    BattleState state = specialAttackBattle();
    const auto script = fightWith(state, AttackId::SPECIAL);
    ASSERT_TRUE(std::holds_alternative<battle::MonsterSpecialAttackNameShown>(script.front()));
    EXPECT_EQ(std::get<battle::MonsterSpecialAttackNameShown>(script.front()).monster, std::nullopt);
}

TEST(AttackFrame, ARagingMembersSpecialIsTheRageMonstersAfterTheRageEnds) {
    BattleState state = specialAttackBattle();
    battle::Battler& terra = state.at(kTerra);
    terra.fightsAs = MonsterId::LOBO;
    battle::setRage(state, kTerra);
    terra.status.clear(StatusId::RAGE);
    const auto script = fightWith(state, AttackId::SPECIAL);
    EXPECT_EQ(state.at(kTerra).specialAttack.packed, getMonsterProperties(MonsterId::LOBO).specialAttack.packed);
    ASSERT_TRUE(std::holds_alternative<battle::MonsterSpecialAttackNameShown>(script.front()));
    EXPECT_EQ(std::get<battle::MonsterSpecialAttackNameShown>(script.front()).monster, MonsterId::LOBO);
}

TEST(AttackFrame, AnImpsSpecialIsAPlainFight) {
    // An Imp's Special loads no special attack and shows no name (_c2299f :6930-6934).
    BattleState state = armedBattle(0);
    state.at(kTerra).status.set(StatusId::IMP);
    const auto script = fightWith(state, AttackId::SPECIAL);
    EXPECT_EQ(countOf<battle::MonsterSpecialAttackNameShown>(script), 0);
    EXPECT_LT(state.at(kGuard).hp, 100);
}

TEST(AttackFrame, JokerDoomIsAimedExactlyAndCannotBeDodged) {
    BattleState state = armedBattle();
    state.aiUntargetable.add(kGuard);
    battle::AttackHooks hooks;
    const auto script = cast(state, hooks, kTerra, AttackId::FIRE, BattlerSet::of(kGuard), 0,
                             [](AttackInFlight& attack) {
                                 attack.scratch.nameKind = battle::AttackNameKind::JokerDoom;
                                 attack.targeting = Targeting::of(TargetFlags::INIT_ALL);
                             });
    ASSERT_TRUE(std::holds_alternative<battle::AttackNameShown>(script.front()));
    EXPECT_EQ(std::get<battle::AttackNameShown>(script.front()).attack, battle::kJokerDoomName);
    EXPECT_EQ(animations(script)[0].params.targetsHit, BattlerSet::of(kGuard));
}

TEST(AttackFrame, StragoLearnsALoreHeSeesAndDoesNotKnow) {
    ASSERT_TRUE(getAttackProperties(AttackId::AQUA_RAKE).flags1.has(AttackFlag1::LEARNABLE_LORE));
    const auto lore = static_cast<std::size_t>(static_cast<int>(AttackId::AQUA_RAKE) -
                                               static_cast<int>(AttackId::CONDEMNED));
    BattleState state = armedBattle();
    state.at(kLocke).actor = CharacterPropId::STRAGO;
    battle::AttackHooks hooks;
    cast(state, hooks, kGuard, AttackId::AQUA_RAKE, BattlerSet::of(kTerra));
    EXPECT_TRUE(state.loresLearned.test(lore));

    BattleState knows = armedBattle();
    knows.at(kLocke).actor = CharacterPropId::STRAGO;
    knows.party.loresKnown.set(lore);
    cast(knows, hooks, kGuard, AttackId::AQUA_RAKE, BattlerSet::of(kTerra));
    EXPECT_FALSE(knows.loresLearned.test(lore));

    BattleState asleep = armedBattle();
    asleep.at(kLocke).actor = CharacterPropId::STRAGO;
    asleep.at(kLocke).status.set(StatusId::SLEEP);
    cast(asleep, hooks, kGuard, AttackId::AQUA_RAKE, BattlerSet::of(kTerra));
    EXPECT_FALSE(asleep.loresLearned.test(lore));
}

TEST(AttackFrame, AMonstersAttackMayShowAMessageNamedAfterIt) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    const auto script = cast(state, hooks, kGuard, AttackId::FIRE, BattlerSet::of(kTerra), 0,
                             [](AttackInFlight& attack) { attack.record.misc.set(AttackMiscFlag::SHOW_ATTACK_MESSAGE); });
    ASSERT_TRUE(std::holds_alternative<battle::BattleMessage>(script.back()));
    EXPECT_EQ(std::get<battle::BattleMessage>(script.back()).message, static_cast<std::uint8_t>(AttackId::FIRE));
}

// --- damage steps --------------------------------------------------------------------------------

TEST(AttackFrame, DamageIsHalvedAcrossTwoTargetsAndFromTheBackRow) {
    BattleState state = armedBattle(0);
    RecordingHooks hooks;
    hooks.baseDamageValue = 100;
    cast(state, hooks, kTerra, AttackId::FIRE, BattlerSet::of(kGuard) | BattlerSet::of(kSoldier), 0,
         [](AttackInFlight& attack) { attack.targeting = Targeting::of(TargetFlags::INIT_ALL); });
    EXPECT_EQ(hooks.damageAtScale.back(), 50);

    state.at(kTerra).backRow = true;
    rngWhere(state, {any, atLeast(8)});
    fight(state, hooks, kTerra, BattlerSet::of(kGuard));
    EXPECT_EQ(hooks.damageAtScale.back(), 50);
    state.at(kTerra).weaponHand.weaponFlags.set(WeaponFlags::BACK_ROW);
    rngWhere(state, {any, atLeast(8)});
    fight(state, hooks, kTerra, BattlerSet::of(kGuard));
    EXPECT_EQ(hooks.damageAtScale.back(), 100);
}

// R. Polarity's animation walks every party member it was aimed at to the other row in the picture
// (InitAnim btlgfx_main.asm:25747-25767, script 411's $80/$54 :30661-30673), and its effect turns the
// battle's row of each target it hit (TargetEffect_2b battle_main.asm:9280-9285).
TEST(AttackFrame, RPolarityWalksThePartyMembersItWasAimedAtToTheOtherRow) {
    BattleState state = armedBattle();
    battle::layOutParty(state);
    state.at(kGuard).mp = 50;
    const battle::PartyPlace terraFront = state.at(kTerra).partyPlace;
    battle::BattleHooks hooks;
    const auto script = cast(state, hooks, kGuard, AttackId::R_POLARITY,
                             BattlerSet::of(kTerra) | BattlerSet::of(kLocke), 20);
    ASSERT_EQ(animations(script).size(), 1u);
    for (const BattlerSlot member : {kTerra, kLocke}) {
        EXPECT_TRUE(state.at(member).backRow) << member.position();
        EXPECT_TRUE(state.at(member).backRowShown) << member.position();
    }
    EXPECT_NE(state.at(kTerra).partyPlace, terraFront);
    EXPECT_EQ(state.at(kTerra).center, battle::partyMemberCenter(state.at(kTerra).partyPlace));
}

TEST(AttackFrame, RPolarityWithoutTheMpWalksNoOne) {
    BattleState state = armedBattle();
    battle::layOutParty(state);
    state.at(kGuard).mp = 2;
    battle::BattleHooks hooks;
    cast(state, hooks, kGuard, AttackId::R_POLARITY, BattlerSet::of(kTerra) | BattlerSet::of(kLocke), 20);
    for (const BattlerSlot member : {kTerra, kLocke}) {
        EXPECT_FALSE(state.at(member).backRow) << member.position();
        EXPECT_FALSE(state.at(member).backRowShown) << member.position();
    }
}

TEST(AttackFrame, MorphAndBerserkRaiseTheMultiplier) {
    BattleState state = armedBattle(0);
    state.at(kTerra).status.set(StatusId::MORPH);
    state.at(kTerra).status.set(StatusId::BERSERK);
    RecordingHooks hooks;
    rngWhere(state, {any, atLeast(8)});
    fight(state, hooks, kTerra, BattlerSet::of(kGuard));
    EXPECT_EQ(hooks.multipliers.back(), 3);
}

TEST(AttackFrame, EachTargetHitInTheBackAddsAStepForTheRest) {
    BattleState state = armedBattle(0);
    state.battleType = battle::BattleType::Side;
    state.facingRight = BattlerSet::of(kTerra) | BattlerSet::of(kGuard) | BattlerSet::of(kSoldier);
    RecordingHooks hooks;
    AttackInFlight attack = battle::startAttack(CommandAction{
        .command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard) | BattlerSet::of(kSoldier)});
    BattleScriptBuilder script;
    battle::initTargeting(attack, BattleCommandId::FIGHT, AttackId{});
    attack.targeting = Targeting::of(TargetFlags::INIT_ALL);
    attack.record.traits.set(AttackTrait::PHYSICAL);
    attack.record.flags2.set(AttackFlag2::UNDODGEABLE);
    battle::resolveAttack(state, hooks, script, attack, kTerra);
    // Monster 1 is taken first, then monster 0: one step, then two.
    EXPECT_EQ(hooks.damaged, (std::vector<BattlerSlot>{kSoldier, kGuard}));
    EXPECT_EQ(hooks.multipliersAtTargetDamage, (std::vector<int>{1, 2}));
}

TEST(HitInTheBack, OnlyInASideOrPincerAttackAndOnlyByBlows) {
    BattleState state = makeAimableBattle();
    state.facingRight = BattlerSet::of(kTerra) | BattlerSet::of(kGuard);
    AttackInFlight blowAttack;
    blowAttack.record.traits.set(AttackTrait::PHYSICAL);
    EXPECT_TRUE(battle::hitInTheBack(state, blowAttack, kTerra).empty());
    state.battleType = battle::BattleType::Side;
    const BattlerSet facingSame = battle::hitInTheBack(state, blowAttack, kTerra);
    EXPECT_TRUE(facingSame.has(kGuard));
    EXPECT_FALSE(facingSame.has(kSoldier));
    AttackInFlight spellAttack;
    EXPECT_TRUE(battle::hitInTheBack(state, spellAttack, kTerra).empty());
    state.battleType = battle::BattleType::Pincer;
    EXPECT_EQ(battle::hitInTheBack(state, blowAttack, kGuard), BattlerSet::of(kTerra));
}

// --- what a hit target records -------------------------------------------------------------------

TEST(RecordLastHit, ATargetRecordsTheBlowAndIsMarkedToAnswerIt) {
    BattleState state = makeAimableBattle();
    AttackInFlight attack;
    attack.queuedCommand = BattleCommandId::MAGIC;
    attack.scratch.lastSpell = AttackId::FIRE;
    attack.record.element = ElementSet{0x01};
    battle::recordLastHit(state, attack, kTerra, kGuard);
    const battle::Battler& guard = state.at(kGuard);
    EXPECT_EQ(guard.lastAttacker, kTerra);
    EXPECT_TRUE(guard.retaliationPending);
    ASSERT_TRUE(guard.lastHit.command && guard.lastHit.spell && guard.lastHit.element);
    EXPECT_EQ(guard.lastHit.command->with, BattleCommandId::MAGIC);
    EXPECT_EQ(guard.lastHit.spell->with, AttackId::FIRE);
    EXPECT_EQ(guard.lastHit.spell->by, kTerra);
    EXPECT_EQ(guard.lastHit.element->with.bits, 0x01);
    EXPECT_FALSE(guard.lastHit.item);
}

TEST(RecordLastHit, ATargetAlreadyWaitingToAnswerTakesTheNewAttackerOnHeads) {
    BattleState state = makeAimableBattle();
    AttackInFlight attack;
    battle::recordLastHit(state, attack, kTerra, kGuard);
    rngWhere(state, {tails});
    battle::recordLastHit(state, attack, kLocke, kGuard);
    EXPECT_EQ(state.at(kGuard).lastAttacker, kTerra);
    rngWhere(state, {heads});
    battle::recordLastHit(state, attack, kLocke, kGuard);
    EXPECT_EQ(state.at(kGuard).lastAttacker, kLocke);
}

TEST(AttackFrame, ZingersPreyIsNotHurt) {
    BattleState state = armedBattle(0);
    state.heldByZinger = kGuard;
    RecordingHooks hooks;
    fight(state, hooks, kTerra, BattlerSet::of(kGuard));
    EXPECT_TRUE(hooks.damaged.empty());
}

TEST(AttackFrame, ATargetTheEffectMissesTakesNoDamage) {
    BattleState state = armedBattle(0);
    RecordingHooks hooks;
    hooks.missesEffect = [](BattlerSlot) { return true; };
    const auto shown = animations(fight(state, hooks, kTerra, BattlerSet::of(kGuard)));
    EXPECT_EQ(hooks.effects, (std::vector<BattlerSlot>{kGuard}));
    EXPECT_TRUE(hooks.damaged.empty());
    EXPECT_TRUE(shown[0].params.targetsHit.empty());
}

TEST(AttackFrame, TheCommandsEarlierTargetsGatherEveryAttacksTargets) {
    BattleState state = makeAimableBattle();
    AttackInFlight attack;
    attack.targets = BattlerSet::of(kGuard);
    battle::rememberTargets(state, attack);
    attack.targets = BattlerSet::of(kSoldier);
    battle::rememberTargets(state, attack);
    EXPECT_EQ(attack.scratch.earlierTargets, BattlerSet::of(kGuard) | BattlerSet::of(kSoldier));
    EXPECT_EQ(attack.scratch.currentTargets, BattlerSet::of(kSoldier));
    attack.scratch.randomizeTargets = true;
    attack.targets = BattlerSet::of(kTerra);
    battle::rememberTargets(state, attack);
    EXPECT_EQ(attack.targets, BattlerSet::of(kSoldier));
    // The targets taken back are the targets being made (_setupoldtarget :9074-9075).
    EXPECT_EQ(state.targetsBeingMade, (battle::TargetsBeingMade{.characters = 0, .monsters = BattlerSet::of(kSoldier).monsters.bits}));
}

TEST(AttackFrame, DamageModificationOffStillRemembersTheTargets) {
    // Item and GP Rain turn damage modification off and keep their own targets.
    BattleState state = makeAimableBattle();
    AttackInFlight attack;
    attack.scratch.damageModification = false;
    attack.targets = BattlerSet::of(kGuard);
    battle::rememberTargets(state, attack);
    EXPECT_EQ(attack.targets, BattlerSet::of(kGuard));
    EXPECT_EQ(attack.scratch.currentTargets, BattlerSet::of(kGuard));
}

// Inside an attack the targets being made are the attack's live targets: the aim writes them (ChooseTarget from
// CalcAttackEffect :8152), so an action a target effect makes stores the targets as aimed. A single-target Scan cast
// at two monsters reports on the one the aim picked.
TEST(AttackFrame, AScanMadeInsideTheAttackStoresTheTargetsAsAimed) {
    BattleState state = armedBattle();
    state.targetsBeingMade = battle::TargetsBeingMade{.characters = 0x05, .monsters = 0x21};
    battle::BattleHooks hooks;
    cast(state, hooks, kTerra, AttackId::SCAN, BattlerSet::of(kGuard) | BattlerSet::of(kSoldier));
    ASSERT_EQ(state.immediateActions.size(), 1u);
    const auto& scan = std::get<battle::ScanAction>(state.immediateActions.front());
    const BattlerSet picked = BattlerSet::of(scan.target);
    EXPECT_TRUE(scan.target == kGuard || scan.target == kSoldier);
    EXPECT_EQ(scan.targetsStored, (battle::TargetsBeingMade{.characters = 0, .monsters = picked.monsters.bits}));
    EXPECT_EQ(state.targetsBeingMade, (battle::TargetsBeingMade{.characters = 0, .monsters = picked.monsters.bits}));
}

TEST(AttackFrame, TheAimLeavesTheAttacksTargetsAsTheTargetsBeingMade) {
    BattleState state = armedBattle(0);
    state.targetsBeingMade = battle::TargetsBeingMade{.characters = 0x05, .monsters = 0x21};
    RecordingHooks hooks;
    AttackInFlight attack = battle::startAttack(CommandAction{
        .command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard) | BattlerSet::of(kSoldier)});
    BattleScriptBuilder script;
    battle::initTargeting(attack, BattleCommandId::FIGHT, AttackId{});
    attack.targeting = Targeting::of(TargetFlags::INIT_ALL);
    attack.record.traits.set(AttackTrait::PHYSICAL);
    attack.record.flags2.set(AttackFlag2::UNDODGEABLE);
    battle::resolveAttack(state, hooks, script, attack, kTerra);
    EXPECT_EQ(attack.targets, BattlerSet::of(kGuard) | BattlerSet::of(kSoldier));
    EXPECT_EQ(state.targetsBeingMade,
              (battle::TargetsBeingMade{.characters = 0, .monsters = attack.targets.monsters.bits}));
}

TEST(AttackFrame, AnAttackShownPastTheCommandsIsASpecialAnimation) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    AttackInFlight attack = battle::startAttack(CommandAction{.targets = BattlerSet::of(kGuard)});
    battle::initTargeting(attack, BattleCommandId::FIGHT, AttackId{});
    attack.command = static_cast<BattleCommandId>(battle::SpecialAnimation::UmaroTackle);
    BattleScriptBuilder script;
    battle::resolveAttack(state, hooks, script, attack, kTerra);
    const auto shown = animations(script.take());
    ASSERT_EQ(shown.size(), 1u);
    EXPECT_EQ(shown[0].what,
              (std::variant<BattleCommandId, battle::SpecialAnimation>{battle::SpecialAnimation::UmaroTackle}));
}

// --- a Launcher's or Super Ball's hits still to come ---------------------------------------------

TEST(AttackFrame, HitsLeftStandingStopALaterCommandsAttackBeforeItsHitCheck) {
    // Hits a Launcher could not make are the battle's: a later command's attack stops after its
    // attacker effect — no hit check, no animation, nothing worked out on any target — and the count
    // is still there afterwards.
    BattleState state = armedBattle(0);
    state.extraHits = 3;
    RecordingHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    const auto script = executor.execute(
        state, kTerra, battle::Action{CommandAction{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard)}});
    EXPECT_TRUE(animations(script).empty());
    EXPECT_TRUE(hooks.effects.empty());
    EXPECT_TRUE(hooks.damaged.empty());
    EXPECT_EQ(state.extraHits, 3);
}

TEST(AttackFrame, OnceABounceUsesTheHitsUpALaterCommandRunsAsUsual) {
    BattleState state = armedBattle(0);
    state.extraHits = 1;
    RecordingHooks hooks;
    AttackInFlight launcher = battle::startAttack(CommandAction{.command = BattleCommandId::MAGIC});
    launcher.params.reflectedOff = BattlerSet::of(kTerra);
    BattleScriptBuilder bounce;
    battle::resolveReflectedAttack(state, hooks, bounce, launcher, kTerra);
    EXPECT_FALSE(state.extraHits);

    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    const auto script = executor.execute(
        state, kTerra, battle::Action{CommandAction{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard)}});
    EXPECT_EQ(animations(script).size(), 1u);
}

// --- the executor --------------------------------------------------------------------------------

TEST(CommandExecutor, FightRunsAndReportsItsBlow) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    const auto script = executor.execute(
        state, kTerra, battle::Action{CommandAction{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard)}});
    EXPECT_EQ(animations(script).size(), 2u);
    EXPECT_TRUE(state.lastAttackPhysical);
    EXPECT_EQ(state.scratch.finalTargets, BattlerSet::of(kGuard));
}

// Mimic remembers the targets the command's attacks were last aimed at ($3A30): ExecCmd clears them as
// every command starts (InitGfxScript :3093, :6346) and each attack's aiming sets them (_c23865
// :9068-9081, from CalcAttackEffect :8160) — so a spell an Imp cannot cast, which fizzles before any
// attack is aimed, leaves none (SaveForMimic :357-358).
TEST(CommandExecutor, ASpellAnImpCannotCastLeavesMimicNoTargets) {
    BattleState state = armedBattle();
    state.at(kTerra).status.set(StatusId::IMP);
    state.at(kTerra).mp = 50;
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    executor.execute(state, kTerra,
                     battle::Action{CommandAction{.command = BattleCommandId::MAGIC,
                                                  .attack = AttackId::FIRE,
                                                  .targets = BattlerSet::of(kGuard),
                                                  .mpCost = 4}});
    EXPECT_TRUE(state.scratch.finalTargets.empty());
}

TEST(CommandExecutor, AnActionThatMakesNoAttackKeepsTheLastAttacksPhysicalFlag) {
    // $11A2 bit 0 is the attack record's, loaded only by InitTarget (:6452-6480); the pose reset runs no
    // InitTarget (Cmd_2c :13373-13379), so CheckRetal reads the attack's before it (:12567-12569).
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    executor.execute(state, kTerra,
                     battle::Action{CommandAction{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard)}});
    ASSERT_TRUE(state.lastAttackPhysical);
    executor.execute(state, std::nullopt, battle::Action{battle::ResetBattlePose{.character = kTerra}});
    EXPECT_TRUE(state.lastAttackPhysical);
}

// Queuing a command aims it, and aiming loads its record: CalcCmdDelay runs InitTarget for every command
// below $1E (:621-622, :637), and InitTarget loads the record into $11A0 (LoadMagicProp :6550) — so the
// last attack's physical flag is the queued command's from then on, whether or not it already has targets.
TEST(CommandExecutor, AQueuedFightLoadsTheBattleRecordsPhysicalFlag) {
    BattleState state = armedBattle();
    state.lastAttackPhysical = false;
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    CommandAction fight{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard)};
    executor.aim(state, kTerra, fight);
    EXPECT_TRUE(state.lastAttackPhysical);
}

TEST(CommandExecutor, AQueuedSpellLoadsTheSpellsRecord) {
    BattleState state = armedBattle();
    state.lastAttackPhysical = true;
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    CommandAction fire{.command = BattleCommandId::MAGIC, .attack = AttackId::FIRE};
    executor.aim(state, kTerra, fire);
    EXPECT_FALSE(state.lastAttackPhysical);
    EXPECT_FALSE(fire.targets.empty()) << "a command queued with no targets is still aimed";
}

// A battler's pending actions are aimed in turn (:517-533), so the last one's record stays.
TEST(CommandExecutor, TheLastOfTwoPendingActionsLeavesItsRecord) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    CommandAction fight{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard)};
    CommandAction fire{.command = BattleCommandId::MAGIC, .attack = AttackId::FIRE, .targets = BattlerSet::of(kGuard)};
    executor.aim(state, kTerra, fight);
    executor.aim(state, kTerra, fire);
    EXPECT_FALSE(state.lastAttackPhysical);
    executor.aim(state, kTerra, fire);
    executor.aim(state, kTerra, fight);
    EXPECT_TRUE(state.lastAttackPhysical);
}

// An item used as itself is aimed by its own targeting and loads no record (InitTarget_01 :6525-6527).
TEST(CommandExecutor, AQueuedItemUsedAsItselfLoadsNoRecord) {
    BattleState state = armedBattle();
    state.lastAttackPhysical = true;
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    CommandAction potion{.command = BattleCommandId::ITEM, .attack = static_cast<AttackId>(ItemId::POTION),
                         .targets = BattlerSet::of(kTerra)};
    executor.aim(state, kTerra, potion);
    EXPECT_TRUE(state.lastAttackPhysical);
}

TEST(CommandExecutor, ACommandWithNoBodyShowsNothing) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    EXPECT_TRUE(executor.execute(state, kTerra, battle::Action{CommandAction{.command = BattleCommandId::MIMIC}}).empty());
    EXPECT_TRUE(executor.execute(state, std::nullopt, battle::Action{battle::NoAction{}}).empty());
}

TEST(CommandExecutor, ACommandChosenWithoutTargetsIsAimed) {
    BattleState state = armedBattle();
    battle::AttackHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    CommandAction command{.command = BattleCommandId::FIGHT};
    executor.aim(state, kTerra, command);
    EXPECT_EQ(command.targets.count(), 1);
    EXPECT_TRUE(command.targets.charactersOnly().empty());

    CommandAction given{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kSoldier)};
    executor.aim(state, kTerra, given);
    EXPECT_EQ(given.targets, BattlerSet::of(kSoldier));
}

}  // namespace
}  // namespace ostinato::test
