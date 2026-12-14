// The player's battle commands: each body's attack, name and animation, and what it changes.
// Behaviors and their sources: docs/contracts/battle_commands.md § The commands.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <variant>
#include <vector>

#include "battle/actions.h"
#include "battle/attack.h"
#include "battle/battle_layout.h"
#include "battle/battle_start.h"
#include "battle/command_executor.h"
#include "battle/commands.h"
#include "battle/party_setup.h"
#include "battle_test_support.h"
#include "data/attack_properties.h"
#include "data/battle_gfx_tables.h"
#include "data/battle_tables.h"
#include "data/monster_attacks.h"
#include "data/monster_properties.h"
#include "data/monster_special_anim.h"
#include "game/battle_switches.h"
#include "ostinato/item_effects.h"
#include "ostinato/monster_flags.h"

namespace ostinato::test {
namespace {

using battle::AttackAnimation;
using battle::AttackInFlight;
using battle::Battler;
using battle::BattlerSet;
using battle::BattlerSlot;
using battle::BattleScriptBuilder;
using battle::BattleScriptCommand;
using battle::BattleState;
using battle::CommandAction;
using battle::Hand;
using battle::SpecialAnimation;
using battle::SpecialEffect;

using Shown = std::variant<BattleCommandId, SpecialAnimation>;

const BattlerSlot kTerra = BattlerSlot::character(0);
const BattlerSlot kLocke = BattlerSlot::character(1);
const BattlerSlot kGuard = BattlerSlot::monster(0);
const BattlerSlot kSoldier = BattlerSlot::monster(1);

// Hooks that keep a copy of every attack as it is worked out, and let a test act as the special
// effect on a target.
struct AttackLog : battle::AttackHooks {
    std::vector<AttackInFlight> made;
    std::function<void(AttackInFlight&, BattlerSlot)> onTargetEffect;

    void baseDamage(BattleState&, AttackInFlight& attack, BattlerSlot) override { made.push_back(attack); }
    bool targetEffect(BattleState&, AttackInFlight& attack, BattlerSlot, BattlerSlot target,
                      BattleScriptBuilder&) override {
        if (onTargetEffect) {
            onTargetEffect(attack, target);
        }
        return false;
    }
};

// Terra and Locke against two monsters; everyone on the field, Terra armed in both hands.
BattleState commandBattle() {
    BattleState state = makeAimableBattle();
    Battler& terra = state.at(kTerra);
    terra.actor = CharacterPropId::TERRA;
    terra.level = 10;
    terra.vigor = 60;
    terra.magicPower = 40;
    terra.mp = 200;
    terra.weaponHand = Hand{.item = ItemId::DIRK, .battlePower = 50, .hitRate = 255};
    terra.shieldHand = Hand{.item = ItemId::FIRE_ROD, .battlePower = 40, .hitRate = 255};
    Battler& locke = state.at(kLocke);
    locke.actor = CharacterPropId::LOCKE;
    locke.weaponHand = Hand{.item = ItemId::DIRK, .battlePower = 40, .hitRate = 255};
    locke.shieldHand = Hand{.battlePower = 20, .hitRate = 255};
    state.at(kGuard).weaponHand = Hand{.battlePower = 30, .hitRate = 255};
    state.at(kGuard).monster = MonsterId{};
    return state;
}

std::vector<BattleScriptCommand> run(BattleState& state, battle::AttackHooks& hooks, BattlerSlot actor,
                                     CommandAction command) {
    AttackInFlight attack = battle::startAttack(command);
    BattleScriptBuilder script;
    battle::runCommand(state, hooks, script, attack, actor);
    return script.take();
}

AttackId asAttack(ItemId item) {
    return static_cast<AttackId>(static_cast<std::uint8_t>(item));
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
std::vector<T> allOf(const std::vector<BattleScriptCommand>& script) {
    std::vector<T> found;
    for (const BattleScriptCommand& command : script) {
        if (const auto* value = std::get_if<T>(&command)) {
            found.push_back(*value);
        }
    }
    return found;
}

std::vector<std::uint8_t> messages(const std::vector<BattleScriptCommand>& script) {
    std::vector<std::uint8_t> found;
    for (const battle::BattleMessage& message : allOf<battle::BattleMessage>(script)) {
        found.push_back(message.message);
    }
    return found;
}

bool lowNibbleClear(std::uint8_t r) { return (r & 0x0F) == 0; }

// The draw a row of Umaro's weights turns into: below(255).
std::function<bool(std::uint8_t)> umaroRoll(int lowest, int highest) {
    return [lowest, highest](std::uint8_t r) {
        const int roll = (r * 255) >> 8;
        return roll >= lowest && roll <= highest;
    };
}

// --- Fight: desperation attacks --------------------------------------------------------------

BattleState desperateBattle() {
    BattleState state = commandBattle();
    state.at(kTerra).status.set(StatusId::NEAR_FATAL);
    state.turnCounter = battle::kTimeUpdatesBeforeDesperation;
    return state;
}

const CommandAction kFightTheGuard{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(kGuard)};

TEST(Commands, ADesperationAttackReplacesTheFight) {
    BattleState state = desperateBattle();
    battle::AttackHooks hooks;
    rngWhere(state, {lowNibbleClear});
    const auto script = run(state, hooks, kTerra, kFightTheGuard);
    const auto shown = animations(script);
    ASSERT_EQ(shown.size(), 1u);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::MAGIC});
    EXPECT_EQ(shown[0].attack, AttackId::RIOT_BLADE);
    EXPECT_TRUE(shown[0].params.castingSwirl);
    ASSERT_EQ(allOf<battle::AttackNameShown>(script).size(), 1u);
    EXPECT_EQ(allOf<battle::AttackNameShown>(script)[0].attack, AttackId::RIOT_BLADE);
    EXPECT_TRUE(state.desperationUsed.has(kTerra));
}

TEST(Commands, ADesperationAttackNeedsEveryCondition) {
    const std::vector<std::function<void(BattleState&, CommandAction&)>> spoilers = {
        [](BattleState& s, CommandAction&) { s.turnCounter = battle::kTimeUpdatesBeforeDesperation - 1; },
        [](BattleState& s, CommandAction&) { s.at(kTerra).status.clear(StatusId::NEAR_FATAL); },
        [](BattleState& s, CommandAction&) { s.at(kTerra).status.set(StatusId::IMAGE); },
        [](BattleState& s, CommandAction&) { s.at(kTerra).status.set(StatusId::CONFUSE); },
        [](BattleState& s, CommandAction&) { s.at(kTerra).status.set(StatusId::ZOMBIE); },
        [](BattleState& s, CommandAction&) { s.at(kTerra).status.set(StatusId::INVISIBLE); },
        [](BattleState&, CommandAction& c) { c.targets = BattlerSet::of(kLocke); },
        [](BattleState& s, CommandAction&) { s.desperationUsed.add(kTerra); },
    };
    for (std::size_t i = 0; i < spoilers.size(); ++i) {
        BattleState state = desperateBattle();
        CommandAction fight = kFightTheGuard;
        spoilers[i](state, fight);
        rngWhere(state, {lowNibbleClear});
        battle::AttackHooks hooks;
        const auto shown = animations(run(state, hooks, kTerra, fight));
        ASSERT_FALSE(shown.empty()) << i;
        EXPECT_EQ(shown[0].what, Shown{BattleCommandId::FIGHT}) << i;
    }
}

TEST(Commands, ADesperationAttackComesOnADrawWithItsLowFourBitsClear) {
    BattleState state = desperateBattle();
    battle::AttackHooks hooks;
    rngWhere(state, {[](std::uint8_t r) { return (r & 0x0F) == 0x08; }});
    EXPECT_EQ(animations(run(state, hooks, kTerra, kFightTheGuard))[0].what, Shown{BattleCommandId::FIGHT});
    EXPECT_FALSE(state.desperationUsed.has(kTerra));

    BattleState other = desperateBattle();
    rngWhere(other, {[](std::uint8_t r) { return r != 0 && (r & 0x0F) == 0; }});
    EXPECT_EQ(animations(run(other, hooks, kTerra, kFightTheGuard))[0].what, Shown{BattleCommandId::MAGIC});
}

TEST(Commands, GauAndUmaroSpendTheirChanceButHaveNoDesperationAttack) {
    for (const CharacterPropId actor : {CharacterPropId::GAU, CharacterPropId::UMARO}) {
        BattleState state = desperateBattle();
        state.at(kTerra).actor = actor;
        rngWhere(state, {lowNibbleClear});
        battle::AttackHooks hooks;
        const auto shown = animations(run(state, hooks, kTerra, kFightTheGuard));
        ASSERT_FALSE(shown.empty());
        EXPECT_NE(shown[0].what, Shown{BattleCommandId::MAGIC});
        EXPECT_TRUE(state.desperationUsed.has(kTerra));
    }
}

TEST(Commands, GogoDesperationAttackIsXMeteo) {
    BattleState state = desperateBattle();
    state.at(kTerra).actor = CharacterPropId::GOGO;
    rngWhere(state, {lowNibbleClear});
    battle::AttackHooks hooks;
    EXPECT_EQ(animations(run(state, hooks, kTerra, kFightTheGuard))[0].attack, AttackId::X_METEO);
}

// The original works the attack out from the actor: $f0 plus Terra..Mog, one before for Gogo; Gau
// and Umaro are turned away before (battle_main.asm:3420-3428). The shipped table holds the same.
TEST(Commands, EachDesperationAttackIsTheActorsOwn) {
    for (int actor = 0; actor <= static_cast<int>(CharacterId::MOG); ++actor) {
        EXPECT_EQ(desperationAttack(static_cast<CharacterId>(actor)), static_cast<AttackId>(0xF0 + actor));
    }
    EXPECT_EQ(desperationAttack(CharacterId::GOGO), static_cast<AttackId>(0xF0 + 11));
    EXPECT_EQ(desperationAttack(CharacterId::GAU), AttackId::NONE);
    EXPECT_EQ(desperationAttack(CharacterId::UMARO), AttackId::NONE);
}

// --- Fight: Umaro ----------------------------------------------------------------------------

BattleState umaroBattle() {
    BattleState state = commandBattle();
    Battler& umaro = state.at(kTerra);
    umaro.actor = CharacterPropId::UMARO;
    umaro.level = 30;
    umaro.vigor = 90;
    umaro.weaponHand = Hand{.battlePower = 100, .hitRate = 255};
    umaro.shieldHand = Hand{.battlePower = 60, .hitRate = 255};
    return state;
}

std::set<Shown> umaroOutcomes(BattleState base) {
    std::set<Shown> seen;
    for (int seed = 0; seed < 256; ++seed) {
        BattleState state = base;
        state.rng = battle::BattleRng(static_cast<std::uint8_t>(seed));
        battle::AttackHooks hooks;
        const auto shown = animations(run(state, hooks, kTerra, kFightTheGuard));
        if (!shown.empty()) {
            seen.insert(shown[0].what);
        }
    }
    return seen;
}

TEST(Commands, UmaroWithoutRelicsFightsOrTackles) {
    EXPECT_EQ(umaroOutcomes(umaroBattle()),
              (std::set<Shown>{Shown{BattleCommandId::FIGHT}, Shown{SpecialAnimation::UmaroTackle}}));
}

TEST(Commands, TheBlizzardOrbAddsTheStormAndTheRageRingTheThrow) {
    BattleState state = umaroBattle();
    state.at(kTerra).relics = {ItemId::RAGE_RING, ItemId::BLIZZARD_ORB};
    EXPECT_EQ(umaroOutcomes(state),
              (std::set<Shown>{Shown{BattleCommandId::FIGHT}, Shown{SpecialAnimation::UmaroTackle},
                               Shown{BattleCommandId::MAGIC}, Shown{SpecialAnimation::UmaroThrow}}));
}

TEST(Commands, TheRageRingNeedsAnotherPartyMemberAlive) {
    BattleState state = umaroBattle();
    state.at(kTerra).relics = {ItemId::RAGE_RING, ItemId::EMPTY};
    state.alive.remove(kLocke);
    EXPECT_FALSE(umaroOutcomes(state).contains(Shown{SpecialAnimation::UmaroThrow}));
}

TEST(Commands, UmarosRelicsPickTheRowOfWeights) {
    // A roll of 100-150 is a Fight on the plain row (Fight below 159) and a tackle on the Rage
    // Ring's (Fight below 95, tackle below 159).
    BattleState plain = umaroBattle();
    rngWhere(plain, {umaroRoll(100, 150)});
    battle::AttackHooks hooks;
    EXPECT_EQ(animations(run(plain, hooks, kTerra, kFightTheGuard))[0].what, Shown{BattleCommandId::FIGHT});

    BattleState ringed = umaroBattle();
    ringed.at(kTerra).relics = {ItemId::RAGE_RING, ItemId::EMPTY};
    rngWhere(ringed, {umaroRoll(100, 150)});
    EXPECT_EQ(animations(run(ringed, hooks, kTerra, kFightTheGuard))[0].what, Shown{SpecialAnimation::UmaroTackle});
}

TEST(Commands, UmarosTackleHitsWithBothHandsUndodgeably) {
    BattleState state = umaroBattle();
    rngWhere(state, {umaroRoll(159, 254)});
    AttackLog log;
    run(state, log, kTerra, kFightTheGuard);
    ASSERT_EQ(log.made.size(), 1u);
    const AttackInFlight& tackle = log.made[0];
    EXPECT_EQ(tackle.command, static_cast<BattleCommandId>(SpecialAnimation::UmaroTackle));
    EXPECT_EQ(tackle.record.power, 160);
    EXPECT_EQ(tackle.attackerLevel, 30);
    EXPECT_EQ(tackle.attackerStat, 90);
    EXPECT_TRUE(tackle.record.traits.has(AttackTrait::IGNORE_DEFENSE));
    EXPECT_TRUE(tackle.record.flags2.has(AttackFlag2::UNDODGEABLE));
    EXPECT_TRUE(tackle.canBeCritical);
}

// A Rage Ring and a roll past the tackle's reach: Umaro throws.
BattleState throwingUmaro() {
    BattleState state = umaroBattle();
    state.at(kTerra).relics = {ItemId::RAGE_RING, ItemId::EMPTY};
    rngWhere(state, {umaroRoll(159, 254), any});
    return state;
}

MonsterId aFlier();

// Umaro raging as a flier and making his rage's `attack` (Battle or Special), which sends him to his
// own attacks as a Fight does.
const AttackInFlight& umaroUnderARage(BattleState& state, AttackLog& log, AttackId attack) {
    state.at(kTerra).fightsAs = aFlier();
    run(state, log, kTerra,
        CommandAction{.command = BattleCommandId::RAGE, .attack = attack, .targets = BattlerSet::of(kGuard)});
    EXPECT_EQ(log.made.size(), 1u);
    return log.made.front();
}

// Fire's record as an attack loads it.
AttackInFlight fireRecord() {
    AttackInFlight fire;
    battle::loadAttackRecord(fire, AttackId::FIRE);
    return fire;
}

// Under a Rage, a command that uses a spell, Umaro's tackle and throw are aimed with the attack the
// roll left behind, 0: Fire (InitUmaroAttack :3829-3841, _c2298a :6892-6909, InitTarget_02
// :6540-6542). The hit is a magic one, fire-elemental, with Umaro's own power, level and vigor, and
// the target is recorded as last hit by Fire.
TEST(Commands, UmarosTackleUnderARageIsMadeWithFiresRecord) {
    const AttackInFlight fire = fireRecord();
    for (const AttackId rageAttack : {AttackId::BATTLE, AttackId::SPECIAL}) {
        BattleState state = umaroBattle();
        rngWhere(state, {umaroRoll(159, 254)});
        AttackLog log;
        const AttackInFlight tackle = umaroUnderARage(state, log, rageAttack);
        EXPECT_EQ(tackle.command, static_cast<BattleCommandId>(SpecialAnimation::UmaroTackle));
        EXPECT_FALSE(tackle.record.traits.has(AttackTrait::PHYSICAL));
        EXPECT_TRUE(tackle.record.element.has(Element::FIRE));
        EXPECT_EQ(tackle.record.element.bits, fire.record.element.bits);
        EXPECT_TRUE(tackle.record.flags2.has(AttackFlag2::UNDODGEABLE));
        EXPECT_TRUE(tackle.record.traits.has(AttackTrait::IGNORE_DEFENSE));
        EXPECT_EQ(tackle.record.power, 160);
        EXPECT_EQ(tackle.attackerLevel, 30);
        EXPECT_EQ(tackle.attackerStat, 90);
        EXPECT_EQ(tackle.scratch.lastSpell, AttackId::FIRE);
        const auto& hitBy = state.at(kGuard).lastHit.spell;
        ASSERT_TRUE(hitBy);
        EXPECT_EQ(hitBy->with, AttackId::FIRE);
        EXPECT_EQ(hitBy->by, kTerra);
    }
}

TEST(Commands, UmarosThrowUnderARageIsMadeWithFiresRecord) {
    const AttackInFlight fire = fireRecord();
    BattleState state = throwingUmaro();
    AttackLog log;
    const AttackInFlight thrown = umaroUnderARage(state, log, AttackId::BATTLE);
    EXPECT_EQ(thrown.command, static_cast<BattleCommandId>(SpecialAnimation::UmaroThrow));
    EXPECT_FALSE(thrown.record.traits.has(AttackTrait::PHYSICAL));
    EXPECT_TRUE(thrown.record.element.has(Element::FIRE));
    EXPECT_EQ(thrown.record.element.bits, fire.record.element.bits);
    EXPECT_EQ(thrown.scratch.lastSpell, AttackId::FIRE);
}

// Under Fight, a command that uses no spell, the tackle is the Battle attack's whatever the roll left
// (InitTarget_00 :6548-6550), and no spell is recorded.
TEST(Commands, UmarosTackleUnderAFightKeepsTheBattleRecord) {
    BattleState state = umaroBattle();
    rngWhere(state, {umaroRoll(159, 254)});
    AttackLog log;
    run(state, log, kTerra, kFightTheGuard);
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_TRUE(log.made[0].record.traits.has(AttackTrait::PHYSICAL));
    EXPECT_FALSE(log.made[0].scratch.lastSpell);
    EXPECT_FALSE(state.at(kGuard).lastHit.spell);
}

TEST(Commands, UmaroThrowsTheSleepingAllyAndWakesIt) {
    BattleState state = throwingUmaro();
    const BattlerSlot edgar = BattlerSlot::character(2);
    state.at(edgar).present = true;
    state.alive.add(edgar);
    state.at(kLocke).status.set(StatusId::SLEEP);
    AttackLog log;
    const auto shown = animations(run(state, log, kTerra, kFightTheGuard));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(shown[0].what, Shown{SpecialAnimation::UmaroThrow});
    EXPECT_EQ(log.made[0].record.power, 40 + 20 + 160);
    EXPECT_TRUE(log.made[0].rules.excludeAttacker);
    EXPECT_FALSE(log.made[0].automaticCritical);
    EXPECT_TRUE(state.at(kLocke).statusesToClear.has(StatusId::SLEEP));
}

TEST(Commands, ThrowingMogIsACriticalHitAndAddsOne) {
    BattleState state = throwingUmaro();
    state.at(kLocke).actor = CharacterPropId::MOG;
    AttackLog log;
    run(state, log, kTerra, kFightTheGuard);
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_TRUE(log.made[0].automaticCritical);
    EXPECT_EQ(log.made[0].record.power, 40 + 20 + 1 + 160);
}

TEST(Commands, AnAllyAfterMogAlsoAddsOne) {
    BattleState state = throwingUmaro();
    state.at(kLocke).actor = CharacterPropId::GAU;
    AttackLog log;
    run(state, log, kTerra, kFightTheGuard);
    EXPECT_FALSE(log.made[0].automaticCritical);
    EXPECT_EQ(log.made[0].record.power, 40 + 20 + 1 + 160);
}

TEST(Commands, TheThrownPowerStopsAt255) {
    BattleState state = throwingUmaro();
    state.at(kLocke).weaponHand.battlePower = 200;
    state.at(kLocke).shieldHand.battlePower = 100;
    AttackLog log;
    run(state, log, kTerra, kFightTheGuard);
    EXPECT_EQ(log.made[0].record.power, 255);
}

// The throw is made by the ally thrown: the attack runs with it as the attacker (BitToTargetID
// :13438-13452 leaves it in Y, ExecAttack :3575), so it is shown making the throw and is the one the
// throw never reaches; Umaro may be.
TEST(Commands, TheThrownAllyMakesTheThrowAndIsNeverItsTarget) {
    BattleState state = throwingUmaro();
    battle::AttackHooks hooks;
    const CommandAction atTheParty{.command = BattleCommandId::FIGHT,
                                   .targets = BattlerSet::of(kTerra) | BattlerSet::of(kLocke)};
    const auto shown = animations(run(state, hooks, kTerra, atTheParty));
    ASSERT_FALSE(shown.empty());
    EXPECT_EQ(shown[0].what, Shown{SpecialAnimation::UmaroThrow});
    EXPECT_EQ(shown[0].params.attacker, kLocke);
    EXPECT_FALSE(shown[0].params.targets.has(kLocke));
    EXPECT_TRUE(shown[0].params.targets.has(kTerra));
}

TEST(Commands, AHiddenAllyIsNotThrownAndWithNoOneLeftUmaroTackles) {
    BattleState state = throwingUmaro();
    state.at(kLocke).status.set(StatusId::HIDE);
    battle::AttackHooks hooks;
    EXPECT_EQ(animations(run(state, hooks, kTerra, kFightTheGuard))[0].what, Shown{SpecialAnimation::UmaroTackle});
}

// --- Item, Throw and Tools -------------------------------------------------------------------

CommandAction itemCommand(BattleCommandId command, ItemId item, BattlerSet targets) {
    return CommandAction{.command = command, .attack = asAttack(item), .targets = targets};
}

TEST(Commands, AConsumableIsUsedUpAndShownAsTheItem) {
    BattleState state = commandBattle();
    state.at(kTerra).itemInHand = ItemId::POTION;
    AttackLog log;
    const auto script = run(state, log, kTerra, itemCommand(BattleCommandId::ITEM, ItemId::POTION, BattlerSet::of(kLocke)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_FALSE(log.made[0].scratch.damageModification);
    EXPECT_FALSE(log.made[0].vanishApplies);
    EXPECT_FALSE(log.made[0].emptyTargetsReaim);
    EXPECT_EQ(state.at(kTerra).itemInHand, std::nullopt);
    EXPECT_TRUE(state.holdingItem.has(kTerra));
    ASSERT_EQ(allOf<battle::ItemNameShown>(script).size(), 1u);
    EXPECT_EQ(allOf<battle::ItemNameShown>(script)[0].item, ItemId::POTION);
    const auto shown = animations(script);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::ITEM});
    EXPECT_EQ(shown[0].item, ItemId::POTION);
}

TEST(Commands, AnItemThatRaisesNoOneReachesOnlyTheLiving) {
    BattleState state = commandBattle();
    state.at(kLocke).status.set(StatusId::DEAD);
    state.alive.remove(kLocke);
    AttackLog log;
    run(state, log, kTerra, itemCommand(BattleCommandId::ITEM, ItemId::POTION, BattlerSet::of(kLocke)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_TRUE(log.made[0].targets.empty());
}

TEST(Commands, AFenixDownMayBeAimedAtTheFallen) {
    BattleState state = commandBattle();
    state.at(kLocke).status.set(StatusId::DEAD);
    state.alive.remove(kLocke);
    AttackLog log;
    run(state, log, kTerra, itemCommand(BattleCommandId::ITEM, ItemId::FENIX_DOWN, BattlerSet::of(kLocke)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].targets, BattlerSet::of(kLocke));
    EXPECT_TRUE(log.made[0].emptyTargetsReaim);
}

TEST(Commands, ARodCastsItsSpellAsMagicForFree) {
    BattleState state = commandBattle();
    state.at(kTerra).itemInHand = ItemId::FIRE_ROD;
    AttackLog log;
    const auto script = run(state, log, kTerra, itemCommand(BattleCommandId::ITEM, ItemId::FIRE_ROD, BattlerSet::of(kGuard)));
    ASSERT_EQ(log.made.size(), 1u);
    const AttackInFlight& spell = log.made[0];
    EXPECT_EQ(spell.attack, AttackId::FIRE_2);
    EXPECT_EQ(spell.command, BattleCommandId::MAGIC);
    EXPECT_EQ(spell.record.mpCost, 0);
    EXPECT_TRUE(spell.record.flags1.has(AttackFlag1::IGNORE_REFLECT));
    EXPECT_TRUE(spell.record.flags2.has(AttackFlag2::UNDODGEABLE));
    EXPECT_FALSE(spell.rules.mayTargetTheFallen);
    EXPECT_EQ(spell.attackerStat, 40);
    EXPECT_EQ(spell.extraMultiplier, 0);
    EXPECT_EQ(allOf<battle::ItemNameShown>(script)[0].item, ItemId::FIRE_ROD);
    const auto shown = animations(script);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::MAGIC});
    EXPECT_EQ(shown[0].attack, AttackId::FIRE_2);
    EXPECT_FALSE(shown[0].item.has_value());
    EXPECT_EQ(state.at(kTerra).itemInHand, std::nullopt);  // the rod breaks
}

TEST(Commands, AnItemWhoseSpellIsNotCastOnUseIsKept) {
    BattleState state = commandBattle();
    state.at(kTerra).itemInHand = ItemId::FLAME_SABRE;
    AttackLog log;
    run(state, log, kTerra, itemCommand(BattleCommandId::ITEM, ItemId::FLAME_SABRE, BattlerSet::of(kGuard)));
    EXPECT_EQ(log.made[0].attack, AttackId::FIRE);
    EXPECT_EQ(state.at(kTerra).itemInHand, ItemId::FLAME_SABRE);
    EXPECT_TRUE(state.holdingItem.has(kTerra));
}

TEST(Commands, AThrownWeaponIsDoubledThroughDefense) {
    BattleState state = commandBattle();
    state.at(kTerra).itemInHand = ItemId::DIRK;
    AttackLog log;
    const auto script = run(state, log, kTerra, itemCommand(BattleCommandId::THROW, ItemId::DIRK, BattlerSet::of(kGuard)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].extraMultiplier, 2);
    EXPECT_FALSE(log.made[0].ignoreDefenseStopsMultiplier);
    EXPECT_TRUE(log.made[0].record.traits.has(AttackTrait::PHYSICAL));
    EXPECT_TRUE(log.made[0].scratch.damageModification);
    EXPECT_TRUE(log.made[0].vanishApplies);
    EXPECT_EQ(state.at(kTerra).itemInHand, std::nullopt);
    const auto shown = animations(script);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::THROW});
    EXPECT_EQ(shown[0].item, ItemId::DIRK);
}

TEST(Commands, AThrownEdgeCastsItsSpellUndoubled) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto script =
        run(state, log, kTerra, itemCommand(BattleCommandId::THROW, ItemId::FIRE_SKEAN, BattlerSet::of(kGuard)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].attack, AttackId::FIRE_SKEAN);
    EXPECT_EQ(log.made[0].extraMultiplier, 0);
    EXPECT_EQ(log.made[0].record.power, getAttackProperties(AttackId::FIRE_SKEAN).power);
    const auto shown = animations(script);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::THROW});
    EXPECT_EQ(shown[0].item, ItemId::FIRE_SKEAN);
}

TEST(Commands, ToolsWorkTheTool) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto script = run(state, log, kTerra, itemCommand(BattleCommandId::TOOLS, ItemId::DRILL, BattlerSet::of(kGuard)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_FALSE(log.made[0].record.flags2.has(AttackFlag2::UNDODGEABLE));
    EXPECT_EQ(log.made[0].attackerStat, 60);
    EXPECT_EQ(log.made[0].extraMultiplier, 0);
    const auto shown = animations(script);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::TOOLS});
    EXPECT_EQ(shown[0].item, ItemId::DRILL);
    EXPECT_FALSE(shown[0].chainSawKill);
}

TEST(Commands, TheBioBlasterCastsItsSpellAsATool) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto script =
        run(state, log, kTerra, itemCommand(BattleCommandId::TOOLS, ItemId::BIO_BLASTER, BattlerSet::of(kGuard)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].attack, AttackId::BIO_BLAST_TOOL);
    EXPECT_EQ(log.made[0].command, BattleCommandId::TOOLS);
    EXPECT_EQ(animations(script)[0].item, ItemId::BIO_BLASTER);
}

TEST(Commands, TheChainSawsKillShowsItsOwnAnimation) {
    BattleState state = commandBattle();
    rngWhere(state, {[](std::uint8_t r) { return (r & 0x03) == 0; }});
    battle::AttackHooks hooks;
    const auto shown =
        animations(run(state, hooks, kTerra, itemCommand(BattleCommandId::TOOLS, ItemId::CHAIN_SAW, BattlerSet::of(kGuard))));
    ASSERT_FALSE(shown.empty());
    EXPECT_TRUE(shown[0].chainSawKill);
}

// --- Magic and the commands that cast ---------------------------------------------------------

CommandAction cast(BattleCommandId command, AttackId attack) {
    return CommandAction{.command = command, .attack = attack, .targets = BattlerSet::of(kGuard)};
}

TEST(Commands, TerrasSpellStartsTheSceneOnce) {
    BattleState state = commandBattle();
    state.switches.set(game::kTerraMagicSceneSwitch);
    battle::AttackHooks hooks;
    run(state, hooks, kTerra, cast(BattleCommandId::MAGIC, AttackId::FIRE));
    ASSERT_EQ(state.immediateActions.size(), 1u);
    const auto* event = std::get_if<battle::BattleEventAction>(&state.immediateActions.front());
    ASSERT_NE(event, nullptr);
    EXPECT_EQ(event->event, battle::kBattleEventTerraMagicScene);
    EXPECT_FALSE(state.switches.isSet(game::kTerraMagicSceneSwitch));
    run(state, hooks, kTerra, cast(BattleCommandId::X_MAGIC, AttackId::FIRE));
    EXPECT_EQ(state.immediateActions.size(), 1u);
}

TEST(Commands, OnlyTerraStartsTheScene) {
    BattleState state = commandBattle();
    state.switches.set(game::kTerraMagicSceneSwitch);
    battle::AttackHooks hooks;
    run(state, hooks, kLocke, cast(BattleCommandId::MAGIC, AttackId::FIRE));
    EXPECT_TRUE(state.immediateActions.empty());
    EXPECT_TRUE(state.switches.isSet(game::kTerraMagicSceneSwitch));
}

TEST(Commands, MagicIsNamedAndCastWithTheCastersMagicPower) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto script = run(state, log, kTerra, cast(BattleCommandId::MAGIC, AttackId::FIRE));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].attackerStat, 40);
    EXPECT_EQ(log.made[0].attackerLevel, 10);
    EXPECT_EQ(log.made[0].record.mpCost, getAttackProperties(AttackId::FIRE).mpCost);
    EXPECT_EQ(allOf<battle::AttackNameShown>(script)[0].attack, AttackId::FIRE);
    EXPECT_FALSE(animations(script)[0].params.castingSwirl);
}

TEST(Commands, SlotsSpellsCostNothingAndSwirl) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto script = run(state, log, kTerra, cast(BattleCommandId::SLOT, AttackId::SEVEN_FLUSH));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].record.mpCost, 0);
    EXPECT_EQ(allOf<battle::AttackNameShown>(script)[0].attack, AttackId::SEVEN_FLUSH);
    EXPECT_EQ(animations(script)[0].what, Shown{BattleCommandId::SLOT});
    EXPECT_TRUE(animations(script)[0].params.castingSwirl);
}

TEST(Commands, SlotsOutcomesAreNamedJokerDoomAnEsperOrMuguMugu) {
    BattleState state = commandBattle();
    battle::AttackHooks hooks;
    EXPECT_EQ(allOf<battle::AttackNameShown>(run(state, hooks, kTerra, cast(BattleCommandId::SLOT, AttackId::L5_DOOM)))[0]
                  .attack,
              battle::kJokerDoomName);
    EXPECT_EQ(allOf<battle::EsperNameShown>(run(state, hooks, kTerra, cast(BattleCommandId::SLOT, AttackId::BAHAMUT)))
                  .size(),
              1u);
    EXPECT_EQ(messages(run(state, hooks, kTerra, cast(BattleCommandId::SLOT, AttackId::LAGOMORPH))),
              (std::vector<std::uint8_t>{battle::kMessageMuguMugu}));
}

TEST(Commands, HealthAndShockCastTheirAttackUnderTheCommandsName) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto health = run(state, log, kTerra, cast(BattleCommandId::HEALTH, AttackId{}));
    EXPECT_EQ(log.made[0].attack, AttackId::CURE_2);
    EXPECT_EQ(allOf<battle::CommandNameShown>(health)[0].command, BattleCommandId::HEALTH);
    const auto shock = run(state, log, kTerra, cast(BattleCommandId::SHOCK, AttackId{}));
    EXPECT_EQ(log.made[1].attack, AttackId::SHOCK);
    EXPECT_EQ(allOf<battle::CommandNameShown>(shock)[0].command, BattleCommandId::SHOCK);
}

TEST(Commands, SummonNamesTheEsperAndLoreTheAttack) {
    BattleState state = commandBattle();
    battle::AttackHooks hooks;
    EXPECT_EQ(allOf<battle::EsperNameShown>(run(state, hooks, kTerra, cast(BattleCommandId::SUMMON, AttackId::BAHAMUT)))
                  .size(),
              1u);
    EXPECT_EQ(allOf<battle::AttackNameShown>(run(state, hooks, kTerra, cast(BattleCommandId::LORE, AttackId::AERO)))[0]
                  .attack,
              AttackId::AERO);
}

// --- Dance -----------------------------------------------------------------------------------

CommandAction danceStep() {
    return CommandAction{.command = BattleCommandId::DANCE, .attack = AttackId::WIND_SLASH, .targets = BattlerSet::of(kGuard)};
}

TEST(Commands, ADanceThatMatchesTheBattlefieldIsDanced) {
    BattleState state = commandBattle();
    state.background = BattleBackgroundId::FIELD_WOB;
    state.at(kTerra).dance = DanceId::WIND_SONG;
    battle::AttackHooks hooks;
    const auto script = run(state, hooks, kTerra, danceStep());
    EXPECT_TRUE(state.at(kTerra).status.has(StatusId::DANCE));
    const auto shown = animations(script);
    ASSERT_FALSE(shown.empty());
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::DANCE});
    EXPECT_EQ(shown[0].newBackground, std::nullopt);
    ASSERT_EQ(allOf<battle::AttackNameShown>(script).size(), 1u);
    EXPECT_EQ(allOf<battle::AttackNameShown>(script)[0].attack, AttackId::WIND_SLASH);
}

TEST(Commands, AnotherDanceChangesTheBattlefieldOnHeads) {
    BattleState state = commandBattle();
    state.background = BattleBackgroundId::CAVES;
    state.at(kTerra).dance = DanceId::WIND_SONG;
    rngWhere(state, {heads});
    battle::AttackHooks hooks;
    const auto shown = animations(run(state, hooks, kTerra, danceStep()));
    EXPECT_EQ(state.background, BattleBackgroundId::FIELD_WOB);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::DANCE});
    EXPECT_EQ(shown[0].newBackground, BattleBackgroundId::FIELD_WOB);
}

// CmdAnim_13 :27728-27738 and land_nor_chg :27699: the dance's change of the battlefield moves the
// background shown with the battle's when the table leaves the shown one free.
TEST(Commands, ADanceChangesTheBackgroundShownWithTheBattles) {
    BattleState state = commandBattle();
    state.background = BattleBackgroundId::CAVES;
    state.backgroundShown = BattleBackgroundId::CAVES;
    state.at(kTerra).dance = DanceId::WIND_SONG;
    rngWhere(state, {heads});
    battle::AttackHooks hooks;
    run(state, hooks, kTerra, danceStep());
    EXPECT_EQ(state.background, BattleBackgroundId::FIELD_WOB);
    EXPECT_EQ(state.backgroundShown, BattleBackgroundId::FIELD_WOB);
}

// CmdAnim_13 :27730-27733: a background shown that DanceNoChangeBGTbl keeps stays shown, though the
// battle's own background changes to the dance's.
TEST(Commands, ADanceOnABackgroundTheTableKeepsLeavesTheBackgroundShown) {
    BattleState state = commandBattle();
    state.background = BattleBackgroundId::CAVES;
    state.backgroundShown = BattleBackgroundId::RIVER;
    state.at(kTerra).dance = DanceId::WIND_SONG;
    rngWhere(state, {heads});
    battle::AttackHooks hooks;
    const auto shown = animations(run(state, hooks, kTerra, danceStep()));
    EXPECT_EQ(state.background, BattleBackgroundId::FIELD_WOB);
    EXPECT_EQ(state.backgroundShown, BattleBackgroundId::RIVER);
    EXPECT_EQ(shown[0].newBackground, BattleBackgroundId::FIELD_WOB);
}

// CmdAnim_13 :27730-27733 reads the table by the background shown, one byte, so a background shown past the table
// reads the bytes after it: over a run with 0 at 85 and 1 at 56, a dance with $55 shown moves it to the dance's and
// a dance with $38 shown leaves it.
TEST(Commands, ADanceWithTheBackgroundShownPastTheTableReadsTheRun) {
    static const std::array<std::uint8_t, kDanceKeptRunBytes> pastTheTable = [] {
        std::array<std::uint8_t, kDanceKeptRunBytes> bytes{};
        bytes[0x38] = 1;
        bytes[0x55] = 0;
        return bytes;
    }();
    const auto danceOver = [](std::uint8_t shown) {
        BattleState state = commandBattle();
        state.danceKeptRun = DanceKeptRun{pastTheTable};
        state.background = BattleBackgroundId::CAVES;
        state.backgroundShown = static_cast<BattleBackgroundId>(shown);
        state.at(kTerra).dance = DanceId::WIND_SONG;
        rngWhere(state, {heads});
        battle::AttackHooks hooks;
        run(state, hooks, kTerra, danceStep());
        EXPECT_EQ(state.background, BattleBackgroundId::FIELD_WOB);
        return state.backgroundShown;
    };
    EXPECT_EQ(danceOver(0x55), BattleBackgroundId::FIELD_WOB);
    EXPECT_EQ(static_cast<std::uint8_t>(danceOver(0x38)), 0x38);
}

TEST(Commands, OnTailsTheDancerStumbles) {
    BattleState state = commandBattle();
    state.background = BattleBackgroundId::CAVES;
    state.at(kTerra).dance = DanceId::WIND_SONG;
    rngWhere(state, {tails});
    battle::AttackHooks hooks;
    const auto script = run(state, hooks, kTerra, danceStep());
    EXPECT_FALSE(state.at(kTerra).status.has(StatusId::DANCE));
    EXPECT_EQ(state.background, BattleBackgroundId::CAVES);
    EXPECT_EQ(messages(script), (std::vector<std::uint8_t>{battle::kMessageStumbled}));
    const auto shown = animations(script);
    EXPECT_EQ(shown[0].what, Shown{SpecialAnimation::DanceStumble});
    EXPECT_EQ(shown[0].params.targets, BattlerSet::of(kTerra));
    EXPECT_TRUE(allOf<battle::AttackNameShown>(script).empty());
}

TEST(Commands, ADancerWithoutADanceDancesTheLastOneChosen) {
    BattleState state = commandBattle();
    state.background = BattleBackgroundId::FOREST_WOB;
    state.lastDance = DanceId::FOREST_SUITE;
    battle::AttackHooks hooks;
    run(state, hooks, kTerra, danceStep());
    EXPECT_EQ(state.at(kTerra).dance, DanceId::FOREST_SUITE);
    EXPECT_TRUE(state.at(kTerra).status.has(StatusId::DANCE));
}

// Cmd_13 :3713-3736: a dancer with no dance of its own and none chosen last dances none, which no
// battlefield's dance matches. On heads the battlefield becomes the byte past the dance table, the
// state's noDanceBackground, and the step is cast; on tails the dancer stumbles.
TEST(Commands, ADanceOfNoneChangesTheBattlefieldToTheBytePastTheTableOrStumbles) {
    const auto noDance = [] {
        BattleState state = commandBattle();
        state.background = BattleBackgroundId::CAVES;
        state.lastDance.reset();
        state.noDanceBackground = BattleBackgroundId::SNOWFIELDS;
        return state;
    };
    {
        BattleState state = noDance();
        rngWhere(state, {heads});
        battle::AttackHooks hooks;
        const auto script = run(state, hooks, kTerra, danceStep());
        EXPECT_EQ(state.at(kTerra).dance, std::nullopt);
        EXPECT_TRUE(state.at(kTerra).status.has(StatusId::DANCE));
        EXPECT_EQ(state.background, BattleBackgroundId::SNOWFIELDS);
        const auto shown = animations(script);
        ASSERT_FALSE(shown.empty());
        EXPECT_EQ(shown[0].what, Shown{BattleCommandId::DANCE});
        EXPECT_EQ(shown[0].newBackground, BattleBackgroundId::SNOWFIELDS);
        ASSERT_EQ(allOf<battle::AttackNameShown>(script).size(), 1u);
        EXPECT_EQ(allOf<battle::AttackNameShown>(script)[0].attack, AttackId::WIND_SLASH);
    }
    {
        BattleState state = noDance();
        rngWhere(state, {tails});
        battle::AttackHooks hooks;
        const auto script = run(state, hooks, kTerra, danceStep());
        EXPECT_FALSE(state.at(kTerra).status.has(StatusId::DANCE));
        EXPECT_EQ(state.background, BattleBackgroundId::CAVES);
        EXPECT_EQ(messages(script), (std::vector<std::uint8_t>{battle::kMessageStumbled}));
        const auto shown = animations(script);
        ASSERT_FALSE(shown.empty());
        EXPECT_EQ(shown[0].what, Shown{SpecialAnimation::DanceStumble});
        EXPECT_EQ(shown[0].params.targets, BattlerSet::of(kTerra));
    }
}

// --- the commands that act on the user -------------------------------------------------------

CommandAction plain(BattleCommandId command) {
    return CommandAction{.command = command, .targets = BattlerSet::of(kGuard)};
}

TEST(Commands, MorphPutsMorphOnTheMorpher) {
    EXPECT_EQ(getAttackProperties(AttackId::BATTLE).statuses.bytes, StatusSet{}.bytes);
    BattleState state = commandBattle();
    AttackLog log;
    const auto shown = animations(run(state, log, kTerra, plain(BattleCommandId::MORPH)));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].record.statuses.bytes, StatusSet::of(StatusId::MORPH).bytes);
    EXPECT_FALSE(log.made[0].record.flags2.has(AttackFlag2::REMOVE_STATUS));
    EXPECT_TRUE(log.made[0].record.flags2.has(AttackFlag2::UNDODGEABLE));
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::MORPH});
    EXPECT_EQ(shown[0].params.targets, BattlerSet::of(kTerra));
}

TEST(Commands, RevertTakesMorphOff) {
    BattleState state = commandBattle();
    state.at(kTerra).status.set(StatusId::MORPH);
    AttackLog log;
    run(state, log, kTerra, plain(BattleCommandId::REVERT));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].record.statuses.bytes, StatusSet::of(StatusId::MORPH).bytes);
    EXPECT_TRUE(log.made[0].record.flags2.has(AttackFlag2::REMOVE_STATUS));
}

TEST(Commands, RevertWithoutMorphOnlyStandsTheUserUp) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto script = run(state, log, kTerra, plain(BattleCommandId::REVERT));
    ASSERT_EQ(script.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<battle::PoseReset>(script[0]));
    EXPECT_EQ(std::get<battle::PoseReset>(script[0]).battler, kTerra);
    EXPECT_TRUE(log.made.empty());
}

TEST(Commands, RowRunicAndDefActOnTheUser) {
    // Row toggles the battle's row (Cmd_14 battle_main.asm:4064-4070) and its animation walks the user to
    // the other row in the picture (CmdAnim_14 btlgfx_main.asm:27184-27229).
    BattleState state = commandBattle();
    battle::AttackHooks hooks;
    battle::layOutParty(state);
    const battle::PartyPlace front = state.at(kTerra).partyPlace;
    const int backRowAngle = battle::partyPlace(state.battleType, 0, true, false, false).angle -
                             battle::partyPlace(state.battleType, 0, false, false, false).angle;
    auto shown = animations(run(state, hooks, kTerra, plain(BattleCommandId::ROW)));
    EXPECT_TRUE(state.at(kTerra).backRow);
    EXPECT_TRUE(state.at(kTerra).backRowShown);
    EXPECT_EQ(state.at(kTerra).partyPlace.angle, front.angle + backRowAngle);
    EXPECT_EQ(state.at(kTerra).center, battle::partyMemberCenter(state.at(kTerra).partyPlace));
    EXPECT_EQ(shown[0].params.targets, BattlerSet::of(kTerra));
    run(state, hooks, kTerra, plain(BattleCommandId::ROW));
    EXPECT_FALSE(state.at(kTerra).backRow);
    EXPECT_FALSE(state.at(kTerra).backRowShown);
    EXPECT_EQ(state.at(kTerra).partyPlace, front);
    EXPECT_EQ(state.at(kTerra).center, battle::partyMemberCenter(front));

    run(state, hooks, kTerra, plain(BattleCommandId::RUNIC));
    EXPECT_TRUE(state.at(kTerra).triggers.runic);
    shown = animations(run(state, hooks, kTerra, plain(BattleCommandId::DEF)));
    EXPECT_TRUE(state.at(kTerra).defending);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::DEF});
}

// --- the commands that act on a target -------------------------------------------------------

TEST(Commands, StealIsAnUndodgeableTouchThatSteals) {
    BattleState state = commandBattle();
    AttackLog log;
    run(state, log, kTerra, plain(BattleCommandId::STEAL));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].effect, SpecialEffect::of(battle::CommandEffect::Steal));
    EXPECT_TRUE(log.made[0].record.flags2.has(AttackFlag2::UNDODGEABLE));
    EXPECT_EQ(log.made[0].attackerLevel, 0);
    EXPECT_EQ(log.made[0].attackerStat, 0);
}

TEST(Commands, LeapAndControlAreNotBlows) {
    BattleState state = commandBattle();
    AttackLog log;
    run(state, log, kTerra, plain(BattleCommandId::LEAP));
    EXPECT_EQ(log.made[0].effect, SpecialEffect::of(battle::CommandEffect::Leap));
    EXPECT_FALSE(log.made[0].record.traits.has(AttackTrait::PHYSICAL));
    EXPECT_EQ(log.made[0].targeting.bits, Targeting::of(TargetFlags::ENEMY).bits);
    run(state, log, kTerra, plain(BattleCommandId::CONTROL));
    EXPECT_EQ(log.made[1].effect, SpecialEffect::of(battle::CommandEffect::Control));
    EXPECT_FALSE(log.made[1].record.traits.has(AttackTrait::PHYSICAL));
    EXPECT_TRUE(log.made[1].record.flags2.has(AttackFlag2::UNDODGEABLE));
}

TEST(Commands, PossessCannotBeDodged) {
    BattleState state = commandBattle();
    AttackLog log;
    run(state, log, kTerra, plain(BattleCommandId::POSSESS));
    EXPECT_EQ(log.made[0].effect, SpecialEffect::of(battle::CommandEffect::Possess));
    EXPECT_TRUE(log.made[0].record.flags2.has(AttackFlag2::UNDODGEABLE));
}

TEST(Commands, GpRainThrowsCoinsThatIgnoreDefenseUnsplit) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto byTerra = run(state, log, kTerra, plain(BattleCommandId::GP_RAIN));
    const AttackInFlight& coins = log.made[0];
    EXPECT_EQ(coins.effect, SpecialEffect::of(battle::CommandEffect::GpRain));
    EXPECT_EQ(coins.record.power, getAttackProperties(AttackId::BATTLE).power + 1);
    EXPECT_TRUE(coins.record.traits.has(AttackTrait::IGNORE_DEFENSE));
    EXPECT_TRUE(coins.record.traits.has(AttackTrait::NO_DAMAGE_SPLIT));
    EXPECT_FALSE(coins.scratch.damageModification);
    EXPECT_TRUE(allOf<battle::CommandNameShown>(byTerra).empty());

    const auto byGuard = run(state, log, kGuard, CommandAction{.command = BattleCommandId::GP_RAIN, .targets = BattlerSet::of(kTerra)});
    ASSERT_EQ(allOf<battle::CommandNameShown>(byGuard).size(), 1u);
    EXPECT_EQ(allOf<battle::CommandNameShown>(byGuard)[0].command, BattleCommandId::GP_RAIN);
}

TEST(Commands, AControllerHasItsMonsterMakeThePickedAttack) {
    BattleState state = commandBattle();
    state.at(kTerra).status.set(StatusId::CHANT);
    state.at(kGuard).controlledBy = kTerra;
    battle::AttackHooks hooks;
    const auto script = run(state, hooks, kTerra,
                            CommandAction{.command = BattleCommandId::CONTROL, .attack = AttackId::BATTLE,
                                          .targets = BattlerSet::of(kSoldier)});
    ASSERT_GE(script.size(), 2u);
    ASSERT_TRUE(std::holds_alternative<battle::PoseReset>(script[0]));
    EXPECT_EQ(std::get<battle::PoseReset>(script[0]).battler, kTerra);
    const auto shown = animations(script);
    ASSERT_FALSE(shown.empty());
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::FIGHT});
    EXPECT_EQ(shown[0].params.attacker, kGuard);
}

TEST(Commands, ASketchThatCatchesNothingIsOnlyTheSketch) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto shown = animations(run(state, log, kTerra, plain(BattleCommandId::SKETCH)));
    ASSERT_EQ(shown.size(), 1u);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::SKETCH});
    EXPECT_EQ(log.made[0].effect, SpecialEffect::of(battle::CommandEffect::Sketch));
}

TEST(Commands, ACaughtSketchIsMadeByTheSketcherAsTheMonsterWould) {
    BattleState state = commandBattle();
    state.at(kTerra).level = 20;
    Battler& guard = state.at(kGuard);
    guard.level = 5;
    guard.magicPower = 99;
    guard.specialAttack = MonsterSpecialAttack::drainHp();
    guard.specialAttackAnimation = static_cast<MonsterAttackAnimation>(7);
    AttackLog log;
    log.onTargetEffect = [](AttackInFlight& attack, BattlerSlot target) {
        if (attack.command == BattleCommandId::SKETCH) {
            attack.scratch.sketch = battle::SketchDrawn{.monster = target};
            attack.scratch.followUpSpell = AttackId::FIRE;
        }
    };
    const auto script = run(state, log, kTerra, plain(BattleCommandId::SKETCH));
    ASSERT_EQ(log.made.size(), 2u);
    const AttackInFlight& sketched = log.made[1];
    EXPECT_EQ(sketched.attack, AttackId::FIRE);
    EXPECT_EQ(sketched.command, BattleCommandId::MAGIC);
    EXPECT_EQ(sketched.attackerStat, 99);
    EXPECT_EQ(sketched.attackerLevel, 20);
    EXPECT_TRUE(sketched.scratch.randomizeTargets);
    EXPECT_TRUE(sketched.rules.randomTarget);
    EXPECT_EQ(state.at(kTerra).specialAttack.packed, guard.specialAttack.packed);
    EXPECT_EQ(state.at(kTerra).specialAttackAnimation, guard.specialAttackAnimation);
    EXPECT_EQ(allOf<battle::AttackNameShown>(script).back().attack, AttackId::FIRE);
    const auto shown = animations(script);
    ASSERT_EQ(shown.size(), 2u);
    EXPECT_EQ(shown[1].params.attacker, kTerra);
}

// The first monster whose record says it flies.
MonsterId aFlier() {
    for (const MonsterPropertiesEntry& entry : monsterProperties()) {
        if ((entry.record.innateStatuses.bytes[2] & 0x01) != 0) {
            return entry.id;
        }
    }
    ADD_FAILURE() << "no monster flies";
    return MonsterId{};
}

TEST(Commands, RageTakesOnTheMonsterAndMakesItsAttack) {
    BattleState state = commandBattle();
    Battler& gau = state.at(kTerra);
    gau.actor = CharacterPropId::GAU;
    const MonsterId flier = aFlier();
    gau.fightsAs = flier;
    battle::AttackHooks hooks;
    const auto shown = animations(run(state, hooks, kTerra,
                                      CommandAction{.command = BattleCommandId::RAGE, .attack = AttackId::BATTLE,
                                                    .targets = BattlerSet::of(kGuard)}));
    EXPECT_EQ(state.lastRager, kTerra);
    EXPECT_TRUE(gau.status.has(StatusId::RAGE));
    EXPECT_EQ(gau.specialAttackAnimation, monsterSpecialAnim(flier));
    EXPECT_EQ(gau.specialAttack.packed, getMonsterProperties(flier).specialAttack.packed);
    EXPECT_EQ(gau.weaponHand.item, getMonsterProperties(flier).attackGraphic);
    EXPECT_EQ(gau.shieldHand.item, getMonsterProperties(flier).attackGraphic);
    EXPECT_TRUE(gau.statusesToSet.has(StatusId::FLOAT));
    ASSERT_FALSE(shown.empty());
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::FIGHT});
    EXPECT_EQ(shown[0].secondary, static_cast<std::uint8_t>(getMonsterProperties(flier).attackGraphic) + 1);
}

// The first monster a party member can rage as (the Rage menu lists 0-254) whose nature has `flag` set, or
// the first with it clear; none when no such monster has it.
std::optional<MonsterId> monsterWith(MonsterTraitFlag flag, bool set) {
    for (const MonsterPropertiesEntry& entry : monsterProperties()) {
        if (static_cast<int>(entry.id) >= battle::kNoRage) {
            continue;
        }
        if (entry.record.traitFlags.has(flag) == set) {
            return entry.id;
        }
    }
    return std::nullopt;
}

// A Rage lays the monster's whole nature over the party member's — the metamorph byte's neighbor, stored
// with it sixteen bits wide (LoadRageProp :7518, :7546-7548): dying at zero MP, its name hidden, human,
// the Imp critical and undead, each as the monster has it. Only monsters past 307 hide their name, and a
// Rage reads the monster's number's low byte, so no Rage takes a hidden name; a monster's own load does
// (StartMonsters.EveryMonsterLoadsItsRecord).
TEST(Commands, ARageTakesTheMonstersWholeNature) {
    struct Nature {
        MonsterTraitFlag flag;
        bool Battler::*field;
    };
    const Nature natures[] = {{MonsterTraitFlag::DIES_AT_ZERO_MP, &Battler::diesAtZeroMp},
                              {MonsterTraitFlag::DONT_DISPLAY_NAME, &Battler::nameHidden},
                              {MonsterTraitFlag::HUMAN, &Battler::human},
                              {MonsterTraitFlag::IMP_CRITICAL, &Battler::impCritical},
                              {MonsterTraitFlag::UNDEAD, &Battler::undead}};
    for (const Nature& nature : natures) {
        for (const bool set : {true, false}) {
            BattleState state = commandBattle();
            Battler& gau = state.at(kTerra);
            gau.actor = CharacterPropId::GAU;
            gau.human = true;
            const std::optional<MonsterId> raged = monsterWith(nature.flag, set);
            const bool aHiddenName = nature.flag == MonsterTraitFlag::DONT_DISPLAY_NAME && set;
            ASSERT_EQ(raged.has_value(), !aHiddenName);
            if (!raged) {
                continue;
            }
            const MonsterId monster = *raged;
            gau.fightsAs = monster;
            battle::AttackHooks hooks;
            run(state, hooks, kTerra,
                CommandAction{.command = BattleCommandId::RAGE, .attack = AttackId::BATTLE,
                              .targets = BattlerSet::of(kGuard)});
            const MonsterTraitFlags& traits = getMonsterProperties(monster).traitFlags;
            EXPECT_EQ(gau.*nature.field, set) << "monster " << static_cast<int>(monster);
            EXPECT_EQ(gau.diesAtZeroMp, traits.has(MonsterTraitFlag::DIES_AT_ZERO_MP));
            EXPECT_EQ(gau.nameHidden, traits.has(MonsterTraitFlag::DONT_DISPLAY_NAME));
            EXPECT_EQ(gau.human, traits.has(MonsterTraitFlag::HUMAN));
            EXPECT_EQ(gau.impCritical, traits.has(MonsterTraitFlag::IMP_CRITICAL));
            EXPECT_EQ(gau.undead, traits.has(MonsterTraitFlag::UNDEAD));
        }
    }
}

// A Relic Ring's undead goes to a living monster's Rage, and comes back with the next equipment refresh,
// which writes the party member's whole nature again: human, undead with the ring, and none of a
// monster's (UpdateEquipBattle :6779-6782).
TEST(Commands, ARelicRingsUndeadIsLostToALivingMonstersRageUntilTheNextRefresh) {
    BattleState state = commandBattle();
    Battler& gau = state.at(kTerra);
    gau.actor = CharacterPropId::GAU;
    gau.human = true;
    gau.undead = true;
    const MonsterId living = monsterWith(MonsterTraitFlag::UNDEAD, false).value();
    gau.fightsAs = living;
    battle::AttackHooks hooks;
    run(state, hooks, kTerra,
        CommandAction{.command = BattleCommandId::RAGE, .attack = AttackId::BATTLE, .targets = BattlerSet::of(kGuard)});
    EXPECT_FALSE(gau.undead);

    battle::DerivedStats ring{};
    ring.relicEffects5.set(RelicEffect5::MAKE_UNDEAD);
    gau.diesAtZeroMp = true;
    gau.nameHidden = true;
    gau.impCritical = true;
    battle::applyDerivedStats(state, kTerra, ring);
    EXPECT_TRUE(gau.undead);
    EXPECT_TRUE(gau.human);
    EXPECT_FALSE(gau.diesAtZeroMp);
    EXPECT_FALSE(gau.nameHidden);
    EXPECT_FALSE(gau.impCritical);
}

TEST(Commands, ARageWithNoMonsterChosenTakesTheLastRagers) {
    BattleState state = commandBattle();
    const MonsterId flier = aFlier();
    state.at(kLocke).fightsAs = flier;
    state.lastRager = kLocke;
    battle::AttackHooks hooks;
    run(state, hooks, kTerra,
        CommandAction{.command = BattleCommandId::RAGE, .attack = AttackId::BATTLE, .targets = BattlerSet::of(kGuard)});
    EXPECT_EQ(state.at(kTerra).fightsAs, flier);
    EXPECT_EQ(state.lastRager, kTerra);
}

// A Rage no one has chosen: the rager's byte is $FF, there is no last rager, so the copy is slot 0's, $FF too
// (Cmd_10 :3335-3345). It rages as monster 255 with the high byte zero (SetRage :1001-1013), and the attack
// the action holds, 0, runs as Magic: Fire (_c21554, GetCmdForAI :5006-5020).
TEST(Commands, ARageNoOneHasChosenRagesAsPugsAndMakesItsAttack) {
    BattleState state = commandBattle();
    Battler& locke = state.at(kLocke);
    locke.mp = 200;
    locke.magicPower = 40;
    locke.weaponHand.item = ItemId::MITHRIL_PIKE;  // Pugs' attack graphic is the Dirk
    AttackLog log;
    const auto script = run(state, log, kLocke,
                            CommandAction{.command = BattleCommandId::RAGE, .attack = AttackId{},
                                          .targets = BattlerSet::of(kGuard)});
    const MonsterProperties& pugs = getMonsterProperties(MonsterId::PUGS);
    EXPECT_EQ(locke.fightsAs, MonsterId::PUGS);
    EXPECT_EQ(locke.specialAttackAnimation, monsterSpecialAnim(MonsterId::PUGS));
    EXPECT_EQ(locke.weaponHand.item, pugs.attackGraphic);
    EXPECT_EQ(locke.shieldHand.item, pugs.attackGraphic);
    EXPECT_EQ(state.lastRager, kLocke);
    EXPECT_TRUE(locke.status.has(StatusId::RAGE));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].command, BattleCommandId::MAGIC);
    ASSERT_FALSE(allOf<battle::AttackNameShown>(script).empty());
    EXPECT_EQ(allOf<battle::AttackNameShown>(script)[0].attack, AttackId::FIRE);
}

// A monster's Rage (AICmd_f4 :4413-4416 queues the command with attack 0): its own byte is not $FF, so it
// rages as itself (Cmd_10 :3335-3337, SetRage :1001-1013) and becomes the last rager (:3346).
TEST(Commands, AMonsterThatRagesRagesAsItselfAndBecomesTheLastRager) {
    BattleState state = commandBattle();
    battle::NullExecutor executor;
    battle::loadMonster(state, executor, kSoldier, MonsterId::LOBO, blankMonsterNames());
    state.at(kLocke).fightsAs = aFlier();
    state.lastRager = kLocke;
    battle::AttackHooks hooks;
    run(state, hooks, kSoldier,
        CommandAction{.command = BattleCommandId::RAGE, .attack = AttackId{}, .targets = BattlerSet::of(kTerra)});
    const Battler& lobo = state.at(kSoldier);
    const MonsterProperties& record = getMonsterProperties(MonsterId::LOBO);
    EXPECT_EQ(lobo.fightsAs, MonsterId::LOBO);
    EXPECT_EQ(state.lastRager, kSoldier);
    EXPECT_TRUE(lobo.status.has(StatusId::RAGE));
    EXPECT_EQ(lobo.specialAttackAnimation, monsterSpecialAnim(MonsterId::LOBO));
    EXPECT_EQ(lobo.weaponHand.item, record.attackGraphic);
    EXPECT_EQ(lobo.shieldHand.item, record.attackGraphic);
}

// The copy is the last rager's low byte with the high byte zeroed (Cmd_10 :3343-3345): a monster numbered past
// 255 is copied as its number less 256.
TEST(Commands, ACopiedRageIsTheLastRagersNumberBelow256) {
    const MonsterId past255 = static_cast<MonsterId>(300);
    const MonsterId copied = static_cast<MonsterId>(300 - 256);
    BattleState state = commandBattle();
    battle::NullExecutor executor;
    battle::loadMonster(state, executor, kSoldier, past255, blankMonsterNames());
    state.lastRager = kSoldier;
    battle::AttackHooks hooks;
    run(state, hooks, kLocke,
        CommandAction{.command = BattleCommandId::RAGE, .attack = getMonsterRage(copied).attacks[0],
                      .targets = BattlerSet::of(kGuard)});
    const Battler& locke = state.at(kLocke);
    EXPECT_EQ(locke.fightsAs, copied);
    EXPECT_EQ(locke.specialAttackAnimation, monsterSpecialAnim(copied));
    EXPECT_EQ(locke.weaponHand.item, getMonsterProperties(copied).attackGraphic);
    EXPECT_EQ(state.lastRager, kLocke);
}

TEST(Commands, BushidoReadiesRetortThenAnswersWithIt) {
    BattleState state = commandBattle();
    AttackLog log;
    const CommandAction retort{.command = BattleCommandId::BUSHIDO, .attack = AttackId::RETORT,
                               .targets = BattlerSet::of(kGuard)};
    const auto readied = run(state, log, kTerra, retort);
    EXPECT_TRUE(state.at(kTerra).triggers.retort);
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].record.power, 0);
    EXPECT_FALSE(log.made[0].record.traits.has(AttackTrait::PHYSICAL));
    EXPECT_TRUE(log.made[0].record.flags2.has(AttackFlag2::UNDODGEABLE));
    EXPECT_TRUE(allOf<battle::BushidoNameShown>(readied).empty());
    EXPECT_FALSE(animations(readied)[0].showsAttack);

    const auto answered = run(state, log, kTerra, retort);
    EXPECT_FALSE(state.at(kTerra).triggers.retort);
    EXPECT_EQ(log.made[1].record.power, getAttackProperties(AttackId::RETORT).power);
    ASSERT_EQ(allOf<battle::BushidoNameShown>(answered).size(), 1u);
    EXPECT_EQ(allOf<battle::BushidoNameShown>(answered)[0].technique, AttackId::RETORT);
    EXPECT_TRUE(animations(answered)[0].showsAttack);
    EXPECT_TRUE(animations(answered)[0].params.castingSwirl);
}

TEST(Commands, AnyOtherTechniqueIsNamed) {
    BattleState state = commandBattle();
    battle::AttackHooks hooks;
    const auto script = run(state, hooks, kTerra,
                            CommandAction{.command = BattleCommandId::BUSHIDO, .attack = AttackId::DISPATCH,
                                          .targets = BattlerSet::of(kGuard)});
    EXPECT_EQ(allOf<battle::BushidoNameShown>(script)[0].technique, AttackId::DISPATCH);
    EXPECT_FALSE(animations(script)[0].params.castingSwirl);
}

TEST(Commands, ABlitzIsNamedAndAFailedOneHitsNoOne) {
    BattleState state = commandBattle();
    AttackLog log;
    const auto pummel = run(state, log, kTerra,
                            CommandAction{.command = BattleCommandId::BLITZ, .attack = AttackId::PUMMEL,
                                          .targets = BattlerSet::of(kGuard)});
    EXPECT_EQ(allOf<battle::AttackNameShown>(pummel)[0].attack, AttackId::PUMMEL);
    EXPECT_FALSE(log.made[0].hitsNoOne);

    const auto failed = run(state, log, kTerra,
                            CommandAction{.command = BattleCommandId::BLITZ, .attack = AttackId::BATTLE,
                                          .targets = BattlerSet::of(kGuard)});
    EXPECT_TRUE(allOf<battle::AttackNameShown>(failed).empty());
    EXPECT_EQ(messages(failed), (std::vector<std::uint8_t>{battle::kMessageBlitzFailed}));
    EXPECT_EQ(log.made[1].attack, AttackId::PUMMEL);
    EXPECT_TRUE(log.made[1].hitsNoOne);
    EXPECT_TRUE(animations(failed)[0].params.targets.empty());
}

TEST(Commands, TheBlitzesAreTheEightFromPummel) {
    for (int i = 0; i < 8; ++i) {
        BattleState state = commandBattle();
        AttackLog log;
        const auto attack = static_cast<AttackId>(static_cast<int>(AttackId::PUMMEL) + i);
        run(state, log, kTerra, CommandAction{.command = BattleCommandId::BLITZ, .attack = attack,
                                              .targets = BattlerSet::of(kGuard)});
        EXPECT_FALSE(log.made[0].hitsNoOne) << i;
    }
    BattleState state = commandBattle();
    AttackLog log;
    run(state, log, kTerra, CommandAction{.command = BattleCommandId::BLITZ, .attack = AttackId::WIND_SLASH,
                                          .targets = BattlerSet::of(kGuard)});
    EXPECT_TRUE(log.made[0].hitsNoOne);
}

// --- Jump ------------------------------------------------------------------------------------

const CommandAction kJump{.command = BattleCommandId::JUMP, .targets = BattlerSet::of(kGuard)};

TEST(Commands, AJumpComesDownWithTheHandThatHasPower) {
    BattleState state = commandBattle();
    state.at(kTerra).shieldHand.battlePower = 0;
    AttackLog log;
    run(state, log, kTerra, kJump);
    EXPECT_FALSE(log.made[0].offHand);

    state.at(kTerra).shieldHand.battlePower = 40;
    state.at(kTerra).weaponHand.battlePower = 0;
    run(state, log, kTerra, kJump);
    EXPECT_TRUE(log.made[1].offHand);
}

TEST(Commands, WithPowerInBothHandsACoinPicksTheHand) {
    for (const bool heads : {true, false}) {
        BattleState state = commandBattle();
        rngWhere(state, {heads ? test::heads : test::tails});
        AttackLog log;
        run(state, log, kTerra, kJump);
        EXPECT_EQ(log.made[0].offHand, heads);
    }
}

TEST(Commands, AJumpIsUndodgeableAndHalfAgainAsStrong) {
    BattleState state = commandBattle();
    state.at(kTerra).status.set(StatusId::HIDE);
    state.at(kTerra).relicEffects3.set(RelicEffect3::HIT_100_IGNORE_MBLOCK);
    AttackLog log;
    const auto shown = animations(run(state, log, kTerra, kJump));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_EQ(log.made[0].record.flags2.bits, AttackFlags2::of(AttackFlag2::UNDODGEABLE).bits);
    EXPECT_TRUE(log.made[0].rowIgnored);
    EXPECT_EQ(log.made[0].extraMultiplier, 1);
    EXPECT_FALSE(state.at(kTerra).status.has(StatusId::HIDE));
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::JUMP});
}

TEST(Commands, ASpearInEitherHandDoublesTheJump) {
    BattleState state = commandBattle();
    state.at(kTerra).shieldHand.item = ItemId::STOUT_SPEAR;
    AttackLog log;
    run(state, log, kTerra, kJump);
    EXPECT_EQ(log.made[0].extraMultiplier, 2);
    EXPECT_TRUE(battle::isSpear(ItemId::MITHRIL_PIKE));
    EXPECT_TRUE(battle::isSpear(ItemId::IMP_HALBERD));
    EXPECT_FALSE(battle::isSpear(static_cast<ItemId>(static_cast<int>(ItemId::MITHRIL_PIKE) - 1)));
    EXPECT_FALSE(battle::isSpear(static_cast<ItemId>(static_cast<int>(ItemId::IMP_HALBERD) + 1)));
}

TEST(Commands, ADragonHornComesDownTwoToFourTimes) {
    struct Case {
        std::function<bool(std::uint8_t)> draw;
        std::size_t landings;
    };
    // The draws either side of each threshold.
    const auto exactly = [](std::uint8_t value) { return [value](std::uint8_t r) { return r == value; }; };
    const std::vector<Case> cases = {
        {exactly(0x40), 2},
        {exactly(0x3F), 3},
        {exactly(0x10), 3},
        {exactly(0x0F), 4},
    };
    for (const Case& c : cases) {
        BattleState state = commandBattle();
        state.at(kTerra).shieldHand.battlePower = 0;
        state.at(kTerra).relicEffects2.set(RelicEffect2::CONTINUOUS_JUMP);
        rngWhere(state, {c.draw});
        AttackLog log;
        const auto shown = animations(run(state, log, kTerra, kJump));
        ASSERT_EQ(log.made.size(), c.landings);
        std::vector<AttackAnimation> jumps;
        for (const AttackAnimation& animation : shown) {
            if (animation.what == Shown{BattleCommandId::JUMP}) {
                jumps.push_back(animation);
            }
        }
        ASSERT_EQ(jumps.size(), c.landings);
        // Every landing with another to come tells the jump's animation so; the last does not.
        for (std::size_t landing = 0; landing + 1 < c.landings; ++landing) {
            EXPECT_TRUE(jumps[landing].params.dragonHorn) << landing;
        }
        EXPECT_FALSE(jumps.back().params.dragonHorn);
        // The log records each landing before it is aimed: the first is aimed as the command
        // aims it, every later one at random, falling back to the jump's earlier targets.
        EXPECT_FALSE(log.made[0].rules.randomTarget);
        for (std::size_t landing = 1; landing < c.landings; ++landing) {
            EXPECT_TRUE(log.made[landing].rules.randomTarget) << landing;
            EXPECT_TRUE(log.made[landing].rules.fallBackToEarlierTargets) << landing;
        }
    }
}

TEST(Commands, AJumpWithoutTheDragonHornLandsOnceWhereItWasAimed) {
    BattleState state = commandBattle();
    state.at(kTerra).shieldHand.battlePower = 0;
    AttackLog log;
    const auto shown = animations(run(state, log, kTerra, kJump));
    ASSERT_EQ(log.made.size(), 1u);
    EXPECT_FALSE(shown[0].params.dragonHorn);
    EXPECT_FALSE(log.made[0].rules.randomTarget);
}

// --- the Roulette command, and no command at all ---------------------------------------------

TEST(Commands, TheRouletteCommandCastsAtNoOneThenShowsTheCursor) {
    BattleState state = commandBattle();
    battle::AttackHooks hooks;
    const auto shown = animations(run(state, hooks, kTerra,
                                      CommandAction{.command = battle::kRouletteCommand, .attack = AttackId::ROULETTE,
                                                    .targets = BattlerSet::of(kGuard)}));
    ASSERT_EQ(shown.size(), 2u);
    EXPECT_EQ(shown[0].what, Shown{BattleCommandId::LORE});
    EXPECT_EQ(shown[0].attack, AttackId::ROULETTE);
    EXPECT_TRUE(shown[0].params.targets.empty());
    EXPECT_EQ(shown[1].what, Shown{SpecialAnimation::RouletteCursor});
}

TEST(Commands, MimicShowsNothing) {
    BattleState state = commandBattle();
    battle::AttackHooks hooks;
    EXPECT_TRUE(run(state, hooks, kTerra, plain(BattleCommandId::MIMIC)).empty());
}

TEST(Commands, AnAttacksCommandIsTheCommandOfItsRange) {
    EXPECT_EQ(battle::commandForAttack(AttackId::FIRE), BattleCommandId::MAGIC);
    EXPECT_EQ(battle::commandForAttack(AttackId::BAHAMUT), BattleCommandId::SUMMON);
    EXPECT_EQ(battle::commandForAttack(AttackId::RETORT), BattleCommandId::BUSHIDO);
    EXPECT_EQ(battle::commandForAttack(AttackId::PUMMEL), BattleCommandId::BLITZ);
    EXPECT_EQ(battle::commandForAttack(AttackId::AERO), BattleCommandId::LORE);
    EXPECT_EQ(battle::commandForAttack(AttackId::BATTLE), BattleCommandId::FIGHT);
    EXPECT_EQ(battle::commandForAttack(AttackId::SPECIAL), BattleCommandId::FIGHT);
    EXPECT_EQ(battle::commandForAttack(AttackId::RIOT_BLADE), BattleCommandId::MAGIC);
}

}  // namespace
}  // namespace ostinato::test
