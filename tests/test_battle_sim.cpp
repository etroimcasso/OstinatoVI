// A battle run from a frame tick: both clocks on one tick, the loop waiting for the presentation,
// the player's commands coming in, and whole scripted battles to a win, to a loss and through a
// stage of the final battle.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "battle/actions.h"
#include "battle/automatic_actions.h"
#include "battle/battle_end.h"
#include "battle/battle_hooks.h"
#include "battle/battle_sim.h"
#include "battle/command_executor.h"
#include "battle/past_a_table.h"
#include "battle/presentation.h"
#include "battle/morph.h"
#include "data/battle_magic_points.h"
#include "data/battle_tables.h"
#include "data/formations.h"
#include "game/battle_switches.h"
#include "ostinato/text_class.h"
#include "battle_test_support.h"
#include "party_test_support.h"
#include "vanilla_rom.h"

#include "cartridge/battle.h"
#include "cartridge/battle_run.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/read/shown_battle.h"

namespace ostinato::test {
namespace {

using battle::BattleInput;
using battle::BattleRequest;
using battle::BattlerSet;
using battle::BattlerSlot;
using battle::BattleSim;
using battle::BattleState;
using battle::CommandAction;

const TextCorpus& noNames() {
    static const TextCorpus corpus = [] {
        std::array<std::vector<std::uint8_t>, kTextClassCount> buffers{};
        buffers[static_cast<std::size_t>(TextClass::MONSTER_NAME)].assign(3840, 0xFF);
        return TextCorpus{std::move(buffers)};
    }();
    return corpus;
}

// No cartridge sprites: every monster but the Ghost Train measures 0 tiles across, which places it
// by its formation position alone.
const MonsterSprites& noSprites() {
    static const MonsterSprites sprites;
    return sprites;
}

game::Party threeMembers() {
    return battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR}).party;
}

// A battle where each command hits: a party member's takes `partyDamage` from every monster it
// targets, a monster's AI turn is a Fight at the first party member standing that takes
// `monsterDamage`. A battler brought to 0 HP is Dead.
struct HitsExecutor : battle::ActionExecutor {
    int partyDamage = 0;
    int monsterDamage = 0;
    int stageEnds = 0;
    std::vector<battle::BattleOutcome> ends;

    static void hit(battle::Battler& battler, int damage) {
        battler.hp = static_cast<std::uint16_t>(std::max(0, battler.hp - damage));
        if (battler.hp == 0) {
            battler.status.set(StatusId::DEAD);
        }
    }

    std::vector<battle::BattleScriptCommand> execute(BattleState& state, std::optional<BattlerSlot> actor,
                                                     const battle::Action& action) override {
        const auto* command = std::get_if<CommandAction>(&action);
        if (command == nullptr || !actor) {
            return {};
        }
        for (int index = 0; index < battle::kBattlerSlots; ++index) {
            const BattlerSlot target = BattlerSlot::fromIndex(index);
            if (command->targets.has(target) && state.at(target).present) {
                hit(state.at(target), actor->isCharacter() ? partyDamage : monsterDamage);
            }
        }
        return {};
    }

    void runAi(BattleState& state, BattlerSlot actor) override {
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const BattlerSlot target = BattlerSlot::character(position);
            if (state.alive.has(target)) {
                battle::addAction(state, actor,
                                  CommandAction{.command = BattleCommandId::FIGHT, .targets = BattlerSet::of(target)});
                return;
            }
        }
    }

    bool continueBattleEnd(BattleState&, const battle::BattleOutcome& outcome) override {
        ends.push_back(outcome);
        return true;
    }
};

std::string nameOf(const BattleRequest& request) {
    return std::visit(
        [](const auto& r) -> std::string {
            using T = std::decay_t<decltype(r)>;
            if constexpr (std::is_same_v<T, battle::OpenBattleMenu>) return "OpenBattleMenu";
            else if constexpr (std::is_same_v<T, battle::CloseBattleMenu>) return "CloseBattleMenu";
            else if constexpr (std::is_same_v<T, battle::RefreshBattleMenu>) return "RefreshBattleMenu";
            else if constexpr (std::is_same_v<T, battle::RunBattleScript>) return "RunBattleScript";
            else if constexpr (std::is_same_v<T, battle::RefreshMonsterNames>) return "RefreshMonsterNames";
            else if constexpr (std::is_same_v<T, battle::OpenBattleScene>) return "OpenBattleScene";
            else if constexpr (std::is_same_v<T, battle::ScrollFinalBattleBackground>) return "ScrollFinalBattleBackground";
            else return "CloseBattleScene";
        },
        request);
}

// Drive the battle as a presentation that plays every script at once and a player who answers
// every menu with a Fight at the first monster standing. Returns every request, in order.
std::vector<BattleRequest> playOut(BattleSim& battle, int frames) {
    std::vector<BattleRequest> log;
    std::vector<battle::PlayerAction> answers;
    for (int frame = 0; frame < frames && !battle.result(); ++frame) {
        battle.tick(BattleInput{.playerActions = std::exchange(answers, {})});
        for (BattleRequest& request : battle.takeRequests()) {
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                for (int position = 0; position < battle::kMonsterSlots; ++position) {
                    const BattlerSlot monster = BattlerSlot::monster(position);
                    if (battle.state().alive.has(monster)) {
                        answers.push_back({.character = menu->character,
                                           .command = BattleCommandId::FIGHT,
                                           .targets = BattlerSet::of(monster)});
                        break;
                    }
                }
            }
            log.push_back(std::move(request));
        }
    }
    return log;
}

battle::BattleStart startFor(FormationId formation) {
    battle::BattleStart start;
    start.formation = FormationRef::of(formation);
    return start;
}

TEST(BattleSim, TimeRunsThroughAnAnimationWhileTheLoopWaits) {
    // ExecBtlGfx $04 blocks the loop while UpdateBattleTime keeps running from the graphics
    // program's frame wait (:392-439).
    battle::NullExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    battle.takeRequests();
    const std::uint16_t turnsBefore = battle.state().turnCounter;
    const std::uint8_t rngBefore = battle.state().rng.position();
    for (int frame = 0; frame < 20; ++frame) {
        battle.tick(BattleInput{.timeRunning = true, .presentationIdle = false});
    }
    EXPECT_EQ(battle.state().turnCounter, turnsBefore + 10);  // one time update every two frames
    // The loop took no step: its once-a-step advance of the random numbers never ran, and only the
    // time updates' own draws (none in ten updates of an opening battle) could move it.
    EXPECT_EQ(battle.state().rng.position(), rngBefore);
}

TEST(BattleSim, TheBytesTheFirstMembersSheetLeftAreTakenInBeforeTheStep) {
    // The graphics program's frame comes before the loop's body (battle_main.asm:72-73, btlgfx_main.asm:392-409):
    // what a load or a redraw of the first party member's sheet left past the records is what the step reads.
    struct Watching : battle::NullExecutor {
        std::optional<battle::PastTheRecords> seen;
        std::vector<battle::BattleScriptCommand> execute(BattleState& state, std::optional<BattlerSlot>,
                                                         const battle::Action&) override {
            seen = state.pastTheRecords;
            return {};
        }
    };
    Watching executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    // An action for the loop's next step to run.
    battle::addImmediateAction(battle.state(),
                               battle::SpellWithoutCaster{.spell = AttackId::LIFE, .target = BattlerSlot::monster(0)});
    battle::PastTheRecords left;
    left.weaponBelowTheFirst = static_cast<ItemId>(0xA7);
    left.recordForNoRecord.hp = 0x1234;
    battle.tick(BattleInput{.pastTheRecords = left});
    ASSERT_TRUE(executor.seen.has_value());
    EXPECT_EQ(*executor.seen, left);
    EXPECT_EQ(battle.state().pastTheRecords, left);

    // A tick with none leaves the battle's own bytes.
    battle.state().pastTheRecords.maxHpHighByteBelowTheFirst = 0x40;
    battle.tick(BattleInput{});
    EXPECT_EQ(battle.state().pastTheRecords.maxHpHighByteBelowTheFirst, 0x40);

    // They are taken on a tick the loop does not step, too.
    battle::PastTheRecords later;
    later.maxMpHighByteBelowTheFirst = 0x80;
    battle.tick(BattleInput{.presentationIdle = false, .pastTheRecords = later});
    EXPECT_EQ(battle.state().pastTheRecords, later);
}

TEST(BattleSim, TheActorTheFrameLeavesIsTakenEachTick) {
    // A refresh reads the byte last left below the first record (RecordBelowTheFirst::actor): the frame's work's
    // when the host hands one, the frame interrupt's when it hands none. Each tick takes the frame's own, before
    // its step, and keeps none from a tick before.
    constexpr std::uint8_t kCommandTheClockTookIn = 0x1D;
    battle::NullExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(battle.state().actorLeftBelowTheRecords, std::nullopt);
    battle.tick(BattleInput{.actorLeftBelowTheRecords = kCommandTheClockTookIn});
    EXPECT_EQ(battle.state().actorLeftBelowTheRecords, kCommandTheClockTookIn);
    battle.tick(BattleInput{});
    EXPECT_EQ(battle.state().actorLeftBelowTheRecords, std::nullopt);
    // On a tick the loop does not step, too.
    battle.tick(BattleInput{.presentationIdle = false, .actorLeftBelowTheRecords = kCommandTheClockTookIn});
    EXPECT_EQ(battle.state().actorLeftBelowTheRecords, kCommandTheClockTookIn);
}

TEST(BattleSim, StoppedTimeHoldsTheGaugesButTheLoopStillSteps) {
    battle::NullExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    const std::uint16_t turnsBefore = battle.state().turnCounter;
    const std::uint8_t rngBefore = battle.state().rng.position();
    battle.tick(BattleInput{.timeRunning = false, .presentationIdle = true});
    battle.tick(BattleInput{.timeRunning = false, .presentationIdle = true});
    EXPECT_EQ(battle.state().turnCounter, turnsBefore);
    EXPECT_NE(battle.state().rng.position(), rngBefore);
}

TEST(BattleSim, ARandomRageTakenInOnAnOpeningFramePicksFromTheStartsPosition) {
    // The opening's frames run the clock (WaitFrame btlgfx_main.asm:425-439), so a record that lands on one is taken
    // in with the random numbers where the start's rolls left them; the loop's first advance comes as the loop is
    // entered (BattleLoop :67-68), on the first frame the presentation is idle, before that frame's clock.
    struct Rager : battle::NullExecutor {
        AttackId chooseRageAttack(BattleState& state, BattlerSlot rager, AttackId) override {
            return battle::chooseRageAttack(state, rager);
        }
    };
    Rager executor;
    const battle::BattleStart start = startFor(FormationId::LOBO);
    BattleSim battle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    battle.takeRequests();
    const std::uint8_t startsPosition = positionTheStartsRollsLeave(start, battle.state());
    const std::vector<MonsterId> known{MonsterId::GUARD, MonsterId::SOLDIER, MonsterId::TEMPLAR};
    battle.state().ragesKnown = known;

    const BattlerSlot terra = BattlerSlot::character(0);
    battle.tick(BattleInput{.timeRunning = true,
                            .presentationIdle = false,
                            .playerActions = {{.character = terra,
                                               .command = BattleCommandId::RAGE,
                                               .attack = AttackId::NONE,
                                               .targets = BattlerSet::of(BattlerSlot::monster(0))}}});
    const std::size_t pick = (rngByte(static_cast<std::uint8_t>(startsPosition + 1)) * known.size()) >> 8;
    EXPECT_EQ(battle.state().at(terra).fightsAs, known[pick]);
    // The pick and its coin.
    EXPECT_EQ(battle.state().rng.position(), static_cast<std::uint8_t>(startsPosition + 2));

    // The first idle tick enters the loop, and its step plays Terra's ready stance, waiting on its script.
    battle.tick(BattleInput{.timeRunning = true, .presentationIdle = true});
    ASSERT_TRUE(battle.state().waitingForScript.has_value());
    EXPECT_EQ(battle.state().rng.position(), static_cast<std::uint8_t>(startsPosition + 3));
    // The script done, the step ends with its own advance.
    battle.tick(BattleInput{.timeRunning = true, .presentationIdle = true});
    EXPECT_FALSE(battle.state().waitingForScript.has_value());
    EXPECT_EQ(battle.state().rng.position(), static_cast<std::uint8_t>(startsPosition + 4));
}

TEST(BattleSim, AJumpAnsweredInTheOpeningFacesTheBattleMessagesTargets) {
    // A Jump's ready stance faces the targets the top place holds (_gaugefull :5773-5780). Through the opening the
    // start's battle message holds it (InitBattle :6158-6161), storing the slots the setup in force seats — Gau
    // coming back takes the first empty one (InitParty :7812-7830) — over the byte the field left above them.
    constexpr std::uint8_t kFieldsByte = 0x8F;
    std::optional<FormationId> roomForGau;
    for (const FormationEntry& entry : formations()) {
        const FormationAux& aux = getFormationAux(entry.id);
        if (entry.id < FormationId::UNUSED_574 && entry.record.slotEmpty(battle::kMonsterSlots - 1) &&
            !entry.record.slotEmpty(0) && static_cast<int>(entry.record.monsterId(0)) < 256 &&
            !aux.characterAiEnabled() && !aux.preemptiveDisabled() && (aux.backPossible() || aux.pincerPossible())) {
            roomForGau = entry.id;
            break;
        }
    }
    ASSERT_TRUE(roomForGau.has_value());
    game::Party party = threeMembers();
    party.characters[7] = startingRecord(CharacterPropId::GAU);
    const BattlerSlot terra = BattlerSlot::character(0);
    battle::NullExecutor executor;
    for (std::uint8_t frames = 0; frames < 60; ++frames) {
        battle::BattleStart start = startFor(*roomForGau);
        start.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, /*onTheVeldt=*/true, false);
        start.targetsMonstersByteAtEntry = kFieldsByte;
        start.playTimeFrames = frames;
        BattleSim battle(start, party, {}, noNames(), noSprites(), executor);
        if (battle.state().immediateActions.empty()) {
            continue;
        }
        battle.takeRequests();
        battle.state().at(terra).gauge.setNearlyFull();
        battle.tick(BattleInput{.timeRunning = true,
                                .presentationIdle = false,
                                .playerActions = {{.character = terra,
                                                   .command = BattleCommandId::JUMP,
                                                   .targets = BattlerSet::of(BattlerSlot::monster(0))}}});
        std::optional<BattlerSet> faced;
        for (int frame = 0; frame < 200 && !faced; ++frame) {
            battle.tick(BattleInput{.timeRunning = true, .presentationIdle = true});
            for (const BattleRequest& request : battle.takeRequests()) {
                const auto* script = std::get_if<battle::RunBattleScript>(&request);
                if (script == nullptr) {
                    continue;
                }
                for (const battle::BattleScriptCommand& command : script->commands) {
                    const auto* stance = std::get_if<battle::ReadyStance>(&command);
                    if (stance != nullptr && stance->actor == terra && stance->command == BattleCommandId::JUMP) {
                        faced = stance->targets;
                    }
                }
            }
        }
        ASSERT_TRUE(faced.has_value());
        EXPECT_EQ(faced->characters.bits, 0x08);  // Gau's slot
        EXPECT_EQ(faced->monsters.bits, kFieldsByte);
        return;
    }
    FAIL() << "no start made a battle message";
}

TEST(BattleSim, AScriptedBattleToAWin) {
    HitsExecutor executor;
    executor.partyDamage = 9999;
    executor.monsterDamage = 1;
    game::Party party = threeMembers();
    BattleSim battle(startFor(FormationId::LOBO), party, {}, noNames(), noSprites(), executor);
    const auto log = playOut(battle, 6000);
    ASSERT_TRUE(battle.result().has_value());
    EXPECT_TRUE(std::holds_alternative<battle::BattleWon>(battle.result()->outcome));
    ASSERT_EQ(executor.ends.size(), 1u);

    // The request log: the scene opens, menus open as gauges fill, every turn plays its script,
    // and the scene closes last.
    std::vector<std::string> names;
    std::string sequence;
    for (const auto& request : log) {
        names.push_back(nameOf(request));
        sequence += names.back() + " ";
    }
    RecordProperty("requests", sequence);
    ASSERT_FALSE(names.empty());
    EXPECT_EQ(names.front(), "OpenBattleScene");
    EXPECT_EQ(names.back(), "CloseBattleScene");
    const auto firstMenu = std::find(names.begin(), names.end(), "OpenBattleMenu");
    ASSERT_NE(firstMenu, names.end());
    EXPECT_NE(std::find(firstMenu, names.end(), "RunBattleScript"), names.end());

    // The party is handed back with the HP the monsters' hits left.
    const BattleState& state = battle.state();
    for (int position = 0; position < 3; ++position) {
        const battle::Battler& member = state.at(BattlerSlot::character(position));
        EXPECT_EQ(battle.result()->party.characters[*member.record].hp, member.hp);
    }
}

TEST(BattleSim, AScriptedBattleToALoss) {
    HitsExecutor executor;
    executor.partyDamage = 0;
    executor.monsterDamage = 9999;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    const auto log = playOut(battle, 20000);
    ASSERT_TRUE(battle.result().has_value());
    const auto* lost = std::get_if<battle::BattleLost>(&battle.result()->outcome);
    ASSERT_NE(lost, nullptr);
    EXPECT_EQ(lost->message, battle::kMessageAnnihilated);
    EXPECT_TRUE(battle.result()->switches.isSet(game::kPartyDefeatedSwitch));
    EXPECT_EQ(nameOf(log.back()), "CloseBattleScene");
    for (int position = 0; position < 3; ++position) {
        const auto& member = battle.state().at(BattlerSlot::character(position));
        EXPECT_TRUE(battle.result()->party.characters[*member.record].status.has(StatusId::DEAD));
    }
}

TEST(BattleSim, AWonFinalBattleStageScrollsOnToTheNext) {
    // CheckFinalBattle :12245-12262 into BattleEnd_06 :12204-12239: the battle does not end; the
    // background scrolls, and the next stage arrives with its own script.
    HitsExecutor executor;
    executor.partyDamage = 65535;
    executor.monsterDamage = 0;
    battle::BattleStart start = startFor(kFinalBattleFormations[0]);
    start.finalBattleOrder = {0, 1, 2};
    BattleSim battle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    std::vector<std::string> names;
    std::vector<battle::PlayerAction> answers;
    for (int frame = 0; frame < 20000 && battle.state().formation == kFinalBattleFormations[0]; ++frame) {
        battle.tick(BattleInput{.playerActions = std::exchange(answers, {})});
        for (BattleRequest& request : battle.takeRequests()) {
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character, .command = BattleCommandId::FIGHT,
                                   .targets = battle.state().alive.monstersOnly()});
            }
            names.push_back(nameOf(request));
        }
    }
    EXPECT_FALSE(battle.result().has_value());
    EXPECT_EQ(battle.state().formation, kFinalBattleFormations[1]);
    ASSERT_GE(names.size(), 2u);
    std::string tail;
    for (std::size_t i = names.size() > 6 ? names.size() - 6 : 0; i < names.size(); ++i) tail += names[i] + " ";
    EXPECT_EQ(names[names.size() - 2], "ScrollFinalBattleBackground") << tail;
    EXPECT_EQ(names.back(), "RunBattleScript");
    ASSERT_EQ(executor.ends.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<battle::BattleEnded>(executor.ends[0]));
}

TEST(BattleSim, TheNextStageStartsAsTheScrollsFramesEndWithTheClocksStepped) {
    // BtlGfx_0c btlgfx_main.asm:120-149 spends kFinalBattleScrollFrames frames with battle time stopped, and the
    // next stage's start, entered as it returns, crosses one more frame's interrupt before it seeds its random
    // numbers from the play clock (InitBattle :6056-6067, :6088-6090): the stage starts on the tick
    // kFramesFromTheScrollToTheNextStage ticks after the stage's end, the play clock and the frame count stepped
    // on every one of them and nothing else of battle time run.
    HitsExecutor executor;
    executor.partyDamage = 65535;
    executor.monsterDamage = 0;
    battle::BattleStart start = startFor(kFinalBattleFormations[0]);
    start.finalBattleOrder = {0, 1, 2};
    BattleSim battle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    std::vector<battle::PlayerAction> answers;
    bool scrolled = false;
    for (int frame = 0; frame < 20000 && !scrolled; ++frame) {
        battle.tick(BattleInput{.playerActions = std::exchange(answers, {})});
        for (BattleRequest& request : battle.takeRequests()) {
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character, .command = BattleCommandId::FIGHT,
                                   .targets = battle.state().alive.monstersOnly()});
            }
            scrolled = scrolled || std::holds_alternative<battle::ScrollFinalBattleBackground>(request);
        }
    }
    ASSERT_TRUE(scrolled);
    ASSERT_EQ(battle.state().formation, kFinalBattleFormations[0]);
    const std::uint8_t frameCountAtTheEnd = battle.state().frameCount;
    const std::uint8_t gaugeAtTheEnd = battle.state().at(BattlerSlot::character(0)).gauge.meter();
    for (int tick = 1; tick < battle::kFramesFromTheScrollToTheNextStage; ++tick) {
        battle.tick(BattleInput{.timeRunning = true, .presentationIdle = true});
        EXPECT_EQ(battle.state().formation, kFinalBattleFormations[0]) << tick;
        EXPECT_TRUE(battle.takeRequests().empty()) << tick;
    }
    EXPECT_EQ(battle.state().frameCount,
              static_cast<std::uint8_t>(frameCountAtTheEnd + battle::kFramesFromTheScrollToTheNextStage - 1));
    EXPECT_EQ(battle.state().at(BattlerSlot::character(0)).gauge.meter(), gaugeAtTheEnd);
    battle.tick(BattleInput{.timeRunning = true, .presentationIdle = true});
    EXPECT_EQ(battle.state().formation, kFinalBattleFormations[1]);
    EXPECT_EQ(battle.state().frameCount,
              static_cast<std::uint8_t>(frameCountAtTheEnd + battle::kFramesFromTheScrollToTheNextStage));
    const std::vector<BattleRequest> requests = battle.takeRequests();
    ASSERT_EQ(requests.size(), 1u);
    EXPECT_TRUE(std::holds_alternative<battle::RunBattleScript>(requests.front()));
    EXPECT_FALSE(battle.result().has_value());
}

// HitsExecutor's hits, with the Morph meter run down on every time update and the battle's end played by
// the battle's own rules (battle/morph.h, battle/battle_end.h).
struct EndingExecutor : HitsExecutor {
    void tickMorph(BattleState& state, BattlerSlot slot) override { battle::runDownMorph(state, slot); }
    bool continueBattleEnd(BattleState& state, const battle::BattleOutcome& outcome) override {
        return battle::continueBattleEnd(state, *this, outcome);
    }
};

// The frames a script holding one wait and nothing else asks for, the graphics program's own or the
// battle's; nothing for any other script.
std::optional<int> waitFrames(const battle::RunBattleScript& script) {
    if (script.commands.size() != 1) {
        return std::nullopt;
    }
    if (const auto* wait = std::get_if<battle::Wait>(&script.commands.front())) {
        return wait->frames;
    }
    if (const auto* wait = std::get_if<battle::BattleWait>(&script.commands.front())) {
        return wait->frames;
    }
    return std::nullopt;
}

TEST(BattleSim, TheNextFinalBattleStageCountsOnFromThePlayClockTheEndLeft) {
    // RestartBattle runs InitBattle again (:63-64): the next stage's random numbers start from the play
    // clock's frames as the stage's end left them (:6088-6090), and the frame counter counts on.
    EndingExecutor executor;
    executor.partyDamage = 65535;
    battle::BattleStart start = startFor(kFinalBattleFormations[0]);
    start.finalBattleOrder = {0, 1, 2};
    BattleSim battle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    std::vector<battle::PlayerAction> answers;
    int playing = 0;
    std::uint8_t clockBefore = 0;
    std::uint8_t framesBefore = 0;
    for (int frame = 0; frame < 20000 && battle.state().formation == kFinalBattleFormations[0]; ++frame) {
        clockBefore = battle.state().playClockFrames;
        framesBefore = battle.state().frameCount;
        const bool idle = playing <= 1;
        playing = std::max(0, playing - 1);
        battle.tick(BattleInput{.presentationIdle = idle, .playerActions = std::exchange(answers, {})});
        for (BattleRequest& request : battle.takeRequests()) {
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character, .command = BattleCommandId::FIGHT,
                                   .targets = battle.state().alive.monstersOnly()});
            } else if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
                playing += waitFrames(*script).value_or(2);
            }
        }
    }
    ASSERT_EQ(battle.state().formation, kFinalBattleFormations[1]);
    // The stage that finished stepped both on the tick it ended; the next counts on from there.
    const auto stepped = [](std::uint8_t clock) { return static_cast<std::uint8_t>(clock == 60 ? 1 : clock + 1); };
    EXPECT_EQ(battle.state().playClockFrames, stepped(clockBefore));
    EXPECT_EQ(battle.state().frameCount, static_cast<std::uint8_t>(framesBefore + 1));
    EXPECT_GT(battle.state().playClockFrames, 1) << "the end's frames are on the clock";
}

TEST(BattleSim, ThePlayersChoicesComeInWithTheTick) {
    battle::NullExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    battle.tick(BattleInput{.playerActions = {{.character = BattlerSlot::character(1),
                                               .command = BattleCommandId::FIGHT}}});
    EXPECT_TRUE(battle.state().chosenActions.empty());
    ASSERT_EQ(battle.state().at(BattlerSlot::character(1)).actions.size(), 1u);
    EXPECT_EQ(std::get<CommandAction>(battle.state().at(BattlerSlot::character(1)).actions[0]).command,
              BattleCommandId::FIGHT);
}

// Tick `battle` as a presentation that plays each script over frames of its own — a Wait for its frames,
// any other script for `scriptFrames` — battle time running on every tick when `timeRunning`, the last
// frame of the last script playing on an idle tick. Ticks until the party is handed back, at most `ticks`
// times, calling `watch(tick, framesAsked)` after each with the frames the tick's scripts asked for;
// returns every request.
template <typename Watch>
std::vector<BattleRequest> playScripts(BattleSim& battle, int scriptFrames, bool timeRunning, int ticks, Watch watch) {
    std::vector<BattleRequest> log;
    int playing = 0;
    for (int tick = 0; tick < ticks && !battle.result(); ++tick) {
        const bool idle = playing <= 1;
        playing = std::max(0, playing - 1);
        battle.tick(BattleInput{.timeRunning = timeRunning, .presentationIdle = idle});
        int asked = 0;
        for (BattleRequest& request : battle.takeRequests()) {
            if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
                asked += waitFrames(*script).value_or(scriptFrames);
            }
            log.push_back(std::move(request));
        }
        playing += asked;
        watch(tick, asked);
    }
    return log;
}

// The battle's end begun by hand: the battle has just been won.
void won(BattleSim& battle) {
    battle.takeRequests();
    battle.state().outcome = battle::BattleWon{};
}

// Terra (party slot 0) in Morph with `counter` left on its meter, run down by kMorphSpeed on every time
// update, from a supply of kMorphSupply.
constexpr std::uint16_t kMorphSpeed = 0x0100;
constexpr std::uint8_t kMorphSupply = 200;
void morphTerra(BattleSim& battle, std::uint16_t counter) {
    BattleState& state = battle.state();
    const BattlerSlot terra = BattlerSlot::character(0);
    state.at(terra).status.set(StatusId::MORPH);
    state.morphedBattler = terra;
    state.morphCounter = counter;
    state.morphCounterSpeed = kMorphSpeed;
    state.party.morphSupply = kMorphSupply;
}

bool partPlayed(const BattleState& state, battle::BattleEndPart part) {
    return state.ending && static_cast<int>(state.ending->next) > static_cast<int>(part);
}

TEST(BattleSim, ABattlesEndTakesTheFramesItsScriptsTake) {
    // The wrap-up's 32 frame waits are 32 frames of the battle's clock (BtlGfx_01 btlgfx_main.asm:392-409,
    // _c24903 :12076-12080): the hands are put away 32 frames after the menus close, battle time running on
    // each.
    EndingExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    won(battle);
    std::optional<std::uint64_t> framesAtTheWait;
    std::optional<std::uint64_t> framesPutAway;
    std::optional<std::uint16_t> turnsAtTheWait;
    std::optional<std::uint16_t> turnsPutAway;
    playScripts(battle, 1, true, 400, [&](int, int) {
        const BattleState& state = battle.state();
        if (!framesAtTheWait && partPlayed(state, battle::BattleEndPart::CloseMenus)) {
            framesAtTheWait = state.frameCount;
            turnsAtTheWait = state.turnCounter;
        }
        if (!framesPutAway && partPlayed(state, battle::BattleEndPart::PutAway)) {
            framesPutAway = state.frameCount;
            turnsPutAway = state.turnCounter;
        }
    });
    ASSERT_TRUE(battle.result().has_value());
    ASSERT_TRUE(framesAtTheWait && framesPutAway);
    EXPECT_EQ(*framesPutAway - *framesAtTheWait, 32u);
    EXPECT_EQ(*turnsPutAway - *turnsAtTheWait, 16) << "a time update every two frames";
}

TEST(BattleSim, ThePartyIsHandedBackOnlyOnceTheEndsLastScriptHasPlayed) {
    EndingExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    won(battle);
    int lastAskedTick = -1;
    int lastAsked = 0;
    std::vector<bool> handedBack;
    playScripts(battle, 3, true, 600, [&](int tick, int asked) {
        handedBack.push_back(battle.result().has_value());
        if (asked > 0) {
            lastAskedTick = tick;
            lastAsked = asked;
        }
    });
    ASSERT_TRUE(battle.result().has_value());
    ASSERT_GE(lastAskedTick, 0);
    // The party is handed back on the tick the end's last script plays its last frame, and not before.
    for (int tick = 0; tick < static_cast<int>(handedBack.size()) - 1; ++tick) {
        EXPECT_FALSE(handedBack[static_cast<std::size_t>(tick)]) << "tick " << tick;
    }
    EXPECT_TRUE(handedBack.back());
    EXPECT_EQ(static_cast<int>(handedBack.size()) - 1, lastAskedTick + lastAsked);
}

TEST(BattleSim, AMorphRunningOutInTheWrapUpsWaitLeavesTheSupplyAtNothing) {
    // SaveMorphCounter keeps the supply as the meter stands at the wrap-up (:12064, :1762-1771); a meter
    // that then runs out in the wait saves it again by a meter of nothing (DecMorphCounter :2815-2829).
    EndingExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    won(battle);
    morphTerra(battle, 12 * kMorphSpeed);
    bool morphedAtTheWait = false;
    bool morphedWhenPutAway = true;
    std::uint8_t savedAtTheWait = 0;
    bool waited = false;
    bool putAway = false;
    playScripts(battle, 4, true, 400, [&](int, int) {
        const BattleState& state = battle.state();
        if (!waited && partPlayed(state, battle::BattleEndPart::CloseMenus)) {
            waited = true;
            morphedAtTheWait = state.morphedBattler.has_value();
            savedAtTheWait = state.party.morphSupply;
        }
        if (!putAway && partPlayed(state, battle::BattleEndPart::PutAway)) {
            putAway = true;
            morphedWhenPutAway = state.morphedBattler.has_value();
        }
    });
    ASSERT_TRUE(battle.result().has_value());
    ASSERT_TRUE(morphedAtTheWait) << "the meter ran out before the wrap-up";
    EXPECT_GT(savedAtTheWait, 0);
    EXPECT_FALSE(morphedWhenPutAway) << "the meter ran out in the wait";
    EXPECT_EQ(battle.result()->party.morphSupply, 0);
}

// The first battle that gives magic points.
FormationId aFormationWithMagicPoints() {
    for (std::uint16_t battle = 0; battle < kBattleMagicPoints.size(); ++battle) {
        if (magicPointsForBattle(battle) != 0) {
            return static_cast<FormationId>(battle);
        }
    }
    return FormationId::LOBO;
}

TEST(BattleSim, AMorphRunningOutAfterTheMagicPointsAreAddedLeavesTheSupplyAtNothing) {
    // A won battle adds Terra's share of the magic points to the supply (:15377-15388); a meter running out
    // in the frames of the messages after it saves the supply by a meter of nothing.
    EndingExecutor executor;
    game::BattleSwitches switches;
    switches.set(game::kMagicPointsEarnedSwitch);
    const FormationId formation = aFormationWithMagicPoints();
    BattleSim battle(startFor(formation), threeMembers(), switches, noNames(), noSprites(), executor);
    ASSERT_NE(magicPointsForBattle(static_cast<std::uint16_t>(formation)), 0);
    won(battle);
    // Through the step back, the celebration and the wait (40, 40 and 32 frames: 56 time updates), and out
    // in the 40 frames of the magic points' message.
    constexpr int kScriptFrames = 40;
    morphTerra(battle, 64 * kMorphSpeed);
    std::optional<std::uint8_t> afterTheMagicPoints;
    bool morphedAfterTheMagicPoints = false;
    playScripts(battle, kScriptFrames, true, 1000, [&](int, int) {
        const BattleState& state = battle.state();
        if (!afterTheMagicPoints && partPlayed(state, battle::BattleEndPart::Rewards)) {
            afterTheMagicPoints = state.party.morphSupply;
            morphedAfterTheMagicPoints = state.morphedBattler.has_value();
        }
    });
    ASSERT_TRUE(battle.result().has_value());
    ASSERT_TRUE(afterTheMagicPoints.has_value());
    ASSERT_TRUE(morphedAfterTheMagicPoints) << "the meter ran out before the magic points were added";
    EXPECT_GT(*afterTheMagicPoints, 0);
    EXPECT_EQ(battle.result()->party.morphSupply, 0);
}

TEST(BattleSim, AMorphThatDoesNotRunOutKeepsTheSupplyTheWrapUpSaved) {
    EndingExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    won(battle);
    morphTerra(battle, 0xFF00);
    std::optional<std::uint8_t> saved;
    std::optional<std::uint16_t> meterAtTheWait;
    playScripts(battle, 4, true, 400, [&](int, int) {
        const BattleState& state = battle.state();
        if (!saved && partPlayed(state, battle::BattleEndPart::CloseMenus)) {
            saved = state.party.morphSupply;
            meterAtTheWait = state.morphCounter;
        }
    });
    ASSERT_TRUE(battle.result().has_value());
    ASSERT_TRUE(saved && meterAtTheWait);
    EXPECT_EQ(*saved, kMorphSupply * (*meterAtTheWait >> 8) / 256);
    EXPECT_EQ(battle.result()->party.morphSupply, *saved);
}

std::string describe(const BattleRequest& request) {
    std::string text = nameOf(request);
    if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
        text += " of " + std::to_string(script->commands.size());
        if (const std::optional<int> wait = waitFrames(*script)) {
            text += ", a wait of " + std::to_string(*wait);
        }
    } else if (const auto* close = std::get_if<battle::CloseBattleMenu>(&request)) {
        text += " " + std::to_string(close->character.position());
    }
    return text;
}

TEST(BattleSim, TheEndPlayedPartByPartAsksForWhatTheWholeEndAsksFor) {
    // With battle time stopped nothing changes between the parts: the end played a part a tick asks for the
    // same requests, in the same order, as playBattleEnd() playing it whole.
    EndingExecutor executor;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    won(battle);
    BattleState whole = battle.state();
    battle::playBattleEnd(whole, executor, battle::BattleWon{});
    const std::vector<BattleRequest> parts = playScripts(battle, 2, false, 400, [](int, int) {});
    ASSERT_TRUE(battle.result().has_value());
    ASSERT_FALSE(parts.empty());
    EXPECT_EQ(nameOf(parts.back()), "CloseBattleScene");
    ASSERT_EQ(whole.requests.size(), parts.size() - 1);
    for (std::size_t i = 0; i < whole.requests.size(); ++i) {
        EXPECT_EQ(describe(parts[i]), describe(whole.requests[i])) << "request " << i;
    }
    EXPECT_EQ(battle.result()->party.characters[0].experience, whole.party.characters[0].experience);
}

TEST(BattleSim, NothingRunsOnceTheBattleIsOver) {
    HitsExecutor executor;
    executor.partyDamage = 9999;
    BattleSim battle(startFor(FormationId::LOBO), threeMembers(), {}, noNames(), noSprites(), executor);
    playOut(battle, 6000);
    ASSERT_TRUE(battle.result().has_value());
    const std::uint16_t turns = battle.state().turnCounter;
    battle.tick(BattleInput{});
    EXPECT_EQ(battle.state().turnCounter, turns);
    EXPECT_TRUE(battle.takeRequests().empty());
}


// --- a battle that can jump past a table --------------------------------------------------------

// Terra against Lobo, her record holding a command row past the battle's fifty-two command bodies, so the battle can
// reach a jump past the command table (battle::jumpsArePossible()).
game::Party terraWithACommandPastTheTable() {
    game::Party party = battleWithParty({CharacterPropId::TERRA}).party;
    party.characters[static_cast<std::size_t>(CharacterPropId::TERRA)].commands[3] =
        static_cast<BattleCommandId>(battle::kCommandTableRows);
    return party;
}

battle::BattleStart againstLobo() {
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    return start;
}

// A battle that can reach a jump is run on the cartridge's battle program beside the port's from the first tick: the
// run begins before that tick's frame, parks at the opening's graphics call and spends the tick's frame on it, and a
// battle that cannot reach one has no run.
TEST(BattleSimRun, ARunKeptInStepBeginsOnTheFirstTick) {
    const IngestedCartridge cartridge = ingestVanilla();
    OSTINATO_REQUIRE_CARTRIDGE(cartridge);
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, noNames(), noSprites());
    battle::BattleStart start = againstLobo();
    start.cartridgeImage = cartridge.content->image;
    start.aiScriptPointers = cartridge.content->aiScriptPointers;

    BattleSim none(start, battleWithParty({CharacterPropId::TERRA}).party, {}, noNames(),
                   noSprites(), executor);
    EXPECT_EQ(none.run(), nullptr);

    BattleSim battle(start, terraWithACommandPastTheTable(), {}, noNames(), noSprites(), executor);
    ASSERT_NE(battle.run(), nullptr);
    EXPECT_FALSE(battle.run()->begun());
    battle.tick(BattleInput{.timeRunning = false, .presentationIdle = false});
    EXPECT_TRUE(battle.run()->begun());
    EXPECT_EQ(battle.run()->course(), cartridge::HandedCourse::Running);
    EXPECT_EQ(battle.run()->parkedAnswer(), cartridge::Battle::Answer::TheOpening);
    EXPECT_EQ(battle.run()->framesSpent(), 1u);
    EXPECT_EQ(battle.run()->framesRun(), 1u);
    EXPECT_FALSE(battle.shownFromTheCartridge());
}

// A battle whose step jumps past a table with no cartridge image to run on from there throws, naming the image.
TEST(BattleSimRun, AHandOverWithNoImageThrows) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, noNames(), noSprites());
    BattleSim battle(againstLobo(), terraWithACommandPastTheTable(), {}, noNames(), noSprites(),
                     executor);
    ASSERT_EQ(battle.run(), nullptr);
    const auto past = static_cast<BattleCommandId>(battle::kCommandTableRows);
    std::vector<battle::PlayerAction> answers;
    bool threw = false;
    for (int frame = 0; frame < 2000 && !threw; ++frame) {
        try {
            battle.tick(BattleInput{.playerActions = std::exchange(answers, {})});
        } catch (const std::logic_error& error) {
            threw = std::string{error.what()}.find("BattleStart::cartridgeImage") != std::string::npos;
            break;
        }
        for (const BattleRequest& request : battle.takeRequests()) {
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character,
                                   .command = past,
                                   .targets = BattlerSet::of(BattlerSlot::monster(0))});
            }
        }
    }
    EXPECT_TRUE(threw);
}


// A presentation that plays each request's frames as the graphics program spends them: the opening's eight with no
// clock, a script's four-frame tail with a look refreshed on each (and the celebration's two fanfare frames before
// battle event 1), a wait's own frames, a name redraw's one frame with no look, the final battle's scroll with no
// clock, and the loop's frame wait with a look refreshed while the battle has no outcome. It is idle on a request's
// last frame and on a frame with nothing to play. Each frame names the graphics call whose answer the cartridge spends
// it on.
class FramesPlayed {
public:
    using Answer = cartridge::Battle::Answer;

    struct Next {
        BattleInput input;
        std::vector<Answer> spentOn;
    };

    Next next(std::vector<battle::PlayerAction> answers, bool hasAnOutcome) {
        Next next{.input = {.timeRunning = true, .presentationIdle = true, .playerActions = std::move(answers)}};
        if (queue_.empty()) {
            next.input.lookRefreshed = !hasAnOutcome;
            next.spentOn = {Answer::TheLoopsWait};
            return next;
        }
        const Frame frame = queue_.front();
        queue_.erase(queue_.begin());
        next.input.timeRunning = frame.clock;
        next.input.lookRefreshed = frame.look;
        next.input.presentationIdle = queue_.empty();
        next.spentOn = frame.spentOn;
        return next;
    }

    void play(const BattleRequest& request) {
        if (std::holds_alternative<battle::OpenBattleScene>(request)) {
            queue_.insert(queue_.end(), 8, Frame{.clock = false, .look = false, .spentOn = {Answer::TheOpening}});
        } else if (const auto* names = std::get_if<battle::RefreshMonsterNames>(&request)) {
            // A redraw spends one frame, the clock running and no look refreshed (UpdateMonsterNames
            // btlgfx_main.asm:331-336); a name update that draws nothing spends none.
            if (names->takesAFrame) {
                queue_.push_back(Frame{.clock = true, .look = false, .spentOn = {Answer::ANamesRedraw}});
            }
        } else if (std::holds_alternative<battle::ScrollFinalBattleBackground>(request)) {
            // The scroll's frames and the one the next stage's start crosses, battle time stopped and no look.
            queue_.insert(queue_.end(), static_cast<std::size_t>(battle::kFramesFromTheScrollToTheNextStage),
                          Frame{.clock = false, .look = false, .spentOn = {Answer::TheScroll}});
        } else if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
            if (const std::optional<battle::OnlyAWait> wait = battle::onlyAWait(*script)) {
                queue_.insert(queue_.end(), static_cast<std::size_t>(wait->frames),
                              Frame{.clock = true,
                                    .look = wait->theBattlesOwn,
                                    .spentOn = {wait->theBattlesOwn ? Answer::AWrapUpWait : Answer::TheCelebration}});
                return;
            }
            const auto* event = std::get_if<battle::BattleEventPlays>(&script->commands.front());
            if (event != nullptr && event->event == battle::kVictoryEvent) {
                queue_.insert(queue_.end(), 2, Frame{.clock = true, .look = false, .spentOn = {Answer::TheCelebration}});
            }
            queue_.insert(queue_.end(), static_cast<std::size_t>(battle::kScriptTailFrames),
                          Frame{.clock = true, .look = true, .spentOn = {Answer::AScript, Answer::TheCelebration}});
        }
    }

private:
    struct Frame {
        bool clock = true;
        bool look = false;
        std::vector<Answer> spentOn;
    };
    std::vector<Frame> queue_;
};

// A battle that can reach a jump and takes none: the run on the cartridge goes with it, a frame at a time, from the
// opening to the close, closes on the field's stack on the frame the port's battle hands its result, and hands back
// what the port's battle hands back.
TEST(BattleSimRun, ARunKeptInStepGoesWithTheBattleToItsClose) {
    const IngestedCartridge cartridge = ingestVanilla();
    OSTINATO_REQUIRE_CARTRIDGE(cartridge);
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, noNames(), noSprites());
    battle::BattleStart start = againstLobo();
    start.cartridgeImage = cartridge.content->image;
    start.aiScriptPointers = cartridge.content->aiScriptPointers;
    BattleSim battle(start, terraWithACommandPastTheTable(), {}, noNames(), noSprites(), executor);
    ASSERT_NE(battle.run(), nullptr);
    FramesPlayed presentation;
    std::vector<battle::PlayerAction> answers;
    int frame = 0;
    int outOfStep = 0;
    for (; frame < 20000 && !battle.result(); ++frame) {
        for (const BattleRequest& request : battle.takeRequests()) {
            presentation.play(request);
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character,
                                   .command = BattleCommandId::FIGHT,
                                   .targets = BattlerSet::of(BattlerSlot::monster(0))});
            }
        }
        FramesPlayed::Next next = presentation.next(std::exchange(answers, {}), battle.state().outcome.has_value());
        // From the second frame on, the run is parked at the call whose answer the frame is spent on; the first
        // frame begins the run.
        if (frame > 0 && std::find(next.spentOn.begin(), next.spentOn.end(), battle.run()->parkedAnswer()) ==
                             next.spentOn.end()) {
            ADD_FAILURE() << "frame " << frame << ": the run is parked at answer "
                          << static_cast<int>(battle.run()->parkedAnswer()) << ", the frame is spent on answer "
                          << static_cast<int>(next.spentOn.front());
            if (++outOfStep == 3) {
                break;
            }
        }
        battle.tick(next.input);
    }
    ASSERT_TRUE(battle.result()) << frame;
    EXPECT_FALSE(battle.shownFromTheCartridge());
    EXPECT_EQ(battle.run()->course(), cartridge::HandedCourse::Ended)
        << "frame " << battle.run()->framesSpent() << ", parked at answer "
        << static_cast<int>(battle.run()->parkedAnswer());
    // What the game keeps from the run is what it keeps from the port's battle, the win the end check decided.
    ASSERT_TRUE(battle.run()->result());
    EXPECT_TRUE(battle.run()->ending() && std::holds_alternative<battle::BattleWon>(*battle.run()->ending()));
    EXPECT_EQ(cartridge::resultDifferences(*battle.result(), *battle.run()->result(),
                                           battle.run()->beginning().fieldDirectPage),
              "");
}

// The items the requests say were obtained, and the "Got" messages their scripts show, in order.
std::vector<ItemId> itemsObtainedIn(const std::vector<BattleRequest>& requests) {
    std::vector<ItemId> items;
    for (const BattleRequest& request : requests) {
        if (const auto* obtained = std::get_if<battle::AddItemObtained>(&request)) {
            items.push_back(obtained->item);
        }
    }
    return items;
}

std::vector<std::uint32_t> itemsToldOfIn(const std::vector<BattleRequest>& requests) {
    std::vector<std::uint32_t> items;
    for (const BattleRequest& request : requests) {
        const auto* script = std::get_if<battle::RunBattleScript>(&request);
        for (const battle::BattleScriptCommand& command : script != nullptr ? script->commands
                                                                            : std::vector<battle::BattleScriptCommand>{}) {
            const auto* message = std::get_if<battle::BattleMessage>(&command);
            if (message != nullptr &&
                (message->message == battle::kMessageGotItem || message->message == battle::kMessageGotItems)) {
                items.push_back(message->firstNumber.value_or(0));
            }
        }
    }
    return items;
}

// A won battle's end as the run kept in step hands it on asks for what the port's own end asks for: the battle program
// adds the M-TekArmor's drop, a Potion every time, through the graphics program's item-obtained command and merges it
// at once (_c26279 :16088-16091), and the port's end obtains and merges a drop with its message alone (dropItems()),
// so the drop asks for no item obtained on either.
TEST(BattleSimRun, ADropInTheRunsEndAsksForNoItemObtained) {
    const IngestedCartridge cartridge = ingestVanilla();
    OSTINATO_REQUIRE_CARTRIDGE(cartridge);
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, noNames(), noSprites());
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::M_TEKARMOR);
    start.cartridgeImage = cartridge.content->image;
    start.aiScriptPointers = cartridge.content->aiScriptPointers;
    // Terra at level 99 with the Illumina, so the battle is won.
    game::Party party = terraWithACommandPastTheTable();
    game::CharacterRecord& terra = party.characters[static_cast<std::size_t>(CharacterPropId::TERRA)];
    terra.level = 99;
    terra.hp = terra.maxHp = 9999;
    terra.vigor = 128;
    terra.weapon = ItemId::ILLUMINA;
    BattleSim battle(start, party, {}, noNames(), noSprites(), executor);
    ASSERT_NE(battle.run(), nullptr);
    FramesPlayed presentation;
    std::vector<battle::PlayerAction> answers;
    std::vector<BattleRequest> portsEnd;
    std::vector<BattleRequest> runsEnd;
    bool won = false;
    // From the tick the port's battle has its outcome, the run's requests are taken before the port's battle takes
    // them, as a run shown at a level-up's jump is.
    const auto take = [&] {
        if (won) {
            for (BattleRequest& request : battle.run()->takeRequests()) {
                runsEnd.push_back(std::move(request));
            }
        }
        for (BattleRequest& request : battle.takeRequests()) {
            presentation.play(request);
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character,
                                   .command = BattleCommandId::FIGHT,
                                   .targets = BattlerSet::of(BattlerSlot::monster(0))});
            }
            if (won) {
                portsEnd.push_back(std::move(request));
            }
        }
    };
    for (int frame = 0; frame < 20000 && !battle.result(); ++frame) {
        take();
        FramesPlayed::Next next = presentation.next(std::exchange(answers, {}), battle.state().outcome.has_value());
        battle.tick(next.input);
        if (!won && battle.state().outcome) {
            won = true;
            battle.run()->show();
        }
    }
    take();
    ASSERT_TRUE(battle.result());
    ASSERT_TRUE(std::holds_alternative<battle::BattleWon>(battle.result()->outcome));
    // Lobo drops an item, and both ends tell of it.
    ASSERT_FALSE(itemsToldOfIn(portsEnd).empty());
    EXPECT_EQ(itemsToldOfIn(runsEnd), itemsToldOfIn(portsEnd));
    EXPECT_EQ(itemsObtainedIn(runsEnd), itemsObtainedIn(portsEnd));
}

// The picture's view of the battle, read off the cells of the run kept in step, is the port's own at every loop frame
// wait the run parks at while the battle has no outcome: the same battle read two ways. The battle is played by the
// presentation, which hands the battle the bytes the first party member's sheet leaves past the records, as a host
// does.
TEST(BattleSimRun, TheRunsViewIsThePortsAtEveryLoopFrameWait) {
    const IngestedCartridge cartridge = ingestVanilla();
    OSTINATO_REQUIRE_CARTRIDGE(cartridge);
    const assets::IngestedContent& content = *cartridge.content;
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, content.text, content.monsterSprites);
    battle::BattleStart start = againstLobo();
    start.cartridgeImage = content.image;
    start.aiScriptPointers = content.aiScriptPointers;
    BattleSim battle(start, terraWithACommandPastTheTable(), {}, content.text, content.monsterSprites, executor);
    ASSERT_NE(battle.run(), nullptr);
    const battle::BattlePresentationContext context{
        .text = content.text, .metrics = content.dialogFont.metrics, .sheets = content.characterSheets};
    battle::BattlePresentationState presentation;
    int compared = 0;
    int differed = 0;
    for (int frame = 0; frame < 20000 && !battle.result() && differed < 3; ++frame) {
        const std::vector<BattleRequest> requests = battle.takeRequests();
        std::vector<battle::PlayerAction> answers;
        for (const BattleRequest& request : requests) {
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character,
                                   .command = BattleCommandId::FIGHT,
                                   .targets = BattlerSet::of(BattlerSlot::monster(0))});
            }
        }
        battle::tickBattlePresentation(presentation, battle.shown(), requests, context,
                                       battle::awaitingKey(presentation));
        BattleInput input = battle::battleInput(presentation);
        input.playerActions = std::move(answers);
        battle.tick(input);
        if (battle.state().outcome || battle.run()->parkedAnswer() != cartridge::Battle::Answer::TheLoopsWait) {
            continue;
        }
        const battle::ShownBattle port = battle.shown();
        const battle::ShownBattle run =
            cartridge::shownBattleFrom(battle.run()->machine(), start.version, port.endingPlayed);
        ++compared;
        if (run != port) {
            ++differed;
            ADD_FAILURE() << "frame " << frame << ": the run's view differs from the port's in" << battle::shownBattleDifferences(run, port);
        }
    }
    ASSERT_TRUE(battle.result());
    EXPECT_GT(compared, 100);
}

// A step that jumps past a table, the cartridge's image given: the cartridge's battle program kept in step takes the
// same jump on the same frame, the port's step and the frame's clock are undone to the state the tick began with, and
// the battle shown is the run's from then on.
TEST(BattleSimRun, AStepThatJumpsPastATableIsUndoneAndTheRunShown) {
    const IngestedCartridge cartridge = ingestVanilla();
    OSTINATO_REQUIRE_CARTRIDGE(cartridge);
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, noNames(), noSprites());
    battle::BattleStart start = againstLobo();
    start.cartridgeImage = cartridge.content->image;
    start.aiScriptPointers = cartridge.content->aiScriptPointers;
    BattleSim battle(start, terraWithACommandPastTheTable(), {}, noNames(), noSprites(), executor);
    const auto past = static_cast<BattleCommandId>(battle::kCommandTableRows);
    FramesPlayed presentation;
    std::vector<battle::PlayerAction> answers;
    for (int frame = 0; frame < 20000 && !battle.shownFromTheCartridge() && !battle.result(); ++frame) {
        for (const BattleRequest& request : battle.takeRequests()) {
            presentation.play(request);
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character,
                                   .command = past,
                                   .targets = BattlerSet::of(BattlerSlot::monster(0))});
            }
        }
        const BattleState before = battle.state();
        battle.tick(presentation.next(std::exchange(answers, {}), battle.state().outcome.has_value()).input);
        if (battle.shownFromTheCartridge()) {
            EXPECT_FALSE(battle.state().handedToTheCartridge);
            EXPECT_EQ(battle.state().playClockFrames, before.playClockFrames);
            EXPECT_EQ(battle.state().at(BattlerSlot::monster(0)).hp, before.at(BattlerSlot::monster(0)).hp);
            // The picture reads the run from the frame it is shown.
            EXPECT_EQ(battle.shown(), battle.run()->shownBattle());
        }
    }
    ASSERT_TRUE(battle.shownFromTheCartridge());
    ASSERT_EQ(battle.run()->jumps().size(), 1u);
    EXPECT_EQ(battle.run()->jumps().front().jump,
              (battle::JumpPastATable{.where = battle::PastATable::Command, .index = battle::kCommandTableRows}));
    EXPECT_TRUE(battle.handedCourse().has_value());
}

// A battle shown from the cartridge's run plays on with the player: an action the player finishes on a tick is laid
// into the player's records from the record the battle program reads next as the run's next loop frame wait's frame
// begins, and that frame's clock takes it in (GetPlayerAction battle_main.asm:12620-12634, the first thing
// UpdateBattleTime does, :2668-2671) — so at the loop frame wait after it the record holds the action's seven bytes
// after its first, which the intake marks taken ($FF), and where the next record is read has moved on by one.
TEST(BattleSimRun, AShownRunTakesThePlayersFinishedActions) {
    const IngestedCartridge cartridge = ingestVanilla();
    OSTINATO_REQUIRE_CARTRIDGE(cartridge);
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, noNames(), noSprites());
    battle::BattleStart start = againstLobo();
    start.cartridgeImage = cartridge.content->image;
    start.aiScriptPointers = cartridge.content->aiScriptPointers;
    BattleSim battle(start, terraWithACommandPastTheTable(), {}, noNames(), noSprites(), executor);
    ASSERT_NE(battle.run(), nullptr);
    battle.showTheRunFromTheFirstTick();

    constexpr std::uint32_t kRecords = cartridge::cells::kPlayerRecords - cartridge::cells::kWorkRam;
    constexpr std::uint32_t kNext = cartridge::cells::kRecordsNext - cartridge::cells::kWorkRam;
    constexpr std::uint8_t kRingPlaces = 0x18;
    const battle::PlayerAction action{.character = BattlerSlot::character(0),
                                      .command = BattleCommandId::FIGHT,
                                      .targets = BattlerSet::of(BattlerSlot::monster(0))};
    const std::array<std::uint8_t, cartridge::cells::kPlayerRecordSize - 1> after{
        static_cast<std::uint8_t>(BattleCommandId::FIGHT), 0, 0, 0x01, 0, 0, 0};

    FramesPlayed presentation;
    std::vector<battle::PlayerAction> answers;
    // Every loop frame wait the run reached, and the one the action is laid at: the wait the run is parked at when the
    // action is handed, or the first it reaches after.
    std::vector<cartridge::WaitReached> waits;
    std::optional<std::size_t> laidAtWait;
    for (int frame = 0; frame < 4000 && !(laidAtWait && waits.size() > *laidAtWait + 1); ++frame) {
        for (const BattleRequest& request : battle.takeRequests()) {
            presentation.play(request);
            if (std::holds_alternative<battle::OpenBattleMenu>(request) && !laidAtWait) {
                answers.push_back(action);
            }
        }
        const bool handing = !answers.empty();
        const bool atTheLoopsWait = battle.run()->parkedAnswer() == cartridge::Battle::Answer::TheLoopsWait;
        if (handing) {
            laidAtWait = atTheLoopsWait && !waits.empty() ? waits.size() - 1 : waits.size();
        }
        battle.tick(presentation.next(std::exchange(answers, {}), false).input);
        for (cartridge::WaitReached& wait : battle.run()->takeWaitsReached()) {
            waits.push_back(std::move(wait));
        }
    }
    ASSERT_TRUE(laidAtWait) << "no menu was opened for the party";
    ASSERT_GT(waits.size(), *laidAtWait + 1);
    // Laid from where the wait reads the next record, and taken in on its frame: the wait after it finds it there.
    const std::uint8_t laidAt = waits[*laidAtWait].cells[kNext];
    const cartridge::WaitReached& taken = waits[*laidAtWait + 1];
    const std::uint32_t record = kRecords + laidAt;
    EXPECT_EQ(taken.cells[record], cartridge::cells::kNoRecordWaiting);
    for (std::size_t k = 0; k < after.size(); ++k) {
        EXPECT_EQ(taken.cells[record + 1 + k], after[k]) << "byte " << k + 1;
    }
    EXPECT_EQ(taken.cells[kNext], (laidAt + cartridge::cells::kPlayerRecordSize) & kRingPlaces);
}

}  // namespace
}  // namespace ostinato::test
