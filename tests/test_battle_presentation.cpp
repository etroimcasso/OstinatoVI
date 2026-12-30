// The battle's presentation logic, frame by frame: scripts played command by command, the names and
// messages at the top of the screen and how long each stays up, the damage numerals, the monsters'
// deaths, the list of monster names and the party's poses.
//
// A real battle is started from the cartridge so the text and the battlers are the game's; the
// requests are built by hand. Fails without a cartridge, as every cartridge-reading test does.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "assets/cartridge.h"
#include "battle/action_executor.h"
#include "battle/battle_core.h"
#include "battle/battle_end.h"
#include "battle/battle_sim.h"
#include "battle/battle_start.h"
#include "battle/morph.h"
#include "battle/first_slot_sheet_tiles.h"
#include "battle/party_looks.h"
#include "battle/presentation.h"
#include "data/battle_gfx_tables.h"
#include "data/character_battle_sheet.h"
#include "data/formations.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_gfx_id.h"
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

// An end that asks for one two-frame script the first time it is played on, and is never done: a script
// asked for from inside the battle's own step.
struct ScriptAskingExecutor : ActionExecutor {
    bool asked = false;
    bool continueBattleEnd(BattleState& state, const BattleOutcome&) override {
        if (!asked) {
            state.requests.push_back(RunBattleScript{.commands = {Wait{.frames = 2}}});
            asked = true;
        }
        return false;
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
    void startLobo() { startLobo(executor_); }
    void startLobo(ActionExecutor& executor) {
        shown_ = BattlePresentationState{};
        game::Party party;
        const CharacterPropId actors[]{CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR};
        for (std::size_t i = 0; i < 3; ++i) {
            party.characters[i] = game::startingRecord(actors[i]);
            party.membership[i] = {.party = 1, .slot = static_cast<std::uint8_t>(i)};
        }
        party.currentParty = 1;
        sim_.emplace(BattleStart{.formation = FormationRef::of(FormationId::LOBO)}, party, game::BattleSwitches{},
                     content_->text, content_->monsterSprites, executor);
        tick({OpenBattleScene{}});
    }

    BattlePresentationContext context() const {
        return {.text = content_->text, .metrics = content_->dialogFont.metrics, .sheets = content_->characterSheets};
    }

    void tick(std::vector<BattleRequest> requests = {}, bool confirm = false) {
        tickBattlePresentation(shown_, sim_->shown(), requests, context(), confirm);
    }

    // `commands` played with the party's message speed `speed`, which the presentation reads at every message.
    void play(std::vector<BattleScriptCommand> commands, std::uint8_t speed = kNewGameMessageSpeed) {
        sim_->state().party.config.messageSpeed = speed;
        tick({RunBattleScript{.commands = std::move(commands)}}, false);
    }

    // The final battle's scroll begun and its frames spent, as the battle waits them out before it starts the next
    // stage (BattleSim::tick(), kFramesFromTheScrollToTheNextStage): the stage's script plays on the tick after.
    void scrollIntoTheNextStage() {
        tick({ScrollFinalBattleBackground{}});
        for (int frame = 1; frame < kFinalBattleScrollFrames; ++frame) {
            tick();
        }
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

    const CharacterBattleSheets& sheets() const { return content_->characterSheets; }
    PartyLooks& looks() { return shown_.looks; }
    Battler& member(int position) { return state().at(BattlerSlot::character(position)); }

    // A status put on, or taken off, the member in party slot `position`, with the presentation told of it as
    // the checks after an action tell it.
    void giveStatus(int position, StatusId status) {
        member(position).status.set(status);
        copyStatusesForThePresentation(state());
    }
    void takeStatus(int position, StatusId status) {
        member(position).status.clear(status);
        copyStatusesForThePresentation(state());
    }

    // The look refresh of the member in party slot `position`, its turn come.
    void refreshLookOf(int position) {
        looks().nextLookSlot = static_cast<std::uint8_t>(position);
        refreshPartyMemberLook(looks(), shownBattleOf(state()), sheets());
    }

    // The scene opened again from nothing shown, on a frame that plays a script's one-frame wait, so that the
    // frame refreshes no look of its own.
    void openOnAScriptsFrame() {
        shown_ = BattlePresentationState{};
        tick({OpenBattleScene{}, RunBattleScript{.commands = {Wait{.frames = 1}}}});
    }

    // One frame of the battle and its presentation together, as a host runs them: the presentation with
    // the requests the battle has made, then the battle with what the presentation reports.
    void frame() {
        tickBattlePresentation(shown_, shownBattleOf(state()), sim_->takeRequests(), context(), false);
        sim_->tick(battleInput(shown_));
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
    ScriptAskingExecutor scriptAsking_;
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

// UpdateMonsterNames :331-336 — the frame a name update draws on is the graphics program's own frame wait: the tick
// that takes the request plays it with no look refreshed, and the battle, parked for it, goes on at the next tick.
// An update that draws nothing takes no frame, and the tick refreshes a look as any waiting frame does.
TEST_F(BattlePresentationTest, ANameUpdateThatDrawsRefreshesNoLookOnItsFrame) {
    tick({RefreshMonsterNames{.takesAFrame = true}});
    EXPECT_TRUE(shown_.idle);
    EXPECT_FALSE(shown_.lookRefreshed);
    tick({RefreshMonsterNames{}});
    EXPECT_TRUE(shown_.idle);
    EXPECT_TRUE(shown_.lookRefreshed);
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
    // The frame it appears, then 64 more at the new game's speed; gone on the next, where the script's tail
    // begins.
    for (int frame = 1; frame <= 64; ++frame) {
        tick();
        ASSERT_TRUE(shown_.message) << frame;
    }
    tick();
    EXPECT_FALSE(shown_.message);
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames);
}

// A name's script takes the frame it appears, the hold, the frame it goes, and the script's tail.
TEST_F(BattlePresentationTest, EachMessageSpeedHoldsANameForItsOwnTime) {
    for (std::uint8_t speed = 0; speed <= kSlowestMessageSpeed; ++speed) {
        play({CommandNameShown{.command = BattleCommandId::FIGHT}}, speed);
        EXPECT_EQ(framesUntilIdle(), 1 + messageHoldFrames(speed) + 1 + kScriptTailFrames) << int{speed};
    }
}

// mess_wait (btlgfx_main.asm:22948-22962) reads the speed's three bits and waits MsgSpeedTbl's frames for each of
// the eight (:22899-22900): the config menu's slowest is 5, and a 6 or a 7, which a learning can write, waits 128
// or 144 frames.
TEST_F(BattlePresentationTest, SpeedsSixAndSevenHoldForTheirOwnTimes) {
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 6);
    EXPECT_EQ(framesUntilIdle(), 1 + 128 + 1 + kScriptTailFrames);
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 7);
    EXPECT_EQ(framesUntilIdle(), 1 + 144 + 1 + kScriptTailFrames);
}

// The speed is read at every message, so one changed between two messages holds the second for the new speed.
TEST_F(BattlePresentationTest, ASpeedChangedBetweenMessagesHoldsTheNextForTheNewSpeed) {
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 0);
    EXPECT_EQ(framesUntilIdle(), 1 + messageHoldFrames(0) + 1 + kScriptTailFrames);
    play({CommandNameShown{.command = BattleCommandId::FIGHT}}, 4);
    EXPECT_EQ(framesUntilIdle(), 1 + messageHoldFrames(4) + 1 + kScriptTailFrames);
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
    EXPECT_EQ(framesUntilIdle(), 1 + kSpecialAttackNameFrames + 1 + kScriptTailFrames);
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
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames);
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
    const std::vector<MessageStep> steps = monsterDialogSteps(MonsterDialogShown{.dialog = 1}, shownBattleOf(state()), content_->text);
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
    framesUntilIdle();  // the script's tail
    play({PoseReset{.battler = BattlerSlot::character(2)}});
    EXPECT_TRUE(shown_.waitingPoses[0].has_value());
    EXPECT_FALSE(shown_.waitingPoses[2].has_value());
    framesUntilIdle();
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
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames);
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
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames);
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
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames) << "no numeral held the script past its first frame";
}

// --- what the battle is told of the frame ---------------------------------------------------------

// A frame the battle waits on refreshes a party member's look and tells the battle so (BtlGfx_01 :398); a script's
// own frames (WaitFrame :425-439) and a death fade's after the frame that began it (MonsterDeathAnim :22238,
// :22285) refresh none.
TEST_F(BattlePresentationTest, LookRefreshedIsReportedOnAWaitingFrameAlone) {
    tick();
    EXPECT_TRUE(battleInput(shown_).lookRefreshed);
    play({AttackNameShown{.attack = AttackId::FIRE}});
    EXPECT_FALSE(battleInput(shown_).lookRefreshed);
    tick();
    ASSERT_TRUE(shown_.message);
    EXPECT_FALSE(battleInput(shown_).lookRefreshed);
    framesUntilIdle();
    state().monstersStanding.remove(kLobo);
    tick();  // the fade begins on a frame the battle waits on
    ASSERT_TRUE(shown_.deathFade);
    EXPECT_TRUE(battleInput(shown_).lookRefreshed);
    tick();
    ASSERT_TRUE(shown_.deathFade);
    EXPECT_FALSE(battleInput(shown_).lookRefreshed);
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
    // The death animation runs in the graphics program's whole frame (BtlGfx_01 :402), which a script's own
    // frames are not (WaitFrame :425-439): the first after the script's last command is its tail's first.
    play({AttackNameShown{.attack = AttackId::FIRE}});
    state().monstersStanding.remove(kLobo);
    tick();
    EXPECT_FALSE(shown_.deathFade);
    while (shown_.message) {
        tick();
        EXPECT_FALSE(shown_.deathFade);
    }
    tick();  // the tail's first frame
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
    const MonsterNameList list = monsterNameList(shownBattleOf(battle));
    EXPECT_EQ(list[0], MonsterId::LOBO);
    EXPECT_EQ(list[1], MonsterId::GUARD);
    EXPECT_FALSE(list[2].has_value());

    battle.at(kLobo).nameHidden = true;
    battle.at(BattlerSlot::monster(1)).status.set(StatusId::PETRIFY);
    EXPECT_EQ(monsterNameList(shownBattleOf(battle))[0], MonsterId::GUARD);
    battle.monstersFallen.add(BattlerSlot::monster(2));
    battle.countedInBattle.remove(BattlerSlot::monster(3));
    EXPECT_FALSE(monsterNameList(shownBattleOf(battle))[0].has_value());
}

TEST_F(BattlePresentationTest, ANameListRefreshReadsTheBattleAsItStandsThen) {
    state().at(kLobo).nameHidden = true;
    tick({RefreshMonsterNames{}});
    EXPECT_FALSE(shown_.monsterNames[0].has_value());
}

// --- the view the presentation reads (battle/shown_battle.h) ----------------------------------

// The view of the port's battle holds what the state holds, field by field.
TEST_F(BattlePresentationTest, TheViewOfTheBattleHoldsWhatTheStateHolds) {
    BattleState& battle = state();
    battle.colosseum = true;
    battle.battleType = BattleType::Side;
    battle.backgroundShown = BattleBackgroundId::MAGITEK_TRAIN;
    battle.config.gaugeShown = false;
    battle.party.config.messageSpeed = 5;
    battle.party.characters[1].name[0] = 0x9A;
    battle.awayFromTheField.add(BattlerSlot::character(1));
    battle.statusesForThePresentation[1].set(StatusId::IMP);
    battle.pastTheRecords.maxMpHighByteBelowTheFirst = 0x80;
    battle.outcome = BattleWon{};
    battle.ending = BattleEnding{};
    Battler& member = battle.at(BattlerSlot::character(0));
    member.hp = 77;
    member.maxHp = 88;
    member.morphGauge = 9;
    member.gauge.counter = 0x4321;
    member.backRowShown = true;
    member.actsAsEnemy = true;
    member.status.set(StatusId::SLEEP);
    battle.at(kLobo).nameHidden = true;

    const ShownBattle shown = shownBattleOf(battle);
    EXPECT_EQ(shown.version, battle.version);
    EXPECT_EQ(shown.formation, battle.formation);
    EXPECT_TRUE(shown.colosseum);
    EXPECT_EQ(shown.battleType, BattleType::Side);
    EXPECT_EQ(shown.backgroundShown, BattleBackgroundId::MAGITEK_TRAIN);
    EXPECT_FALSE(shown.gaugeShown);
    EXPECT_EQ(shown.messageSpeed, 5);
    EXPECT_EQ(shown.records[1].name[0], 0x9A);
    EXPECT_EQ(shown.records[1].actor, battle.party.characters[1].actor);
    EXPECT_EQ(shown.monstersStanding, battle.monstersStanding);
    EXPECT_EQ(shown.monstersFallen, battle.monstersFallen);
    EXPECT_EQ(shown.countedInBattle, battle.countedInBattle);
    EXPECT_TRUE(shown.awayFromTheField.has(BattlerSlot::character(1)));
    EXPECT_EQ(shown.hudLines, hudLineOrder(battle));
    EXPECT_TRUE(shown.statusesForThePresentation[1].has(StatusId::IMP));
    EXPECT_EQ(shown.pastTheRecords.maxMpHighByteBelowTheFirst, 0x80);
    ASSERT_TRUE(shown.endingPlayed);
    EXPECT_TRUE(std::holds_alternative<BattleWon>(*shown.endingPlayed));
    const ShownBattler& shownMember = shown.at(BattlerSlot::character(0));
    EXPECT_EQ(shownMember.present, member.present);
    EXPECT_EQ(shownMember.record, member.record);
    EXPECT_EQ(shownMember.graphics, member.graphics);
    EXPECT_EQ(shownMember.hp, 77);
    EXPECT_EQ(shownMember.maxHp, 88);
    EXPECT_EQ(shownMember.morphGauge, 9);
    EXPECT_EQ(shownMember.gauge.counter, 0x4321);
    EXPECT_TRUE(shownMember.backRowShown);
    EXPECT_TRUE(shownMember.actsAsEnemy);
    EXPECT_TRUE(shownMember.status.has(StatusId::SLEEP));
    const ShownBattler& lobo = shown.at(kLobo);
    EXPECT_TRUE(lobo.nameHidden);
    EXPECT_EQ(lobo.monster, battle.at(kLobo).monster);
    EXPECT_EQ(lobo.nameGroup, battle.at(kLobo).nameGroup);

    // An outcome with no ending playing yet is no ending shown.
    battle.ending.reset();
    EXPECT_FALSE(shownBattleOf(battle).endingPlayed);
}

// --- the party's poses (btlgfx _c13071 :6816-6857, DrawCharSprite :7465-7500) -------------------

TEST_F(BattlePresentationTest, APartyMembersStatusPoseOutranksTheWaitingPose) {
    ShownBattler member = shownBattleOf(state()).at(BattlerSlot::character(0));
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
    // G:425-439), before battle event 1 plays (G:273) through the script runner, whose tail follows it
    // (G:22413-22418). The menus' closing frame is the Wait before it.
    state().outcome = BattleWon{};
    state().ending = BattleEnding{.next = BattleEndPart::CloseMenus, .win = {}};
    play({BattleEventPlays{.event = kVictoryEvent}});
    EXPECT_FALSE(shown_.idle);
    EXPECT_TRUE(battleInput(shown_).timeRunning);
    tick();
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames);
    EXPECT_TRUE(battleInput(shown_).timeRunning);
    EXPECT_EQ(framesUntilIdle(), 1 + kScriptTailFrames);
}
TEST_F(BattlePresentationTest, BattleEventOneOutsideAWinsEndTakesNoFramesOfItsOwn) {
    play({BattleEventPlays{.event = kVictoryEvent}});
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames);
}

TEST_F(BattlePresentationTest, AMorphRunningOutInTheCelebrationsFramesLeavesTheSupplyAtNothing) {
    // The meter runs out on the end's fourth time update (DecMorphCounter :2815-2829), which falls on the
    // fanfare's first frame, in the celebration, before the wrap-up keeps the supply (:12064).
    endWithTerraMorphed(BattleWon{}, 0x8000, 0x2400);
    const std::optional<WrapUpSave> saved = playToTheWrapUpsSave();
    ASSERT_TRUE(saved.has_value());
    EXPECT_FALSE(saved->morphed) << "the meter ran out in the celebration's frames";
    EXPECT_EQ(saved->supply, 0);
}

TEST_F(BattlePresentationTest, AWinKeepsTheMorphSupplyTwelveFramesLaterThanALoss) {
    // A loss keeps the supply on the frame the battle ends. A win keeps it once the step back's script has
    // played with its tail (G:22413-22418), the menus have closed, the fanfare's two frames have passed and
    // battle event 1's script has played with its tail: 1 + 4 + 1 + 2 + 4 frames, battle time running on
    // each, six time updates later (:2675-2715).
    endWithTerraMorphed(BattleLost{}, 0xC000, 0x1000);
    const std::optional<WrapUpSave> lost = playToTheWrapUpsSave();
    startLobo();
    endWithTerraMorphed(BattleWon{}, 0xC000, 0x1000);
    const std::optional<WrapUpSave> won = playToTheWrapUpsSave();
    ASSERT_TRUE(lost && won);
    ASSERT_TRUE(lost->morphed && won->morphed);
    EXPECT_EQ(static_cast<std::uint8_t>(won->frame - lost->frame),
              1 + kScriptTailFrames + kCelebrationMenuCloseFrames + kCelebrationFanfareFrames + kScriptTailFrames);
    EXPECT_EQ(lost->meter, 0xC000);
    EXPECT_EQ(won->meter, 0x6000);
    EXPECT_EQ(lost->supply, kMorphSupply * 0xC0 / 256);
    EXPECT_EQ(won->supply, kMorphSupply * 0x60 / 256);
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

// The next time update one frame away, so the end's time updates fall on its odd frames: the frame the battle
// ends on, the first and third of the step back's tail, and the menus' closing frame, the seventh.
void timeUpdateOnTheMenusFrame(BattleState& battle) {
    battle.lastTimeUpdateFrame = static_cast<std::uint8_t>(battle.frameCount - 1);
}

TEST_F(BattlePresentationTest, AFanfareOffWinKeepsTheMorphSupplyOnceTheMenusHaveClosed) {
    // A loss keeps the supply on the frame the battle ends; a fanfare-off win once the step back's script
    // has played with its tail (G:22413-22418) and the menus have closed (_c10105 G:229-237), battle time
    // running through all of them (:2675-2715): four time updates.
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
        EXPECT_EQ(static_cast<std::uint8_t>(won->frame - lost->frame),
                  1 + kScriptTailFrames + kCelebrationMenuCloseFrames);
        EXPECT_EQ(won->meter, 0x8000);
        EXPECT_EQ(won->supply, kMorphSupply * 0x80 / 256);
    }
}

TEST_F(BattlePresentationTest, AMorphRunningOutAsAFanfareOffWinsMenusCloseLeavesTheSupplyAtNothing) {
    // The meter runs out on the end's fourth time update (DecMorphCounter :2815-2829), which falls in the
    // menus' closing frame, before the wrap-up keeps the supply (:12064).
    for (const FanfareOff way : kFanfareOffWays) {
        SCOPED_TRACE(way == FanfareOff::ByTheFormation ? "the formation's flag" : "Shadow just left");
        startLobo();
        turnTheFanfareOff(state(), way);
        endWithTerraMorphed(BattleWon{}, 0x3800, 0x1000);
        timeUpdateOnTheMenusFrame(state());
        const std::optional<WrapUpSave> saved = playToTheWrapUpsSave();
        ASSERT_TRUE(saved.has_value());
        EXPECT_FALSE(saved->morphed) << "the meter ran out as the menus closed";
        EXPECT_EQ(saved->supply, 0);
    }
}

// --- the party's looks (btlgfx _c12f79 :6699-6785, UpdateCharPal :6440-6462, InitCharGfx :8489-8502) ----

TEST_F(BattlePresentationTest, TheOpeningLoadsEverySheetAndRefreshesFiveLooks) {
    // InitCharGfxMain :8236-8257 loads the four sheets; InitCharGfx :8492-8501 then counts a fade turn and
    // refreshes a look for each slot in order, and the opening's own frame command refreshes one more (:382,
    // :398): slots 0, 1, 2, 3 and 0, which leaves the turn with slot 1.
    giveStatus(1, StatusId::IMP);
    openOnAScriptsFrame();
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::TERRA);
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    EXPECT_EQ(looks().members[2].sheetLoaded, CharacterGfxId::EDGAR);
    EXPECT_EQ(looks().members[3].sheetLoaded, std::nullopt);
    EXPECT_EQ(looks().nextLookSlot, 1);
    EXPECT_EQ(looks().fadeTurn, 0);
}

TEST_F(BattlePresentationTest, AMemberInClearAtTheOpeningTakesTheLookOnItsFirstTurnAndIsPassedOverOnItsSecond) {
    // Slot 0's first refresh redraws its sheet and starts its fade at 30 (:6755-6762); the three fade turns
    // after it are the other slots'; its second refresh finds the fade running and changes nothing (:6706-6707).
    giveStatus(0, StatusId::INVISIBLE);
    openOnAScriptsFrame();
    EXPECT_TRUE(looks().members[0].clearLook);
    EXPECT_EQ(looks().members[0].vanishFadeLeft, kVanishFadeStart);
    EXPECT_TRUE(looks().vanishFading);
    EXPECT_EQ(looks().nextLookSlot, 1);
}

TEST_F(BattlePresentationTest, TheOpeningStartsTheLooksFromNothing) {
    // The opening clears the looks before it loads the sheets (_c2d3d5 :43450-43460).
    looks().members[2] = {.sheetLoaded = CharacterGfxId::IMP, .clearLook = true, .vanishFadeLeft = 12};
    looks().vanishFading = true;
    looks().nextLookSlot = 3;
    looks().fadeTurn = 2;
    tick({OpenBattleScene{}, RunBattleScript{.commands = {Wait{.frames = 1}}}});
    EXPECT_EQ(looks().members[2], (PartyMemberLook{.sheetLoaded = CharacterGfxId::EDGAR}));
    EXPECT_FALSE(looks().vanishFading);
    EXPECT_EQ(looks().nextLookSlot, 1);
    EXPECT_EQ(looks().fadeTurn, 0);
}

TEST_F(BattlePresentationTest, AFrameTheBattleWaitsOnRefreshesOneLookInTurn) {
    // BtlGfx_01 :398. The fixture's opening frame played no script, so it refreshed a sixth look: slot 1's.
    EXPECT_EQ(looks().nextLookSlot, 2);
    tick();
    EXPECT_EQ(looks().nextLookSlot, 3);
    tick();
    EXPECT_EQ(looks().nextLookSlot, 0);
    giveStatus(0, StatusId::MORPH);
    tick();
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    EXPECT_EQ(looks().nextLookSlot, 1);
}

TEST_F(BattlePresentationTest, ALookFollowsTheStatusesTheBattleLastToldThePresentation) {
    // _c12f79 reads the statuses as UpdateCharGfxBuf last copied them (battle_main.asm:15256-15275, through
    // _c10df3 :1934-1939) — at an action's end (:1116) and a Jump's leap (:5773) — not as they stand.
    member(0).status.set(StatusId::MORPH);
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::TERRA) << "nothing has told the presentation of Morph";
    copyStatusesForThePresentation(state());
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
}

TEST_F(BattlePresentationTest, AnImpCuredAfterAnActionsChecksKeepsTheImpsSheetUntilTheNext) {
    // A battler joining the field has Imp cleared at its command's tail (_c2147a battle_main.asm:3200-3205,
    // at :3123), after the action's copy (:3117): the imp's sheet stays until the next action's end.
    member(1).status.set(StatusId::IMP);
    copyStatusesForThePresentation(state());
    refreshLookOf(1);
    ASSERT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    member(1).status.clear(StatusId::IMP);
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    copyStatusesForThePresentation(state());
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::LOCKE);
}

TEST_F(BattlePresentationTest, AScriptsOwnFramesRefreshNoLook) {
    // WaitFrame :425-439 runs no look refresh.
    play({Wait{.frames = 3}});
    EXPECT_EQ(looks().nextLookSlot, 2);
    tick();
    tick();
    EXPECT_EQ(looks().nextLookSlot, 2);
    EXPECT_TRUE(shown_.idle);
    tick();
    EXPECT_EQ(looks().nextLookSlot, 3);
}

TEST_F(BattlePresentationTest, EachFrameOfTheBattlesOwnWaitRefreshesALookAndAScriptsWaitRefreshesNone) {
    // The battle's end waits with thirty-two one-frame commands of its own (battle_main.asm:12076-12080),
    // each a look refresh (BtlGfx_01 :398); a wait inside the graphics program is WaitFrame's (:425-439).
    ASSERT_EQ(looks().nextLookSlot, 2);
    play({BattleWait{.frames = 3}});
    EXPECT_EQ(looks().nextLookSlot, 3);
    EXPECT_FALSE(shown_.idle);
    tick();
    EXPECT_EQ(looks().nextLookSlot, 0);
    tick();
    EXPECT_EQ(looks().nextLookSlot, 1);
    EXPECT_TRUE(shown_.idle);

    play({Wait{.frames = 3}});
    tick();
    tick();
    EXPECT_EQ(looks().nextLookSlot, 1);
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, TheDeathFadesFramesRefreshNoLook) {
    // MonsterDeathAnim :22222-22317 takes its frames inside the one frame command that begins it, each a
    // WaitFrame (:22238, :22285): a look is refreshed on the frame the fade begins, before it (:398, :402),
    // and on none of the fade's own.
    state().monstersStanding.remove(kLobo);
    tick();
    ASSERT_TRUE(shown_.deathFade);
    EXPECT_EQ(looks().nextLookSlot, 3);
    while (shown_.deathFade) {
        EXPECT_EQ(looks().nextLookSlot, 3);
        tick();
    }
    EXPECT_EQ(looks().nextLookSlot, 3);
    tick();
    EXPECT_EQ(looks().nextLookSlot, 0);
}

TEST_F(BattlePresentationTest, AMorphedMembersSheetIsEsperTerrasUntilMorphEnds) {
    // :6713-6724, then :6737-6744 once Morph is gone.
    giveStatus(0, StatusId::MORPH);
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    EXPECT_EQ(looks().nextLookSlot, 1);
    takeStatus(0, StatusId::MORPH);
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::TERRA);
}

TEST_F(BattlePresentationTest, AnImpsSheetIsTheImpsUntilItIsCuredAndMorphOutranksImp) {
    // :6725-6736; Morph is tested first (:6713-6715).
    giveStatus(1, StatusId::IMP);
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    giveStatus(1, StatusId::MORPH);
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    takeStatus(1, StatusId::MORPH);
    takeStatus(1, StatusId::IMP);
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::LOCKE);
}

TEST_F(BattlePresentationTest, AMemberWithNoGraphicsLoadsNothingButEsperTerraUnderMorph) {
    // A graphics byte of $FF loads nothing (LoadCharGfx :8512-8514) and is what the look compares with
    // (:6737-6744).
    member(2).graphics.reset();
    refreshLookOf(2);
    EXPECT_EQ(looks().members[2].sheetLoaded, std::nullopt);
    giveStatus(2, StatusId::MORPH);
    refreshLookOf(2);
    EXPECT_EQ(looks().members[2].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    takeStatus(2, StatusId::MORPH);
    refreshLookOf(2);
    EXPECT_EQ(looks().members[2].sheetLoaded, std::nullopt);
}

TEST_F(BattlePresentationTest, AMembersChangedGraphicsAreLoadedOnItsTurn) {
    // :6737-6744: the Moogle Suit's graphics, written by an equipment refresh.
    member(1).graphics = CharacterGfxId::MOG;
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::MOG);
}

TEST_F(BattlePresentationTest, WhetherThePartyCanRunNowChangesNoLook) {
    // The look reads the formation's flag ($2F4B bit 0, :6710-6712), not the battle's own verdict on
    // running, which a pincer or a monster that cannot be run from also sets.
    ASSERT_FALSE(getFormationAux(state().formation).runningDisabled());
    state().cannotRun = true;
    giveStatus(0, StatusId::MORPH);
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
}

TEST_F(BattlePresentationTest, WhereTheFormationTurnsRunningOffNoStatusChangesALook) {
    // :6710-6712 and :6745-6747: with running disabled the member's own graphics are loaded and Clear
    // redraws nothing. The formation's flag is loaded with the formation (LoadBattleProp
    // battle_main.asm:7973-7974).
    const auto found = std::find_if(formationAux().begin(), formationAux().end(),
                                    [](const FormationAuxEntry& entry) { return entry.record.runningDisabled(); });
    ASSERT_NE(found, formationAux().end());
    state().formation = found->id;
    giveStatus(0, StatusId::MORPH);
    giveStatus(0, StatusId::IMP);
    giveStatus(0, StatusId::INVISIBLE);
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0], (PartyMemberLook{.sheetLoaded = CharacterGfxId::TERRA}));
    EXPECT_FALSE(looks().vanishFading);

    // A Clear look already on is undone there (:6763-6774).
    looks().members[0].clearLook = true;
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0],
              (PartyMemberLook{.sheetLoaded = CharacterGfxId::TERRA, .clearLook = false, .vanishFadeLeft = kVanishFadeStart}));
    EXPECT_TRUE(looks().vanishFading);
}

TEST_F(BattlePresentationTest, ClearRedrawsTheSheetAndStartsTheFadeWhenNoFadeIsUnderWay) {
    // :6745-6762.
    giveStatus(1, StatusId::INVISIBLE);
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1],
              (PartyMemberLook{.sheetLoaded = CharacterGfxId::LOCKE, .clearLook = true, .vanishFadeLeft = kVanishFadeStart}));
    EXPECT_TRUE(looks().vanishFading);
}

TEST_F(BattlePresentationTest, ASecondMembersClearWaitsForTheFirstsFadeToEnd) {
    // :6752-6754: one fade at a time.
    giveStatus(1, StatusId::INVISIBLE);
    giveStatus(2, StatusId::INVISIBLE);
    refreshLookOf(1);
    refreshLookOf(2);
    EXPECT_FALSE(looks().members[2].clearLook);
    EXPECT_EQ(looks().members[2].vanishFadeLeft, 0);
    looks().members[1].vanishFadeLeft = 0;
    looks().vanishFading = false;
    refreshLookOf(2);
    EXPECT_TRUE(looks().members[2].clearLook);
    EXPECT_EQ(looks().members[2].vanishFadeLeft, kVanishFadeStart);
}

TEST_F(BattlePresentationTest, TheFadeCountsTwoOnEachOfTheMembersTurnsAndLetsClearLooksChangeAgainAtItsEnd) {
    // UpdateCharPal :6441-6445, :6454-6459: the slot after the frame counter's low two bits, 2 off a
    // running fade, and at nothing left the fade is over. Thirty takes fifteen of the member's turns.
    looks().members[1].vanishFadeLeft = kVanishFadeStart;
    looks().vanishFading = true;
    looks().fadeTurn = 0;
    countVanishFade(looks());  // slot 0's turn
    EXPECT_EQ(looks().members[1].vanishFadeLeft, 30);
    EXPECT_EQ(looks().fadeTurn, 1);
    countVanishFade(looks());  // slot 1's first
    EXPECT_EQ(looks().members[1].vanishFadeLeft, 28);
    for (int frame = 3; frame <= 57; ++frame) {
        countVanishFade(looks());
    }
    EXPECT_EQ(looks().members[1].vanishFadeLeft, 2);  // fourteen turns
    EXPECT_TRUE(looks().vanishFading);
    countVanishFade(looks());  // the fifty-eighth frame, slot 1's fifteenth turn
    EXPECT_EQ(looks().members[1].vanishFadeLeft, 0);
    EXPECT_FALSE(looks().vanishFading);
    EXPECT_EQ(looks().fadeTurn, 2);
}

TEST_F(BattlePresentationTest, EveryFrameCountsTheFade) {
    // The interrupt runs UpdateCharPal once a frame (:1736-1738) and steps the frame counter (:1774),
    // whatever the frame plays.
    looks().members[0].vanishFadeLeft = kVanishFadeStart;
    looks().vanishFading = true;
    looks().fadeTurn = 0;
    play({Wait{.frames = 5}});  // slot 0's turn
    EXPECT_EQ(looks().members[0].vanishFadeLeft, 28);
    tick();
    tick();
    tick();
    EXPECT_EQ(looks().members[0].vanishFadeLeft, 28);
    tick();  // slot 0's turn again
    EXPECT_EQ(looks().members[0].vanishFadeLeft, 26);
}

TEST_F(BattlePresentationTest, ALookIsNotRefreshedWhileItsFadeRunsButItsTurnPasses) {
    // :6706-6707, then :6784.
    looks().members[0].vanishFadeLeft = 2;
    looks().vanishFading = true;
    giveStatus(0, StatusId::MORPH);
    refreshLookOf(0);
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::TERRA);
    EXPECT_EQ(looks().nextLookSlot, 1);
}

TEST_F(BattlePresentationTest, ALoadDropsTheClearLookAndClearTakesItAgainInTheSameRefresh) {
    // :6728-6735 loads the imp's sheet and clears the look; :6745-6762 then finds the look off and no fade
    // under way.
    looks().members[1].clearLook = true;
    giveStatus(1, StatusId::INVISIBLE);
    giveStatus(1, StatusId::IMP);
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1],
              (PartyMemberLook{.sheetLoaded = CharacterGfxId::IMP, .clearLook = true, .vanishFadeLeft = kVanishFadeStart}));
    EXPECT_TRUE(looks().vanishFading);
}

TEST_F(BattlePresentationTest, WhenClearEndsTheSheetIsLoadedAgainUnderAFade) {
    // :6763-6774.
    looks().members[1].clearLook = true;
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1],
              (PartyMemberLook{.sheetLoaded = CharacterGfxId::LOCKE, .clearLook = false, .vanishFadeLeft = kVanishFadeStart}));
    EXPECT_TRUE(looks().vanishFading);

    // Not while another member's fade runs (:6765-6766).
    looks().members[2].clearLook = true;
    refreshLookOf(2);
    EXPECT_TRUE(looks().members[2].clearLook);
    EXPECT_EQ(looks().members[2].vanishFadeLeft, 0);
}

TEST_F(BattlePresentationTest, ALoadOfTheFirstMembersSheetLaysItsThreeTiles) {
    // LoadCharGfx :8540-8562 lays every tile of the sheet, the three the battle writes into among them.
    EXPECT_EQ(looks().firstSlotTiles, sheetTilesTheBattleWrites(sheets(), CharacterGfxId::TERRA));
    giveStatus(0, StatusId::MORPH);
    refreshLookOf(0);
    EXPECT_EQ(looks().firstSlotTiles, sheetTilesTheBattleWrites(sheets(), CharacterGfxId::ESPER_TERRA));
    // Another member's load lays none of them.
    giveStatus(1, StatusId::IMP);
    refreshLookOf(1);
    EXPECT_EQ(looks().firstSlotTiles, sheetTilesTheBattleWrites(sheets(), CharacterGfxId::ESPER_TERRA));
}

TEST_F(BattlePresentationTest, TheFirstMembersTilesTakeInWhatTheBattleWroteAndClearRedrawsThemWithIt) {
    // The battle's writes land in the sheet where they are made (UpdateSRAM :12111-12119, UpdateCharProp
    // :5616-5620), and the Clear redraw runs over the sheet as it stands (_c13106 :6919-6941).
    state().pastTheRecords.recordForNoRecord.hp = 0x1234;
    state().pastTheRecords.recordForNoRecord.weapon = static_cast<ItemId>(0x5A);
    state().pastTheRecords.weaponBelowTheFirst = static_cast<ItemId>(0xA7);
    FirstSlotSheetTiles expected = looks().firstSlotTiles;
    writePastTheRecordsInto(expected, state().pastTheRecords);
    play({Wait{.frames = 2}});
    EXPECT_EQ(looks().firstSlotTiles, expected);

    giveStatus(0, StatusId::INVISIBLE);
    looks().nextLookSlot = 0;
    tick();
    tick();  // the first frame with no script: slot 0's turn
    ASSERT_TRUE(looks().members[0].clearLook);
    clearLookRewrite(expected);
    EXPECT_EQ(looks().firstSlotTiles, expected);
}

TEST_F(BattlePresentationTest, AFirstMemberWithNoGraphicsLeavesTheTilesAsTheBattleHasThem) {
    // LoadCharGfx :8512-8514 lays nothing for $FF.
    member(0).graphics.reset();
    state().pastTheRecords.recordForNoRecord.hp = 0x1234;
    openOnAScriptsFrame();
    FirstSlotSheetTiles expected;
    writePastTheRecordsInto(expected, state().pastTheRecords);
    EXPECT_EQ(looks().members[0].sheetLoaded, std::nullopt);
    EXPECT_EQ(looks().firstSlotTiles, expected);
}

TEST_F(BattlePresentationTest, TheFinalBattlesNextStageLoadsTheSheetsAgainAndLeavesTheLooks) {
    // The script command that scrolls the background on (GfxCmd_12 :22118-22124, _c19275 :22038-22104) ends
    // by running InitCharGfxMain alone (_c10076 :165 at :22093, InitCharGfxFinalBattle :8481-8483): the sheets
    // from each member's graphics as they stand, and no look refreshed, no Clear look taken off, the look
    // refresh's turn left where it was. The load clears the frame counter (:8418-8419), which the fade's turns
    // follow: the next fade turn is the slot after the counter's, the second (UpdateCharPal :6441-6445).
    // The scroll's own request loads nothing (BtlGfx_0c :120-149), and neither does a formation change that
    // scrolls nothing (:22121-22124).
    looks().members[0].sheetLoaded = CharacterGfxId::ESPER_TERRA;
    tick({ScrollFinalBattleBackground{}, RunBattleScript{.commands = {Wait{.frames = 1}}}});
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    play({FormationChanges{.scrollBackground = false, .monsters = shown_.monstersShown}});
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    framesUntilIdle();  // the script's tail, whose look refreshes the looks below lay over
    looks().members[0].sheetLoaded = CharacterGfxId::ESPER_TERRA;
    looks().members[1] = {.sheetLoaded = CharacterGfxId::IMP, .clearLook = true};
    looks().vanishFading = false;
    looks().nextLookSlot = 3;
    looks().fadeTurn = 2;
    play({FormationChanges{.scrollBackground = true, .monsters = shown_.monstersShown}});
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::TERRA);
    EXPECT_EQ(looks().members[1], (PartyMemberLook{.sheetLoaded = CharacterGfxId::LOCKE, .clearLook = true}));
    EXPECT_EQ(looks().members[2].sheetLoaded, CharacterGfxId::EDGAR);
    EXPECT_FALSE(looks().vanishFading);
    EXPECT_EQ(looks().nextLookSlot, 3);
    EXPECT_EQ(looks().fadeTurn, 1);
    EXPECT_EQ(looks().firstSlotTiles, sheetTilesTheBattleWrites(sheets(), CharacterGfxId::TERRA));
}

TEST_F(BattlePresentationTest, TheFinalBattlesScrollHoldsItsFramesWithBattleTimeStoppedAndNoLookRefreshed) {
    // BtlGfx_0c btlgfx_main.asm:120-149: kFinalBattleScrollFrames frames of the graphics program's own, battle time
    // stopped (:135) and no look step, the presentation idle again on the frame after them. The script the stage
    // asks for plays after the scroll.
    tick({ScrollFinalBattleBackground{}});
    for (int frame = 0; frame < kFinalBattleScrollFrames; ++frame) {
        EXPECT_FALSE(shown_.idle) << frame;
        EXPECT_FALSE(shown_.timeRunning) << frame;
        EXPECT_FALSE(shown_.lookRefreshed) << frame;
        tick();
    }
    EXPECT_TRUE(shown_.idle);
    EXPECT_TRUE(shown_.timeRunning);
    EXPECT_TRUE(shown_.lookRefreshed);

    // A script of one wait plays on the frame after the scroll's last and, being only a wait, takes no tail
    // (:22413-22418).
    tick({ScrollFinalBattleBackground{}, RunBattleScript{.commands = {Wait{.frames = 1}}}});
    EXPECT_EQ(framesUntilIdle(), kFinalBattleScrollFrames + 1);
}

TEST_F(BattlePresentationTest, ALoadOfThePartysSheetsGivesTheNextFadeTurnToTheSecondSlot) {
    // InitCharGfxMain :8418-8419 clears the frame counter on every load, and a fade turn is the slot after
    // the counter's low two bits (UpdateCharPal :6441-6445).
    for (const std::uint8_t turn : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{3}}) {
        looks().fadeTurn = turn;
        loadPartySheets(looks(), shownBattleOf(state()), sheets());
        EXPECT_EQ(looks().fadeTurn, 1) << static_cast<int>(turn);
    }
}

TEST_F(BattlePresentationTest, TheFinalBattlesNextStageStartsThePoseCountersAgain) {
    // InitCharGfxMain :8420-8426 sets the four members' counters to 0, 2, 4 and 6 on every load of the
    // sheets, the next stage's among them; each then counts the frame, as on the opening's.
    for (int frames = 0; frames < 5; ++frames) {
        tick();
    }
    scrollIntoTheNextStage();
    ASSERT_NE(shown_.poseCounters, (std::array<std::uint8_t, kPartySlots>{0, 2, 4, 6}));
    play({FormationChanges{.scrollBackground = true, .monsters = shown_.monstersShown}});
    EXPECT_EQ(shown_.poseCounters, (std::array<std::uint8_t, kPartySlots>{0, 2, 4, 6}));
    tick();
    EXPECT_EQ(shown_.poseCounters, (std::array<std::uint8_t, kPartySlots>{1, 3, 5, 7}));

    // The opening's load starts them the same way.
    for (int frames = 0; frames < 3; ++frames) {
        tick();
    }
    tick({OpenBattleScene{}});
    EXPECT_EQ(shown_.poseCounters, (std::array<std::uint8_t, kPartySlots>{1, 3, 5, 7}));
}

TEST_F(BattlePresentationTest, AFadeCutByTheFinalBattlesScrollLeavesClearLooksLockedForTheRestOfTheBattle) {
    // The scroll zeroes the four slots' vanish counts with the rest of $6178-$6235 (BtlGfx_0c :144-148) and
    // not the fade's lock, which only a count reaching zero frees (UpdateCharPal :6454-6459).
    giveStatus(1, StatusId::INVISIBLE);
    refreshLookOf(1);
    ASSERT_EQ(looks().members[1].vanishFadeLeft, kVanishFadeStart);
    ASSERT_TRUE(looks().vanishFading);
    tick({ScrollFinalBattleBackground{}, RunBattleScript{.commands = {Wait{.frames = 1}}}});
    EXPECT_EQ(looks().members[1].vanishFadeLeft, 0);
    EXPECT_TRUE(looks().members[1].clearLook);
    EXPECT_TRUE(looks().vanishFading);

    // No frame frees the lock, so no Clear look comes or goes.
    for (int frame = 0; frame < 200; ++frame) {
        tick();
    }
    EXPECT_TRUE(looks().vanishFading);
    takeStatus(1, StatusId::INVISIBLE);
    giveStatus(2, StatusId::INVISIBLE);
    refreshLookOf(1);
    refreshLookOf(2);
    EXPECT_TRUE(looks().members[1].clearLook);
    EXPECT_FALSE(looks().members[2].clearLook);

    // A load still drops the look (:6744).
    giveStatus(1, StatusId::IMP);
    refreshLookOf(1);
    EXPECT_EQ(looks().members[1], (PartyMemberLook{.sheetLoaded = CharacterGfxId::IMP}));
}

TEST_F(BattlePresentationTest, ALoadOrARedrawOfTheFirstMembersSheetHandsItsBytesToTheBattle) {
    // The fixture's opening loaded the first member's sheet on the frame just played.
    ASSERT_TRUE(looks().pastTheRecordsFromTheSheet.has_value());
    EXPECT_EQ(*looks().pastTheRecordsFromTheSheet,
              pastTheRecordsIn(sheetTilesTheBattleWrites(sheets(), CharacterGfxId::TERRA)));
    EXPECT_EQ(battleInput(shown_).pastTheRecords, looks().pastTheRecordsFromTheSheet);

    // A frame with no load and no redraw hands nothing on, and neither does another member's load.
    tick();
    EXPECT_EQ(looks().pastTheRecordsFromTheSheet, std::nullopt);
    EXPECT_EQ(battleInput(shown_).pastTheRecords, std::nullopt);
    giveStatus(1, StatusId::IMP);
    looks().nextLookSlot = 1;
    tick();
    ASSERT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    EXPECT_EQ(battleInput(shown_).pastTheRecords, std::nullopt);

    // The first member's Clear redraw hands the redrawn bytes on.
    giveStatus(0, StatusId::INVISIBLE);
    looks().nextLookSlot = 0;
    tick();
    ASSERT_TRUE(looks().members[0].clearLook);
    ASSERT_TRUE(battleInput(shown_).pastTheRecords.has_value());
    EXPECT_EQ(*battleInput(shown_).pastTheRecords, pastTheRecordsIn(looks().firstSlotTiles));
}

TEST_F(BattlePresentationTest, AHostsFrameCarriesTheSheetsBytesIntoTheBattle) {
    // Esper Terra's sheet loaded for the first member in a frame's presentation tick is what the battle
    // holds once the same frame's battle tick has run: the graphics program's frame comes before the loop's
    // body (battle_main.asm:72-74).
    sim_->takeRequests();
    giveStatus(0, StatusId::MORPH);
    looks().nextLookSlot = 0;
    const PastTheRecords left = pastTheRecordsIn(sheetTilesTheBattleWrites(sheets(), CharacterGfxId::ESPER_TERRA));
    ASSERT_NE(left, PastTheRecords{});
    ASSERT_NE(state().pastTheRecords, left);
    frame();
    ASSERT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    EXPECT_EQ(state().pastTheRecords, left);
}

TEST_F(BattlePresentationTest, ALookRefreshsSheetLoadIsHandedToTheBattle) {
    // A look refresh that loads a sheet (_c12f79 :6737-6744, :6766-6770) loads it through LoadCharGfx, which
    // saves the data bank, $7E, into the cell below the first record (:8531), whichever sheet it loads. A refresh
    // that loads nothing hands nothing, and so does a member with no graphics, whose load returns before any push
    // (:8512-8514), and a Clear redraw (_c13106 :6904-6945). The fixture's opening frame left the turn with
    // slot 2.
    tick();  // slot 2's look: Edgar's sheet, loaded already
    EXPECT_EQ(battleInput(shown_).actorLeftBelowTheRecords, std::nullopt);

    giveStatus(1, StatusId::IMP);
    looks().nextLookSlot = 1;
    tick();
    ASSERT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    EXPECT_EQ(battleInput(shown_).actorLeftBelowTheRecords,
              std::optional<std::uint8_t>{battle::kActorASheetLoadLeaves});
    tick();  // slot 2's look again: the hand lasts its own frame
    EXPECT_EQ(battleInput(shown_).actorLeftBelowTheRecords, std::nullopt);

    looks().nextLookSlot = 3;
    tick();
    ASSERT_EQ(looks().members[3].sheetLoaded, std::nullopt);
    EXPECT_EQ(battleInput(shown_).actorLeftBelowTheRecords, std::nullopt);

    // Clear's redraw hands nothing; the load as Clear goes hands the data bank.
    giveStatus(2, StatusId::INVISIBLE);
    looks().actorLeftBelowTheRecords.reset();
    refreshLookOf(2);
    ASSERT_TRUE(looks().members[2].clearLook);
    EXPECT_EQ(looks().actorLeftBelowTheRecords, std::nullopt);
    while (looks().vanishFading) {
        countVanishFade(looks());
    }
    takeStatus(2, StatusId::INVISIBLE);
    refreshLookOf(2);
    ASSERT_FALSE(looks().members[2].clearLook);
    EXPECT_EQ(looks().actorLeftBelowTheRecords, std::optional<std::uint8_t>{battle::kActorASheetLoadLeaves});

    // A host's frame: the battle holds the load's byte once the same frame's battle tick has run.
    sim_->takeRequests();
    giveStatus(0, StatusId::MORPH);
    looks().nextLookSlot = 0;
    frame();
    ASSERT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    EXPECT_EQ(state().actorLeftBelowTheRecords, std::optional<std::uint8_t>{battle::kActorASheetLoadLeaves});
}

TEST_F(BattlePresentationTest, TheOpeningsAndAStagesLoadsHandNothing) {
    // The opening's load of every sheet and its five look refreshes (InitCharGfxMain :8236-8257, InitCharGfx
    // :8492-8501, BtlGfx_00 :382) come before the battle loop's first frame wait (battle_main.asm:64, :72-73),
    // whose frame interrupt writes the cell below the first record after them: an imp's load among them hands
    // nothing. The final battle's next stage loads every sheet in its script (_c19275 :22093), frames before
    // the stage's first wait, and hands nothing either; the script's tail then refreshes each look, and a
    // refresh that loads a sheet hands the data bank the load saves.
    giveStatus(1, StatusId::IMP);
    openOnAScriptsFrame();
    ASSERT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    EXPECT_EQ(battleInput(shown_).actorLeftBelowTheRecords, std::nullopt);

    scrollIntoTheNextStage();
    play({FormationChanges{.scrollBackground = true, .monsters = shown_.monstersShown}});
    ASSERT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::LOCKE);
    EXPECT_EQ(battleInput(shown_).actorLeftBelowTheRecords, std::nullopt);

    bool impsHanded = false;
    for (int frame = 0; frame < kScriptTailFrames && !shown_.idle; ++frame) {
        tick();
        impsHanded = impsHanded || battleInput(shown_).actorLeftBelowTheRecords ==
                                       std::optional<std::uint8_t>{battle::kActorASheetLoadLeaves};
    }
    EXPECT_EQ(looks().members[1].sheetLoaded, CharacterGfxId::IMP);
    EXPECT_TRUE(impsHanded) << "the tail's refresh of slot 1 loads the imp's sheet";
}

// --- a script's tail (btlgfx_main.asm:22413-22418) ------------------------------------------------------

TEST_F(BattlePresentationTest, AScriptsLastCommandIsFollowedByFourFramesThatRefreshALook) {
    // Past a script's last command the script runner calls the graphics program's whole frame four times
    // (:22413-22418), each refreshing one party member's look (BtlGfx_01 :398); the battle goes on from the
    // fourth. The fixture's opening frame left the turn with slot 2.
    ASSERT_EQ(looks().nextLookSlot, 2);
    play({StepBack{}, Wait{.frames = 2}});
    tick();  // the wait's second frame: the script's last command ends
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames);
    EXPECT_EQ(looks().nextLookSlot, 2) << "a script's own frames refresh no look";
    EXPECT_FALSE(shown_.idle);
    for (int frame = 1; frame <= kScriptTailFrames; ++frame) {
        tick();
        EXPECT_EQ(looks().nextLookSlot, (2 + frame) % kPartySlots) << frame;
        EXPECT_EQ(shown_.tailLeft, kScriptTailFrames - frame) << frame;
        EXPECT_EQ(shown_.idle, frame == kScriptTailFrames) << frame;
    }
}

TEST_F(BattlePresentationTest, TheTailPlaysTheDeathsAndRunsTime) {
    // Each of the tail's frames runs the death animation (BtlGfx_01 :402), whose own frames lie inside the tail
    // frame that began it (MonsterDeathAnim :22238, :22285), and battle time (:404-406).
    play({StepBack{}});  // a script of commands that take no frames: done on its first frame
    ASSERT_EQ(shown_.tailLeft, kScriptTailFrames);
    state().monstersStanding.remove(kLobo);
    tick();  // the tail's first frame: a look refreshed, then the fade begins
    ASSERT_TRUE(shown_.deathFade);
    EXPECT_TRUE(battleInput(shown_).timeRunning);
    EXPECT_EQ(shown_.tailLeft, kScriptTailFrames - 1);
    while (shown_.deathFade) {
        tick();
        EXPECT_EQ(shown_.tailLeft, kScriptTailFrames - 1) << "a fade's own frame is no frame of the tail";
        EXPECT_FALSE(shown_.idle);
        EXPECT_TRUE(battleInput(shown_).timeRunning);
    }
    EXPECT_FALSE(shown_.monstersShown.has(kLobo));
    tick();
    tick();
    EXPECT_FALSE(shown_.idle);
    tick();
    EXPECT_EQ(shown_.tailLeft, 0);
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, AWaitAloneHasNoTail) {
    // The celebration's menus closing is a wait of the graphics program's own, BtlGfx_08 :246, not a script.
    play({Wait{.frames = 2}});
    tick();
    EXPECT_EQ(shown_.tailLeft, 0);
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, ABattleWaitAloneHasNoTail) {
    // The wrap-up's wait is the battle's own frame commands, $01 (battle_main.asm:12076-12080), not a script.
    play({BattleWait{.frames = 2}});
    tick();
    EXPECT_EQ(shown_.tailLeft, 0);
    EXPECT_TRUE(shown_.idle);
}

TEST_F(BattlePresentationTest, TheNextScriptWaitsForTheTail) {
    // A script runs whole, its tail included, before the battle asks for the next (ExecBtlGfx $04).
    tick({RunBattleScript{.commands = {StepBack{}}},
          RunBattleScript{.commands = {AttackNameShown{.attack = AttackId::FIRE}}}});
    EXPECT_FALSE(shown_.message);
    EXPECT_EQ(shown_.scripts.size(), 1u);
    for (int frame = 1; frame <= kScriptTailFrames; ++frame) {
        tick();
        EXPECT_FALSE(shown_.message) << frame;
    }
    tick();
    EXPECT_TRUE(shown_.message);
}

TEST_F(BattlePresentationTest, AStagesScriptTailLoadsACarriedMorphsSheet) {
    // The final battle's next stage reloads every sheet from the members' graphics (_c19275 :22093): Terra's
    // for a Morphed Terra. Its script's tail then refreshes each slot's look before the stage's first step
    // (:22413-22418), loading Esper Terra's sheet for her (_c12f79 :6713-6721) and laying its tiles past the
    // records, which the battle takes in its tick of the same frame.
    giveStatus(0, StatusId::MORPH);
    refreshLookOf(0);
    ASSERT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    scrollIntoTheNextStage();
    play({FormationChanges{.scrollBackground = true, .monsters = shown_.monstersShown}});
    ASSERT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::TERRA);
    const PastTheRecords esperTerras =
        pastTheRecordsIn(sheetTilesTheBattleWrites(sheets(), CharacterGfxId::ESPER_TERRA));
    bool handed = false;
    for (int frame = 0; frame < kScriptTailFrames && !shown_.idle; ++frame) {
        tick();
        handed = handed || battleInput(shown_).pastTheRecords == esperTerras;
    }
    EXPECT_EQ(looks().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
    EXPECT_TRUE(handed) << "Esper Terra's tiles reach the battle by the stage's first step";
    EXPECT_TRUE(shown_.idle);
}

// --- a host's frame (battle_main.asm:64-74, BtlGfx_00 btlgfx_main.asm:379-384, BtlGfx_01 :392-409) --------

TEST_F(BattlePresentationTest, TheFirstFramesStepReadsWhatTheOpeningLeftPastTheRecords) {
    // The opening loads the party's sheets and refreshes five looks inside the battle's start
    // (battle_main.asm:64); the loop's first frame command refreshes a sixth (:72-73, BtlGfx_01 :398), and
    // the loop's first step comes after both (:74).
    shown_ = BattlePresentationState{};
    ASSERT_EQ(member(0).graphics, CharacterGfxId::TERRA);
    state().pastTheRecords.recordForNoRecord.level = 9;
    const PastTheRecords left = pastTheRecordsIn(sheetTilesTheBattleWrites(sheets(), CharacterGfxId::TERRA));
    ASSERT_NE(state().pastTheRecords, left);
    frame();
    EXPECT_EQ(state().pastTheRecords, left);
    EXPECT_EQ(looks().nextLookSlot, 2);
}

TEST_F(BattlePresentationTest, AScriptTheBattlesStepAsksForPlaysFromTheNextFrame) {
    // A script's first frame is the vblank after the step that asked for it (BtlGfx_01 :395, WaitFrame :428).
    startLobo(scriptAsking_);
    sim_->takeRequests();
    state().outcome = BattleWon{};
    frame();
    ASSERT_TRUE(scriptAsking_.asked);
    EXPECT_TRUE(battleInput(shown_).presentationIdle);
    EXPECT_TRUE(shown_.scripts.empty());
    frame();
    EXPECT_FALSE(battleInput(shown_).presentationIdle);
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
