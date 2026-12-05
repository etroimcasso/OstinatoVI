// The battle's presentation logic, frame by frame: scripts played command by command, the names and
// messages at the top of the screen and how long each stays up, the damage numerals, the monsters'
// deaths, the list of monster names and the party's poses.
//
// A real battle is started from the cartridge so the text and the battlers are the game's; the
// requests are built by hand. Fails without a cartridge, as every cartridge-reading test does.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "assets/cartridge.h"
#include "battle/action_executor.h"
#include "battle/battle_end.h"
#include "battle/battle_sim.h"
#include "battle/battle_start.h"
#include "battle/morph.h"
#include "battle/presentation.h"
#include "data/battle_gfx_tables.h"
#include "data/formations.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/formation_ref.h"
#include "ostinato/item_id.h"
#include "ostinato/status_id.h"
#include "vanilla_rom.h"

namespace ostinato::battle {
namespace {

// The battle's end played by its own rules, and a morph's meter run down on every time update.
struct EndPlayingExecutor : ActionExecutor {
    void tickMorph(BattleState& state, BattlerSlot slot) override { runDownMorph(state, slot); }
    bool continueBattleEnd(BattleState& state, const BattleOutcome& outcome) override {
        return battle::continueBattleEnd(state, *this, outcome);
    }
};

class BattlePresentationTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { cartridge_ = new test::IngestedCartridge{test::ingestVanilla()}; }
    static void TearDownTestSuite() {
        delete cartridge_;
        cartridge_ = nullptr;
    }

    void SetUp() override {
        OSTINATO_REQUIRE_CARTRIDGE(*cartridge_);
        content_ = &*cartridge_->content;
        startLobo();
    }

    // A battle with Lobo, the party Terra, Locke and Edgar, its scene opened.
    void startLobo() {
        shown_ = BattlePresentationState{};
        game::Party party;
        const CharacterPropId actors[]{CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR};
        for (std::size_t i = 0; i < 3; ++i) {
            party.characters[i] = game::startingRecord(actors[i]);
            party.membership[i] = {.party = 1, .slot = static_cast<std::uint8_t>(i)};
        }
        party.currentParty = 1;
        sim_.emplace(BattleStart{.formation = FormationRef::of(FormationId::LOBO)}, party, game::BattleSwitches{},
                     content_->text, content_->monsterSprites, executor_);
        tick({OpenBattleScene{}});
    }

    BattlePresentationContext context() const {
        return {.text = content_->text, .metrics = content_->dialogFont.metrics};
    }

    void tick(std::vector<BattleRequest> requests = {}, bool confirm = false) {
        tickBattlePresentation(shown_, sim_->state(), requests, context(), confirm);
    }

    // `commands` played with the party's message speed `speed`, which the presentation reads at every message.
    void play(std::vector<BattleScriptCommand> commands, std::uint8_t speed = kNewGameMessageSpeed) {
        sim_->state().party.config.messageSpeed = speed;
        tick({RunBattleScript{.commands = std::move(commands)}}, false);
    }

    // Frames until the presentation is idle, counting the one just played.
    int framesUntilIdle(int limit = 1000) {
        int frames = 1;
        while (!shown_.idle && frames < limit) {
            tick();
            ++frames;
        }
        return frames;
    }

    std::vector<std::uint16_t> glyphsShown() const {
        std::vector<std::uint16_t> out;
        if (shown_.message) {
            for (const ShownGlyph& glyph : shown_.message->shown.glyphs) {
                out.push_back(glyph.glyph);
            }
        }
        return out;
    }

    BattleState& state() { return sim_->state(); }

    // One frame of the battle and its presentation together, as a host runs them.
    void frame() {
        sim_->tick(battleInput(shown_));
        tickBattlePresentation(shown_, state(), sim_->takeRequests(), context(), false);
    }

    // The battle's end begun by hand with `outcome`: Terra (party slot 0) in Morph with `counter` left on
    // its meter, run down by `speed` on every time update from a supply of kMorphSupply, and the next
    // time update two frames away.
    static constexpr std::uint8_t kMorphSupply = 200;
    void endWithTerraMorphed(const BattleOutcome& outcome, std::uint16_t counter, std::uint16_t speed) {
        sim_->takeRequests();
        BattleState& battle = state();
        battle.outcome = outcome;
        const BattlerSlot terra = BattlerSlot::character(0);
        battle.at(terra).status.set(StatusId::MORPH);
        battle.morphedBattler = terra;
        battle.morphCounter = counter;
        battle.morphCounterSpeed = speed;
        battle.party.morphSupply = kMorphSupply;
        battle.lastTimeUpdateFrame = battle.frameCount;
    }

    // What the wrap-up found when it kept the Morph supply: the frame, whether Terra was still in Morph,
    // the meter and the supply kept.
    struct WrapUpSave {
        std::uint8_t frame = 0;
        bool morphed = false;
        std::uint16_t meter = 0;
        std::uint8_t supply = 0;
    };
    std::optional<WrapUpSave> playToTheWrapUpsSave(int framesAtMost = 600) {
        for (int played = 0; played < framesAtMost; ++played) {
            frame();
            const BattleState& battle = state();
            if (battle.ending && battle.ending->next > BattleEndPart::CloseMenus) {
                return WrapUpSave{.frame = battle.frameCount,
                                  .morphed = battle.morphedBattler.has_value(),
                                  .meter = battle.morphCounter,
                                  .supply = battle.party.morphSupply};
            }
        }
        return std::nullopt;
    }

    static test::IngestedCartridge* cartridge_;
    const assets::IngestedContent* content_ = nullptr;
    EndPlayingExecutor executor_;
    std::optional<BattleSim> sim_;
    BattlePresentationState shown_;
};

test::IngestedCartridge* BattlePresentationTest::cartridge_ = nullptr;

const BattlerSlot kLobo = BattlerSlot::monster(0);

// --- the scene ---------------------------------------------------------------------------------

TEST_F(BattlePresentationTest, OpeningTheSceneShowsTheMonstersStandingAndListsTheirNames) {
    EXPECT_TRUE(shown_.sceneOpen);
    EXPECT_FALSE(shown_.sceneClosed);
    EXPECT_TRUE(shown_.monstersShown.has(kLobo));
    EXPECT_EQ(shown_.monsterNames[0], MonsterId::LOBO);
    EXPECT_FALSE(shown_.monsterNames[1].has_value());
    EXPECT_TRUE(shown_.idle);
    tick({CloseBattleScene{}});
    EXPECT_TRUE(shown_.sceneClosed);
}

TEST_F(BattlePresentationTest, TheSceneClosesOnlyOnceEveryScriptHasPlayed) {
    // WinBattle's ShowMsg calls wait for each script (ExecBtlGfx $04) before the battle fades out
    // (graphics command $09 after UpdateSRAM).
    tick({RunBattleScript{.commands = {Wait{.frames = 3}}}, CloseBattleScene{}});
    EXPECT_FALSE(shown_.sceneClosed);
    tick({});
    EXPECT_FALSE(shown_.sceneClosed);
    tick({});
    EXPECT_TRUE(shown_.sceneClosed);
}

// --- names in the narrow window ------------------------------------------------------------------

// "Fire" past the spell's symbol, each letter 0x60 below its menu byte: F i r e = 85 a2 ab 9e.
TEST_F(BattlePresentationTest, ASpellsNameAppearsWholeInTheNarrowWindowAndStaysForTheMessageTime) {
    play({AttackNameShown{.attack = AttackId::FIRE}});
    ASSERT_TRUE(shown_.message);
    EXPECT_EQ(shown_.message->window, MessageWindow::Narrow);
    EXPECT_EQ(glyphsShown(), (std::vector<std::uint16_t>{0x25, 0x42, 0x4b, 0x3e}));
    EXPECT_FALSE(shown_.idle);
    // The frame it appears, then 64 more at the new game's speed; gone on the next.
    for (int frame = 1; frame <= 64; ++frame) {
        tick();
        ASSERT_TRUE(shown_.message) << frame;
    }
    tick();
    EXPECT_FALSE(shown_.message);
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, EachMessageSpeedHoldsANameForItsOwnTime) {
    for (std::uint8_t speed = 0; speed <= kSlowestMessageSpeed; ++speed) {
        play({CommandNameShown{.command = BattleCommandId::FIGHT}}, speed);
        EXPECT_EQ(framesUntilIdle(), 1 + messageHoldFrames(speed) + 1) << int{speed};
    }
}

// mess_wait (btlgfx_main.asm:22948-22962) reads the speed's three bits and waits MsgSpeedTbl's frames for each of
// the eight (:22899-22900): the config menu's slowest is 5, and a 6 or a 7, which a learning can write, waits 128
// or 144 frames.
TEST_F(BattlePresentationTest, SpeedsSixAndSevenHoldForTheirOwnTimes) {
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 6);
    EXPECT_EQ(framesUntilIdle(), 1 + 128 + 1);
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 7);
    EXPECT_EQ(framesUntilIdle(), 1 + 144 + 1);
}

// The speed is read at every message, so one changed between two messages holds the second for the new speed.
TEST_F(BattlePresentationTest, ASpeedChangedBetweenMessagesHoldsTheNextForTheNewSpeed) {
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 0);
    EXPECT_EQ(framesUntilIdle(), 1 + messageHoldFrames(0) + 1);
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 4);
    EXPECT_EQ(framesUntilIdle(), 1 + messageHoldFrames(4) + 1);
}

// "Fight": 85 a2 a0 a1 ad.
TEST_F(BattlePresentationTest, ACommandsNameIsReadFromTheCommandNames) {
    play({CommandNameShown{.command = BattleCommandId::FIGHT}});
    EXPECT_EQ(glyphsShown(), (std::vector<std::uint16_t>{0x25, 0x42, 0x40, 0x41, 0x4d}));
}

// "Dispatch" is the first Bushido name: 83 a2 ac a9 9a ad 9c a1.
TEST_F(BattlePresentationTest, ABushidoTechniqueIsReadFromTheBushidoNamesFromDispatch) {
    play({BushidoNameShown{.technique = AttackId::DISPATCH}});
    EXPECT_EQ(glyphsShown(), (std::vector<std::uint16_t>{0x23, 0x42, 0x4c, 0x49, 0x3a, 0x4d, 0x3c, 0x41}));
}

// Summoning Ramuh shows his attack, "Bolt Fist": 81 a8 a5 ad fe 85 a2 ac ad.
TEST_F(BattlePresentationTest, AnEspersNameShowsItsAttacksName) {
    play({EsperNameShown{.esper = EsperId::RAMUH}});
    EXPECT_EQ(glyphsShown(), (std::vector<std::uint16_t>{0x21, 0x48, 0x45, 0x4d, 0x9e, 0x25, 0x42, 0x4c, 0x4d}));
}

// An attack in the espers' range is named by the esper: attack 0x36 is "Ramuh", 91 9a a6 ae a1.
TEST_F(BattlePresentationTest, AnAttackInTheEspersRangeIsNamedByItsEsper) {
    play({AttackNameShown{.attack = static_cast<AttackId>(0x36)}});
    EXPECT_EQ(glyphsShown(), (std::vector<std::uint16_t>{0x31, 0x3a, 0x46, 0x4e, 0x41}));
}

TEST_F(BattlePresentationTest, AnItemsNameSkipsItsSymbolAndNoItemIsARowOfBlanks) {
    play({ItemNameShown{.item = ItemId::DIRK}});
    const std::span<const std::uint8_t> dirk = content_->text.itemName(ItemId::DIRK);
    ASSERT_EQ(glyphsShown().size(), 4u);  // D i r k
    EXPECT_EQ(glyphsShown()[0], dirk[1] - 0x60);
    framesUntilIdle();
    play({ItemNameShown{.item = ItemId::EMPTY}});
    EXPECT_EQ(glyphsShown(), std::vector<std::uint16_t>(content_->text.itemName(ItemId::EMPTY).size(), 0x9f));
}

TEST_F(BattlePresentationTest, AMonstersSpecialAttackNameStays32FramesWhateverTheSpeed) {
    play({MonsterSpecialAttackNameShown{.monster = MonsterId::LOBO}}, 5);
    EXPECT_EQ(shown_.message->window, MessageWindow::Narrow);
    EXPECT_EQ(framesUntilIdle(), 1 + kSpecialAttackNameFrames + 1);
}

// The narrow window's text moves right by half of what it falls short of 104 pixels, and 2 more.
TEST_F(BattlePresentationTest, TheNarrowWindowCentersItsNameFromThePen) {
    play({AttackNameShown{.attack = AttackId::FIRE}});
    int pen = 0;
    for (const std::uint16_t glyph : glyphsShown()) {
        pen += content_->dialogFont.metrics.width(glyph);
    }
    EXPECT_EQ(shown_.message->shown.centering, (104 - pen) / 2 + 2);
    EXPECT_GT(shown_.message->shown.centering, 2);
}

// --- messages in the wide window -----------------------------------------------------------------

// Battle message 52 is "Level {var0}".
TEST_F(BattlePresentationTest, ABattleMessageFillsInItsNumberWithoutLeadingZeros) {
    play({BattleMessage{.message = kMessageLevel, .firstNumber = 37}});
    ASSERT_TRUE(shown_.message);
    EXPECT_EQ(shown_.message->window, MessageWindow::Wide);
    const std::vector<std::uint16_t> glyphs = glyphsShown();
    ASSERT_GE(glyphs.size(), 2u);
    EXPECT_EQ(glyphs[glyphs.size() - 2], text::kEnglishDigitGlyph + 3);
    EXPECT_EQ(glyphs.back(), text::kEnglishDigitGlyph + 7);
}

// Message 41 is "Annihilated" and waits for a key: it stays up until the player confirms and closes
// the frame after, without its hold.
TEST_F(BattlePresentationTest, AMessageThatWaitsForAKeyClosesTheFrameAfterTheConfirm) {
    play({BattleMessage{.message = kMessageAnnihilated}});
    for (int frame = 0; frame < 300; ++frame) {
        tick();
    }
    EXPECT_TRUE(awaitingKey(shown_));
    EXPECT_TRUE(shown_.message);
    tick({}, true);
    EXPECT_FALSE(awaitingKey(shown_));
    EXPECT_TRUE(shown_.message);
    tick();
    EXPECT_FALSE(shown_.message);
    EXPECT_TRUE(shown_.idle);
}

// Monster dialog 1 types out a letter a frame, waits a second, breaks its line, and goes on.
TEST_F(BattlePresentationTest, MonsterDialogTypesOutALetterAFrame) {
    play({MonsterDialogShown{.dialog = 1}});
    ASSERT_TRUE(shown_.message);
    EXPECT_EQ(shown_.message->window, MessageWindow::Wide);
    EXPECT_EQ(glyphsShown().size(), 1u);
    tick();
    EXPECT_EQ(glyphsShown().size(), 2u);
    tick();
    EXPECT_EQ(glyphsShown().size(), 3u);
}

TEST_F(BattlePresentationTest, ALineBreakScrollsTheLineUpAPixelAFrameForSixteenFrames) {
    const std::vector<MessageStep> steps = monsterDialogSteps(MonsterDialogShown{.dialog = 1}, state(), content_->text);
    std::size_t letters = 0;
    int pause = 0;
    for (const MessageStep& step : steps) {
        if (std::holds_alternative<MessageLineBreak>(step)) break;
        if (std::holds_alternative<MessageGlyph>(step)) ++letters;
        if (const auto* p = std::get_if<MessagePause>(&step)) pause += p->frames;
    }
    ASSERT_GT(letters, 0u);
    EXPECT_EQ(pause, 60);  // "{wait}" before the break
    play({MonsterDialogShown{.dialog = 1}});
    // The letters, one a frame, then the pause: the frame it begins and 60 more.
    for (std::size_t i = 0; i < letters + 60; ++i) {
        tick();
    }
    ASSERT_EQ(glyphsShown().size(), letters);
    EXPECT_EQ(shown_.message->shown.glyphs.front().rise, 0);
    tick();  // the break: the first frame of the scroll
    EXPECT_EQ(shown_.message->shown.glyphs.front().rise, 1);
    for (int frame = 2; frame < kLineScrollFrames; ++frame) {
        tick();
    }
    EXPECT_EQ(shown_.message->shown.glyphs.front().rise, kLineScrollFrames - 1);
    tick();
    EXPECT_TRUE(shown_.message->shown.glyphs.empty());
    tick();
    EXPECT_EQ(shown_.message->shown.glyphs.size(), 1u);
    EXPECT_EQ(shown_.message->shown.glyphs.front().x, 0);
}

// --- what takes no frames ----------------------------------------------------------------------

TEST_F(BattlePresentationTest, CommandsThatShowNothingRunStraightIntoTheNextInOneFrame) {
    play({ReadyStance{.actor = BattlerSlot::character(1), .command = BattleCommandId::MAGIC},
          AttackAnimation{}, StepBack{}, AttackNameShown{.attack = AttackId::FIRE}});
    EXPECT_TRUE(shown_.message);
    EXPECT_EQ(shown_.waitingPoses[1], std::nullopt);
}

TEST_F(BattlePresentationTest, AReadyStanceSetsTheWaitingPoseAndAStepBackOrPoseResetClearsIt) {
    play({ReadyStance{.actor = BattlerSlot::character(0), .command = BattleCommandId::FIGHT},
          ReadyStance{.actor = BattlerSlot::character(2), .command = BattleCommandId::MAGIC}});
    EXPECT_EQ(shown_.waitingPoses[0], commandWaitingPose(BattleCommandId::FIGHT));
    EXPECT_EQ(shown_.waitingPoses[2], commandWaitingPose(BattleCommandId::MAGIC));
    EXPECT_TRUE(shown_.idle);
    play({PoseReset{.battler = BattlerSlot::character(2)}});
    EXPECT_TRUE(shown_.waitingPoses[0].has_value());
    EXPECT_FALSE(shown_.waitingPoses[2].has_value());
    play({StepBack{}});
    EXPECT_FALSE(shown_.waitingPoses[0].has_value());
}

// --- damage numerals ---------------------------------------------------------------------------

TEST_F(BattlePresentationTest, NumeralsShownTogetherHoldTheScriptUntilAllHaveBouncedSixtyFourFrames) {
    play({DamageNumbersShown{.numbers = {{.target = kLobo, .amount = 1234},
                                         {.target = BattlerSlot::character(0), .miss = true},
                                         {.target = BattlerSlot::character(1), .amount = 7, .heals = true}}}});
    const auto& lobo = shown_.numeralsTogether[static_cast<std::size_t>(kLobo.index())];
    ASSERT_TRUE(lobo);
    EXPECT_EQ(lobo->frame, 0);
    EXPECT_EQ(lobo->offset, 16);  // four digits
    EXPECT_EQ(shown_.numeralsTogether[0]->offset, 0);  // "Miss" shown together
    EXPECT_EQ(shown_.numeralsTogether[1]->offset, 4);  // one digit
    EXPECT_TRUE(shown_.numeralsTogether[1]->heals);
    EXPECT_FALSE(shown_.idle);
    for (int frame = 1; frame < 64; ++frame) {
        tick();
    }
    ASSERT_TRUE(shown_.numeralsTogether[static_cast<std::size_t>(kLobo.index())]);
    EXPECT_EQ(shown_.numeralsTogether[static_cast<std::size_t>(kLobo.index())]->frame, 63);
    EXPECT_FALSE(shown_.idle);
    tick();
    EXPECT_FALSE(shown_.numeralsTogether[static_cast<std::size_t>(kLobo.index())]);
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, ANumeralShownOnItsOwnAppearsOnTheSecondFrameAndLetsTheScriptGoOn) {
    play({DamageNumbersShown{.numbers = {{.target = kLobo, .amount = 50}}, .wait = DamageNumberWait::CarryOn},
          AttackNameShown{.attack = AttackId::FIRE}});
    EXPECT_FALSE(shown_.singleNumerals[0]);
    EXPECT_FALSE(shown_.message);
    tick();
    ASSERT_TRUE(shown_.singleNumerals[0]);
    EXPECT_EQ(shown_.singleNumerals[0]->offset, 8);  // two digits
    EXPECT_EQ(shown_.singleNumerals[0]->frame, 0);
    tick();
    EXPECT_TRUE(shown_.message);  // the script went on while the numeral bounces
    EXPECT_EQ(shown_.singleNumerals[0]->frame, 1);
}

TEST_F(BattlePresentationTest, ANumeralOverABattlerThatAlreadyHasOneWaitsEightMoreFrames) {
    play({DamageNumbersShown{.numbers = {{.target = kLobo, .amount = 5}, {.target = kLobo, .miss = true}},
                             .wait = DamageNumberWait::CarryOn}});
    tick();
    ASSERT_TRUE(shown_.singleNumerals[0]);
    for (int frame = 0; frame < 1 + kSameTargetWaitFrames; ++frame) {
        tick();
        EXPECT_FALSE(shown_.singleNumerals[1]) << frame;
    }
    tick();
    ASSERT_TRUE(shown_.singleNumerals[1]);
    EXPECT_TRUE(shown_.singleNumerals[1]->miss);
    EXPECT_EQ(shown_.singleNumerals[1]->offset, 8);  // "Miss" on its own
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, AFifthNumeralOnItsOwnTakesTheFirstOnesPlace) {
    std::vector<DamageNumber> numbers;
    const BattlerSlot targets[]{BattlerSlot::character(0), BattlerSlot::character(1), BattlerSlot::character(2), kLobo,
                                BattlerSlot::character(1)};
    for (const BattlerSlot target : targets) {
        numbers.push_back({.target = target, .amount = 1});
    }
    play({DamageNumbersShown{.numbers = numbers, .wait = DamageNumberWait::CarryOn}});
    framesUntilIdle();
    ASSERT_TRUE(shown_.singleNumerals[0]);
    EXPECT_EQ(shown_.singleNumerals[0]->target, BattlerSlot::character(1));
    EXPECT_EQ(shown_.nextThread, 5u);
}

TEST_F(BattlePresentationTest, NoNumeralShowsOverAMonsterThatIsNotShown) {
    shown_.monstersShown = {};
    play({DamageNumbersShown{.numbers = {{.target = kLobo, .amount = 9}}}});
    EXPECT_FALSE(shown_.numeralsTogether[static_cast<std::size_t>(kLobo.index())]);
    tick();
    EXPECT_TRUE(shown_.idle);
}

// --- a monster's death -------------------------------------------------------------------------

TEST_F(BattlePresentationTest, AFallenMonsterFadesOverThirtyThreeFramesThenLeavesTheField) {
    state().monstersStanding.remove(kLobo);
    tick();
    ASSERT_TRUE(shown_.deathFade);
    EXPECT_TRUE(shown_.deathFade->dying.has(kLobo));
    EXPECT_FALSE(shown_.deathFade->inDeathPalette());
    EXPECT_FALSE(shown_.idle);
    for (int frame = 1; frame <= 32; ++frame) {
        tick();
        ASSERT_TRUE(shown_.deathFade) << frame;
        EXPECT_TRUE(shown_.deathFade->inDeathPalette());
        EXPECT_EQ(shown_.deathFade->darkening(), frame - 1);
        EXPECT_TRUE(shown_.monstersShown.has(kLobo));
    }
    tick();
    EXPECT_FALSE(shown_.deathFade);
    EXPECT_FALSE(shown_.monstersShown.has(kLobo));
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, ADeathWaitsForTheScriptPlaying) {
    play({AttackNameShown{.attack = AttackId::FIRE}});
    state().monstersStanding.remove(kLobo);
    tick();
    EXPECT_FALSE(shown_.deathFade);
    framesUntilIdle();
    EXPECT_FALSE(shown_.deathFade);
    tick();  // the first frame with no script
    ASSERT_TRUE(shown_.deathFade);
    framesUntilIdle();
    EXPECT_FALSE(shown_.monstersShown.has(kLobo));
}

TEST_F(BattlePresentationTest, AMonsterBackOnTheFieldIsShownAgainWithoutAFade) {
    shown_.monstersShown = {};
    tick();
    EXPECT_TRUE(shown_.monstersShown.has(kLobo));
    EXPECT_FALSE(shown_.deathFade);
}

TEST_F(BattlePresentationTest, MonstersLeavingAndEnteringChangeWhoIsShown) {
    play({MonstersEnterOrLeave{.hidden = BattlerSet::of(kLobo)}});
    EXPECT_FALSE(shown_.monstersShown.has(kLobo));
    play({MonstersEnterOrLeave{.revived = BattlerSet::of(kLobo)}});
    EXPECT_TRUE(shown_.monstersShown.has(kLobo));
}

// --- the list of monster names (battle_main :15194-15238) ---------------------------------------

TEST_F(BattlePresentationTest, TheNameListGivesEachNameGroupOneLineInSlotOrder) {
    BattleState battle = state();
    for (int position = 1; position < 4; ++position) {
        Battler& monster = battle.at(BattlerSlot::monster(position));
        monster = battle.at(kLobo);
    }
    battle.at(BattlerSlot::monster(2)).nameGroup = MonsterId::GUARD;
    battle.at(BattlerSlot::monster(3)).nameGroup = MonsterId::GUARD;
    const MonsterNameList list = monsterNameList(battle);
    EXPECT_EQ(list[0], MonsterId::LOBO);
    EXPECT_EQ(list[1], MonsterId::GUARD);
    EXPECT_FALSE(list[2].has_value());

    battle.at(kLobo).nameHidden = true;
    battle.at(BattlerSlot::monster(1)).status.set(StatusId::PETRIFY);
    EXPECT_EQ(monsterNameList(battle)[0], MonsterId::GUARD);
    battle.monstersFallen.add(BattlerSlot::monster(2));
    battle.countedInBattle.remove(BattlerSlot::monster(3));
    EXPECT_FALSE(monsterNameList(battle)[0].has_value());
}

TEST_F(BattlePresentationTest, ANameListRefreshReadsTheBattleAsItStandsThen) {
    state().at(kLobo).nameHidden = true;
    tick({RefreshMonsterNames{}});
    EXPECT_FALSE(shown_.monsterNames[0].has_value());
}

// --- the party's poses (btlgfx _c13071 :6816-6857, DrawCharSprite :7465-7500) -------------------

TEST_F(BattlePresentationTest, APartyMembersStatusPoseOutranksTheWaitingPose) {
    Battler member = state().at(BattlerSlot::character(0));
    EXPECT_EQ(partyMemberPose(member, std::nullopt), 6);
    EXPECT_EQ(partyMemberPose(member, std::uint8_t{11}), 11);
    member.status.set(StatusId::NEAR_FATAL);
    EXPECT_EQ(partyMemberPose(member, std::uint8_t{11}), 0x0a);
    member.status.set(StatusId::POISON);
    EXPECT_EQ(partyMemberPose(member, std::nullopt), 0x0a);
    member.status.set(StatusId::CHANT);
    EXPECT_EQ(partyMemberPose(member, std::nullopt), 9);
    member.status.set(StatusId::CONFUSE);
    EXPECT_EQ(partyMemberPose(member, std::nullopt), 0x25);
    member.status.set(StatusId::SLEEP);
    EXPECT_EQ(partyMemberPose(member, std::nullopt), 0x0a);
    member.status.set(StatusId::DEAD);
    EXPECT_EQ(partyMemberPose(member, std::nullopt), 1);
}

// The counters start 0, 2, 4 and 6 and count every frame; a pose steps every eight counts.
TEST_F(BattlePresentationTest, ThePoseCountersStartStaggeredAndStepEveryEightFrames) {
    BattlePresentationState fresh;
    EXPECT_EQ(fresh.poseCounters, (std::array<std::uint8_t, kPartySlots>{0, 2, 4, 6}));
    const std::uint8_t before = shown_.poseCounters[0];
    tick();
    EXPECT_EQ(shown_.poseCounters[0], static_cast<std::uint8_t>(before + 1));
    EXPECT_EQ(poseStep(7), 0);
    EXPECT_EQ(poseStep(8), 1);
    EXPECT_EQ(poseStep(31), 3);
    EXPECT_EQ(poseStep(32), 0);
}

// --- a win's celebration (BtlGfx_08 btlgfx_main.asm:243-274) -----------------------------------

TEST_F(BattlePresentationTest, AWinsCelebrationTakesTwoFramesWithTimeRunningBeforeItsEvent) {
    // As the fanfare starts two frames pass (G:257-258), battle time running on each (WaitFrame
    // G:425-439), before battle event 1 plays (G:273). The menus' closing frame is the Wait before it.
    state().outcome = BattleWon{};
    state().ending = BattleEnding{.next = BattleEndPart::CloseMenus, .win = {}};
    play({BattleEventPlays{.event = kVictoryEvent}});
    EXPECT_FALSE(shown_.idle);
    EXPECT_TRUE(battleInput(shown_).timeRunning);
    tick();
    EXPECT_TRUE(shown_.idle);
    EXPECT_TRUE(battleInput(shown_).timeRunning);
}
TEST_F(BattlePresentationTest, BattleEventOneOutsideAWinsEndTakesNoFrames) {
    play({BattleEventPlays{.event = kVictoryEvent}});
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, AMorphRunningOutInTheCelebrationsFramesLeavesTheSupplyAtNothing) {
    // The meter runs out on the second time update of the end (DecMorphCounter :2815-2829), which falls in
    // the celebration's frames, before the wrap-up keeps the supply (:12064).
    endWithTerraMorphed(BattleWon{}, 0x8000, 0x6000);
    const std::optional<WrapUpSave> saved = playToTheWrapUpsSave();
    ASSERT_TRUE(saved.has_value());
    EXPECT_FALSE(saved->morphed) << "the meter ran out in the celebration's frames";
    EXPECT_EQ(saved->supply, 0);
}

TEST_F(BattlePresentationTest, AWinKeepsTheMorphSupplyFourFramesLaterThanALoss) {
    // A loss keeps the supply on the frame the battle ends; a win once the step back's script has played
    // and the celebration's three frames have passed, two time updates later (:2675-2715).
    endWithTerraMorphed(BattleLost{}, 0xC000, 0x1000);
    const std::optional<WrapUpSave> lost = playToTheWrapUpsSave();
    startLobo();
    endWithTerraMorphed(BattleWon{}, 0xC000, 0x1000);
    const std::optional<WrapUpSave> won = playToTheWrapUpsSave();
    ASSERT_TRUE(lost && won);
    ASSERT_TRUE(lost->morphed && won->morphed);
    EXPECT_EQ(static_cast<std::uint8_t>(won->frame - lost->frame), 4);
    EXPECT_EQ(lost->meter, 0xC000);
    EXPECT_EQ(won->meter, 0xA000);
    EXPECT_EQ(lost->supply, kMorphSupply * 0xC0 / 256);
    EXPECT_EQ(won->supply, kMorphSupply * 0xA0 / 256);
}

// A won battle with the fanfare off still closes its menus, battle time running (BtlGfx_08 G:244-250).
// The fanfare is off by the formation's flag ($2F49 bit 1 from the formation), or because Shadow has just
// left the party.
enum class FanfareOff { ByTheFormation, ShadowJustLeft };
constexpr FanfareOff kFanfareOffWays[]{FanfareOff::ByTheFormation, FanfareOff::ShadowJustLeft};

void turnTheFanfareOff(BattleState& battle, FanfareOff way) {
    if (way == FanfareOff::ByTheFormation) {
        battle.formation = FormationId::ACTANEON_X3;
        ASSERT_TRUE(getFormationAux(battle.formation).fanfareDisabled());
    } else {
        battle.noVictoryFanfare = true;
    }
}

// The next time update one frame away, so the end's time updates fall on its first and third frames: the
// step back's and the menus' closing frame.
void timeUpdateOnTheMenusFrame(BattleState& battle) {
    battle.lastTimeUpdateFrame = static_cast<std::uint8_t>(battle.frameCount - 1);
}

TEST_F(BattlePresentationTest, AFanfareOffWinKeepsTheMorphSupplyOnceTheMenusHaveClosed) {
    // A loss keeps the supply on the frame the battle ends; a fanfare-off win once the step back's script
    // has played and the menus have closed (_c10105 G:229-237), battle time running through both
    // (:2675-2715): two time updates.
    endWithTerraMorphed(BattleLost{}, 0xC000, 0x1000);
    const std::optional<WrapUpSave> lost = playToTheWrapUpsSave();
    ASSERT_TRUE(lost && lost->morphed);
    for (const FanfareOff way : kFanfareOffWays) {
        SCOPED_TRACE(way == FanfareOff::ByTheFormation ? "the formation's flag" : "Shadow just left");
        startLobo();
        turnTheFanfareOff(state(), way);
        endWithTerraMorphed(BattleWon{}, 0xC000, 0x1000);
        timeUpdateOnTheMenusFrame(state());
        const std::optional<WrapUpSave> won = playToTheWrapUpsSave();
        ASSERT_TRUE(won && won->morphed);
        EXPECT_EQ(static_cast<std::uint8_t>(won->frame - lost->frame), 1 + kCelebrationMenuCloseFrames);
        EXPECT_EQ(won->meter, 0xA000);
        EXPECT_EQ(won->supply, kMorphSupply * 0xA0 / 256);
    }
}

TEST_F(BattlePresentationTest, AMorphRunningOutAsAFanfareOffWinsMenusCloseLeavesTheSupplyAtNothing) {
    // The meter runs out on the end's second time update (DecMorphCounter :2815-2829), which falls in the
    // menus' closing frame, before the wrap-up keeps the supply (:12064).
    for (const FanfareOff way : kFanfareOffWays) {
        SCOPED_TRACE(way == FanfareOff::ByTheFormation ? "the formation's flag" : "Shadow just left");
        startLobo();
        turnTheFanfareOff(state(), way);
        endWithTerraMorphed(BattleWon{}, 0x1800, 0x1000);
        timeUpdateOnTheMenusFrame(state());
        const std::optional<WrapUpSave> saved = playToTheWrapUpsSave();
        ASSERT_TRUE(saved.has_value());
        EXPECT_FALSE(saved->morphed) << "the meter ran out as the menus closed";
        EXPECT_EQ(saved->supply, 0);
    }
}

// --- what the battle is told -------------------------------------------------------------------

TEST_F(BattlePresentationTest, TheBattleIsToldTimeRunsAndWhetherThePresentationIsIdle) {
    EXPECT_TRUE(battleInput(shown_).presentationIdle);
    EXPECT_TRUE(battleInput(shown_).timeRunning);
    play({AttackNameShown{.attack = AttackId::FIRE}});
    EXPECT_FALSE(battleInput(shown_).presentationIdle);
    EXPECT_TRUE(battleInput(shown_).timeRunning);
}

}  // namespace
}  // namespace ostinato::battle
