// A battle's end (docs/contracts/battle_rewards.md § A-§ R), worked out by hand from the original:
// what each ending runs; the wrap-up every ending but two runs — the Morph supply kept, the menus
// closed last slot first, no menu opening again, 32 frames, every hand put away, the items obtained
// merged, and equipment the Item menu changed taking effect; and the win, whole, in its order — the
// celebration, the colosseum, the experience and gold, the Cat Hood and the Exp. Egg, the levels and
// what they teach, the lores, the dance, the drops and the gold — with the write-back's party byte.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "battle/battle_end.h"
#include "battle/battle_inventory.h"
#include "battle/battle_start.h"
#include "battle/items_obtained.h"
#include "battle/party_setup.h"
#include "battle/past_a_table.h"
#include "battle/past_the_records.h"
#include "battle/record_index.h"
#include "battle/spell_lists.h"
#include "data/battle_magic_points.h"
#include "data/esper_properties.h"
#include "data/formations.h"
#include "data/level_up.h"
#include "data/monster_items.h"
#include "data/rng_table.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/esper_bonus.h"
#include "ostinato/game_version.h"
#include "ostinato/item_effects.h"
#include "ostinato/item_id.h"
#include "ostinato/status_id.h"
#include "party_test_support.h"

namespace ostinato::test {
namespace {

using battle::BattleItem;
using battle::BattlerSlot;
using battle::BattleState;

BattleItem itemOf(ItemId id, std::uint8_t quantity) {
    static const BattleState noParty;
    return battle::battleItem(noParty, id, quantity);
}

BattleState wrappedUp(BattleState state, battle::WrapUpCaller caller = battle::WrapUpCaller::TheWin) {
    battle::NullExecutor executor;
    battle::wrapUpBattle(state, executor, caller);
    return state;
}

TEST(WrapUp, ItClosesEveryMenuLastSlotFirstAndWaits32Frames) {
    // _c24903 :12065-12080: slots 3 to 0, each meter shown emptied and its menu closed ($03), menus kept
    // from opening ($b1.7), then 32 waits for a frame.
    BattleState state;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        state.at(BattlerSlot::character(position)).morphGauge = 200;
    }
    state = wrappedUp(state);
    ASSERT_EQ(state.requests.size(), 5u);
    for (int i = 0; i < 4; ++i) {
        const auto& closed = std::get<battle::CloseBattleMenu>(state.requests[static_cast<std::size_t>(i)]);
        EXPECT_EQ(closed.character, BattlerSlot::character(3 - i));
    }
    const auto& script = std::get<battle::RunBattleScript>(state.requests[4]);
    ASSERT_EQ(script.commands.size(), 1u);
    // The wait is the battle's own, thirty-two one-frame commands (:12076-12080).
    ASSERT_TRUE(std::holds_alternative<battle::BattleWait>(script.commands[0]));
    EXPECT_EQ(std::get<battle::BattleWait>(script.commands[0]).frames, 32);
    EXPECT_TRUE(state.menusDisabled);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        EXPECT_EQ(state.at(BattlerSlot::character(position)).morphGauge, 0) << position;
    }
}

TEST(WrapUp, EveryHandIsPutAwayWhetherOrNotItWasMarked) {
    // `lda #$0f; tsb $3a8c` (:12081-12082) marks all four before _c262c7 runs: an item chosen for Item
    // or Throw and never used comes back. Last slot first.
    BattleState state;
    state.at(BattlerSlot::character(0)).itemInHand = ItemId::POTION;
    state.at(BattlerSlot::character(3)).itemInHand = ItemId::ETHER;
    state = wrappedUp(state);
    ASSERT_EQ(state.requests.size(), 7u);
    EXPECT_EQ(std::get<battle::AddItemObtained>(state.requests[5]).item, ItemId::ETHER);
    EXPECT_EQ(std::get<battle::AddItemObtained>(state.requests[6]).item, ItemId::POTION);
    EXPECT_FALSE(state.at(BattlerSlot::character(0)).itemInHand.has_value());
    EXPECT_FALSE(state.at(BattlerSlot::character(3)).itemInHand.has_value());
    EXPECT_TRUE(state.holdingItem.empty());
    // ... and the list is merged ($0A, :12084-12085): both are in the inventory.
    EXPECT_EQ(state.inventory.items[0].item, ItemId::ETHER);
    EXPECT_EQ(state.inventory.items[1].item, ItemId::POTION);
    EXPECT_EQ(state.itemsObtained.merged, 2);
}

TEST(WrapUp, ItemsStillWaitingInTheListReachTheInventory) {
    BattleState state;
    state.inventory.items[0] = itemOf(ItemId::POTION, 98);
    battle::obtainItem(state, ItemId::POTION, 3);
    state = wrappedUp(state);
    EXPECT_EQ(state.inventory.items[0].quantity, 99);
    EXPECT_EQ(state.itemsObtained.merged, 1);
}

TEST(WrapUp, TheMorphSupplyIsKeptAsTheMeterStands) {
    // SaveMorphCounter :1762-1771: the supply times the meter's high byte, over 256.
    BattleState state;
    state.party.morphSupply = 200;
    state.morphedBattler = BattlerSlot::character(1);
    state.morphCounter = 0x80FF;
    EXPECT_EQ(wrappedUp(state).party.morphSupply, 100);
    state.morphedBattler.reset();
    EXPECT_EQ(wrappedUp(state).party.morphSupply, 200);
}

TEST(WrapUp, EquipmentTheItemMenuChangedTakesEffect) {
    // UpdateCharProp :5595-5631: the record takes the hands' items.
    BattleState state = battleWithParty({CharacterPropId::TERRA});
    battle::Battler& terra = state.at(BattlerSlot::character(0));
    terra.record = 0;
    terra.recordIndex = battle::RecordIndex::ofRecord(*terra.record);
    terra.actor = CharacterPropId::TERRA;
    terra.present = true;
    state.equipmentChangeFlags[0] = 1;
    state.inventory.weaponHands[0] = itemOf(ItemId::MITHRILBLADE, 1);
    state = wrappedUp(state);
    EXPECT_EQ(state.party.characters[0].weapon, ItemId::MITHRILBLADE);
    EXPECT_EQ(state.equipmentChangeFlags[0], 0);
}

// Terra in the first slot and the other three empty, at z-level 2, as a battle's start leaves them.
BattleState terraWithThreeEmptySlots() {
    BattleState state = battleWithParty({CharacterPropId::TERRA});
    state.partyZLevel = 2;
    battle::placeParty(state, {});
    battle::loadParty(state, {}, {});
    battle::loadBattleInventory(state);
    return state;
}

// The record below the first as UpdateEquip reads it: the bytes `below` names and the weapon past the records.
game::CharacterRecord recordBelowTheFirst(const battle::RecordBelowTheFirst& below, ItemId weapon) {
    game::CharacterRecord record = battle::zeroedRecord();
    record.actor = static_cast<CharacterPropId>(below.actor);
    record.vigor = below.vigor;
    record.speed = below.speed;
    record.stamina = below.stamina;
    record.magicPower = below.magicPower;
    record.status.bytes[0] = below.status1;
    record.weapon = weapon;
    record.shield = below.shield;
    record.helmet = below.helmet;
    record.armor = below.armor;
    record.relic1 = below.relic1;
    record.relic2 = below.relic2;
    return record;
}

// The sums `below` gives a slot refreshed through it, for the actor it names.
battle::DerivedStats sumsThrough(const BattleState& state, const battle::RecordBelowTheFirst& below) {
    return battle::deriveEquipment(recordBelowTheFirst(below, state.pastTheRecords.weaponBelowTheFirst),
                                   state.characterProperties[below.actor]);
}

void expectRefreshedWith(const battle::Battler& slot, const battle::DerivedStats& sums) {
    EXPECT_EQ(slot.vigor, std::min(255, 2 * sums.vigor));
    EXPECT_EQ(slot.speed, sums.speed);
    EXPECT_EQ(slot.stamina, sums.stamina);
    EXPECT_EQ(slot.magicPower, sums.magicPower);
    EXPECT_EQ(slot.defense, sums.defense);
    EXPECT_EQ(slot.magicDefense, sums.magicDefense);
    EXPECT_EQ(slot.runFactor, sums.runFactor);
    EXPECT_EQ(slot.weaponHand.battlePower, sums.weaponHand.battlePower);
    EXPECT_EQ(slot.shieldHand.battlePower, sums.shieldHand.battlePower);
}

TEST(WrapUp, ASlotWithNoRecordIndexIsRefreshedThroughTheWrapUpsFrame) {
    // _c24903 ends with `jmp UpdateCharProp` (:12086), so the wrap-up's refresh reads the frame of the call that
    // reached it. After a win the first status byte of the record below the first is the low byte of WinBattle's
    // `jsr _c24903` return, $73 (:15296), whose Imp bit is set, so an empty slot is summed as an Imp (UpdateEquip
    // :2340 on: every item below the first is a weapon, which counts a power of 1 on an Imp, so the hands' battle
    // power is an Imp's), where a loop step's is $CE. Handed the byte the frame's work left at $15DB, the actor whose
    // properties the slot's battle power, defenses, evade, magic block and run factor come from is that byte.
    constexpr std::uint8_t kGaugeStepsReturnByte = 0x68;
    const battle::BattlerSlot empty = BattlerSlot::character(3);
    BattleState state = terraWithThreeEmptySlots();
    ASSERT_FALSE(state.at(empty).actor.has_value());
    state.equipmentChangeFlags[3] = battle::kEquipmentChangeFlagFilled;

    const battle::RecordBelowTheFirst afterAWin =
        battle::recordBelowTheFirstAtTheWrapUp(battle::WrapUpCaller::TheWin, std::nullopt, 2, GameVersion::US_1_1);
    const battle::DerivedStats winSums = sumsThrough(state, afterAWin);
    const battle::DerivedStats loopSums =
        sumsThrough(state, battle::recordBelowTheFirstAtALoopStep(std::nullopt, 2, GameVersion::US_1_1));
    ASSERT_NE(winSums.weaponHand.battlePower, loopSums.weaponHand.battlePower);
    const BattleState won = wrappedUp(state, battle::WrapUpCaller::TheWin);
    EXPECT_EQ(won.equipmentChangeFlags[3], 0);
    expectRefreshedWith(won.at(empty), winSums);

    state.actorLeftBelowTheRecords = kGaugeStepsReturnByte;
    battle::RecordBelowTheFirst handed = afterAWin;
    handed.actor = kGaugeStepsReturnByte;
    const battle::DerivedStats handedSums = sumsThrough(state, handed);
    ASSERT_NE(handedSums.defense, winSums.defense);
    expectRefreshedWith(wrappedUp(state, battle::WrapUpCaller::TheWin).at(empty), handedSums);
}

TEST(BattleEnd, EachOutcomeNamesItsWrapUpsCaller) {
    // CheckBattleEnd calls WinBattle (:11960) and LoseBattle (:11921), each of which calls the wrap-up; every other
    // ending with a wrap-up reaches it from BattleEnd_04 (:11984) or BattleEnd_06 (:12206).
    using battle::BattleEndReason;
    EXPECT_EQ(battle::wrapUpCallerOf(battle::BattleWon{}), battle::WrapUpCaller::TheWin);
    EXPECT_EQ(battle::wrapUpCallerOf(battle::BattleLost{}), battle::WrapUpCaller::TheLoss);
    EXPECT_EQ(battle::wrapUpCallerOf(battle::BattleLost{.message = battle::kMessageAnnihilated}),
              battle::WrapUpCaller::TheLoss);
    for (const BattleEndReason reason : {BattleEndReason::RanOutOfTime, BattleEndReason::EndNow,
                                         BattleEndReason::TimerExpired, BattleEndReason::EatenByZoneEater,
                                         BattleEndReason::FinalBattleNextStage}) {
        EXPECT_EQ(battle::wrapUpCallerOf(battle::BattleEnded{.reason = reason}), battle::WrapUpCaller::ASpecialEnding)
            << static_cast<int>(reason);
    }
}

// --- what each ending runs -----------------------------------------------------------------------

std::vector<std::string> shown(const BattleState& state) {
    std::vector<std::string> out;
    for (const battle::BattleRequest& request : state.requests) {
        if (const auto* close = std::get_if<battle::CloseBattleMenu>(&request)) {
            out.push_back("close " + std::to_string(close->character.position()));
        } else if (std::holds_alternative<battle::VictoryFanfare>(request)) {
            out.push_back("fanfare");
        } else if (const auto* obtained = std::get_if<battle::AddItemObtained>(&request)) {
            out.push_back("put away " + std::to_string(static_cast<int>(obtained->item)));
        } else if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
            for (const battle::BattleScriptCommand& command : script->commands) {
                if (const auto* wait = std::get_if<battle::Wait>(&command)) {
                    out.push_back("wait " + std::to_string(wait->frames));
                } else if (const auto* own = std::get_if<battle::BattleWait>(&command)) {
                    out.push_back("battle wait " + std::to_string(own->frames));
                } else if (std::holds_alternative<battle::StepBack>(command)) {
                    out.push_back("step back");
                } else if (const auto* event = std::get_if<battle::BattleEventPlays>(&command)) {
                    out.push_back("event " + std::to_string(event->event));
                } else if (const auto* message = std::get_if<battle::BattleMessage>(&command)) {
                    std::string text = "message " + std::to_string(message->message);
                    if (message->firstNumber) text += " first " + std::to_string(*message->firstNumber);
                    if (message->secondNumber) text += " second " + std::to_string(*message->secondNumber);
                    out.push_back(text);
                } else {
                    out.push_back("other script");
                }
            }
        } else {
            out.push_back("other");
        }
    }
    return out;
}

const std::vector<std::string> kWrapUpShown{"close 3", "close 2", "close 1", "close 0", "battle wait 32"};

std::vector<std::string> ended(battle::BattleOutcome outcome) {
    BattleState state;
    battle::NullExecutor executor;
    battle::playBattleEnd(state, executor, outcome);
    return shown(state);
}

TEST(BattleEnd, ALossRunsTheWrapUpThenItsMessage) {
    // LoseBattle :15588-15593 and ShowMsg :15602-15615: no message for $FF.
    std::vector<std::string> expected = kWrapUpShown;
    EXPECT_EQ(ended(battle::BattleLost{}), expected);
    expected.push_back("message 41");
    EXPECT_EQ(ended(battle::BattleLost{.message = battle::kMessageAnnihilated}), expected);
}

TEST(BattleEnd, TheSpecialEndingsRunTheWrapUpOrNot) {
    using battle::BattleEndReason;
    for (const BattleEndReason reason : {BattleEndReason::RanOutOfTime, BattleEndReason::EndNow,
                                         BattleEndReason::TimerExpired, BattleEndReason::EatenByZoneEater}) {
        EXPECT_EQ(ended(battle::BattleEnded{.reason = reason}), kWrapUpShown) << static_cast<int>(reason);
    }
    // BattleEnd_06 :12205-12206: the step back first.
    std::vector<std::string> stage{"step back"};
    stage.insert(stage.end(), kWrapUpShown.begin(), kWrapUpShown.end());
    EXPECT_EQ(ended(battle::BattleEnded{.reason = BattleEndReason::FinalBattleNextStage}), stage);
}

TEST(BattleEnd, ALeapAndTheRagesLearnedRunNoWrapUp) {
    // BattleEnd_02 :12023-12027 and BattleEnd_05 :12034-12036: the rages, and for a Leap Gau out of the
    // party; a hand stays full and the list unmerged.
    for (const battle::BattleEndReason reason : {battle::BattleEndReason::GauLeapt, battle::BattleEndReason::RagesLearned}) {
        BattleState state;
        state.at(BattlerSlot::character(1)).actor = CharacterPropId::GAU;
        state.at(BattlerSlot::character(0)).itemInHand = ItemId::POTION;
        state.at(BattlerSlot::monster(0)).monster = static_cast<MonsterId>(7);
        state.at(BattlerSlot::monster(1)).monster = static_cast<MonsterId>(300);
        battle::obtainItem(state, ItemId::ETHER, 1);
        battle::NullExecutor executor;
        battle::playBattleEnd(state, executor, battle::BattleEnded{.reason = reason});
        EXPECT_TRUE(state.requests.empty());
        EXPECT_EQ(state.at(BattlerSlot::character(0)).itemInHand, ItemId::POTION);
        EXPECT_EQ(state.itemsObtained.merged, 0);
        EXPECT_TRUE(state.party.ragesKnown.test(7));
        const bool leapt = reason == battle::BattleEndReason::GauLeapt;
        EXPECT_EQ(state.takenFromTheParty.has(BattlerSlot::character(1)), leapt);
        EXPECT_EQ(state.gauLeftParty, leapt);
    }
}

// --- the win ---------------------------------------------------------------------------------------

// A formation whose fanfare plays, or one whose fanfare is off.
FormationId formationWithFanfare(bool off) {
    for (int id = 0; id < 576; ++id) {
        if (getFormationAux(static_cast<FormationId>(id)).fanfareDisabled() == off) {
            return static_cast<FormationId>(id);
        }
    }
    ADD_FAILURE() << "no formation";
    return FormationId{};
}

// A won battle: the party's `actors` in slots 0 on, records 0 on, each alive and present; its monsters
// fallen in the slots given, giving `experience` and `gold` each; the RNG at `position`.
struct Win {
    BattleState state;

    explicit Win(std::initializer_list<CharacterPropId> actors) : state(battleWithParty(actors)) {
        int position = 0;
        for (CharacterPropId actor : actors) {
            const BattlerSlot slot = BattlerSlot::character(position);
            battle::Battler& member = state.at(slot);
            member.present = true;
            member.actor = actor;
            member.record = static_cast<std::size_t>(position);
            member.recordIndex = battle::RecordIndex::ofRecord(*member.record);
            state.alive.add(slot);
            ++position;
        }
        state.allyCount = position;
        state.formation = formationWithFanfare(false);
        state.startingFormation = FormationId{};
    }

    Win& monster(int position, MonsterId id, std::uint16_t experience, std::uint16_t gold) {
        battle::Battler& m = state.at(BattlerSlot::monster(position));
        m.present = true;
        m.monster = id;
        m.experience = experience;
        m.gold = gold;
        m.status.set(StatusId::DEAD);
        return *this;
    }

    std::vector<std::string> play() {
        battle::NullExecutor executor;
        battle::playBattleEnd(state, executor, battle::BattleWon{});
        return shown(state);
    }
};

// The messages a win showed, after its wrap-up.
std::vector<std::string> messages(const std::vector<std::string>& all) {
    std::vector<std::string> out;
    for (const std::string& line : all) {
        if (line.rfind("message", 0) == 0) out.push_back(line);
    }
    return out;
}

// An RNG position whose next draw is below 32, or not.
std::uint8_t drawingRare(bool rare) {
    for (int position = 0; position < 256; ++position) {
        if ((rngByte(static_cast<std::uint8_t>(position + 1)) < battle::kRareDropBelow) == rare) {
            return static_cast<std::uint8_t>(position);
        }
    }
    return 0;
}

// A monster with no drops at all.
MonsterId monsterWithNoDrops() {
    for (int id = 0; id < 384; ++id) {
        const MonsterItems& items = getMonsterItems(static_cast<MonsterId>(id));
        if (items.rareDrop == ItemId::EMPTY && items.commonDrop == ItemId::EMPTY) {
            return static_cast<MonsterId>(id);
        }
    }
    ADD_FAILURE() << "no monster without drops";
    return MonsterId{};
}

// A monster whose rare and common drops are two different items.
MonsterId monsterWithTwoDrops() {
    for (int id = 0; id < 384; ++id) {
        const MonsterItems& items = getMonsterItems(static_cast<MonsterId>(id));
        if (items.rareDrop != ItemId::EMPTY && items.commonDrop != ItemId::EMPTY && items.rareDrop != items.commonDrop) {
            return static_cast<MonsterId>(id);
        }
    }
    ADD_FAILURE() << "no monster with two drops";
    return MonsterId{};
}

TEST(Win, ItStepsBackCelebratesAndWrapsUpBeforeAnythingElse) {
    // WinBattle :15285-15296; BtlGfx_08 G:243-274: the menus' closing frame (_c10105 G:229-237), then
    // the fanfare and the event.
    Win win({CharacterPropId::LOCKE});
    std::vector<std::string> all = win.play();
    const std::vector<std::string> opening{"step back", "close 0", "close 1", "close 2", "close 3",
                                           "wait 1",    "fanfare", "event 1", "close 3", "close 2",
                                           "close 1",   "close 0", "battle wait 32"};
    ASSERT_GE(all.size(), opening.size());
    EXPECT_EQ(std::vector<std::string>(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(opening.size())), opening);
}

// Under spell order 6 a known Cure 2 (46) is written over the field's flags as the spell lists are built
// (InitSpellList :14119-14120): 46 has the field's music bit, so the win plays no fanfare (btlgfx_main.asm:259-261).
TEST(Win, ACure2OverTheFieldsFlagsUnderOrderSixPlaysNoFanfare) {
    Win cured({CharacterPropId::LOCKE});
    const std::vector<std::string> plain = Win({CharacterPropId::LOCKE}).play();
    cured.state.config.magicOrder = 6;
    cured.state.magicOrderRun = kCartridgesMagicOrderRun;
    cured.state.party.spells[static_cast<std::size_t>(CharacterPropId::LOCKE)]
        .progress[static_cast<std::size_t>(AttackId::CURE_2)] = game::SpellProgress::kSpellLearned;
    battle::buildSpellLists(cured.state, {});
    ASSERT_TRUE(cured.state.fieldFlags.keepFieldMusic());
    const std::vector<std::string> played = cured.play();
    EXPECT_NE(std::find(plain.begin(), plain.end(), "fanfare"), plain.end());
    EXPECT_EQ(std::find(played.begin(), played.end(), "fanfare"), played.end());
}

TEST(Win, NoFanfareWhenTheFieldsMusicPlaysOnAndNoEventWhenItIsOff) {
    Win music({CharacterPropId::LOCKE});
    music.state.fieldFlags = battle::FieldBattleFlags::of(false, false, /*keepFieldMusic=*/true);
    const std::vector<std::string> withMusic = music.play();
    EXPECT_EQ(withMusic[6], "event 1");
    for (const bool off : {true, false}) {
        Win quiet({CharacterPropId::LOCKE});
        if (off) {
            quiet.state.formation = formationWithFanfare(true);
        } else {
            quiet.state.noVictoryFanfare = true;  // Shadow has just left
        }
        // The menus' closing frame passes with the fanfare off too (BtlGfx_08 G:246, G:248-250).
        const std::vector<std::string> all = quiet.play();
        EXPECT_EQ(all[5], "wait 1") << off;
        EXPECT_EQ(all[6], "close 3") << off;
    }
}

TEST(Win, TheColosseumGivesThePrizeAndNothingElse) {
    // :15297-15310.
    Win win({CharacterPropId::LOCKE});
    win.monster(0, monsterWithTwoDrops(), 500, 500);
    win.state.colosseum = true;
    win.state.colosseumPrize = ItemId::ELIXIR;
    const std::vector<std::string> all = win.play();
    EXPECT_EQ(messages(all), (std::vector<std::string>{"message 32 first " + std::to_string(static_cast<int>(ItemId::ELIXIR))}));
    EXPECT_EQ(win.state.party.characters[0].experience, game::startingRecord(CharacterPropId::LOCKE).experience);
    EXPECT_EQ(win.state.inventory.items[0].item, ItemId::ELIXIR);
}

TEST(Win, TheExperienceAndGoldAreSharedToldAndAdded) {
    // :15326-15363, :15531-15563: 301 experience between two allies is 150 each; the gold is told of
    // and added to the gil.
    Win win({CharacterPropId::LOCKE, CharacterPropId::EDGAR});
    win.monster(0, monsterWithNoDrops(), 200, 30).monster(3, monsterWithNoDrops(), 101, 12);
    win.state.party.gil = 1000;
    const std::vector<std::string> said = messages(win.play());
    ASSERT_FALSE(said.empty());
    EXPECT_EQ(said.front(), "message 39 first 150");
    EXPECT_EQ(said.back(), "message 38 second 42");
    EXPECT_EQ(win.state.party.gil, 1042u);
    EXPECT_EQ(win.state.party.characters[1].experience, game::startingRecord(CharacterPropId::EDGAR).experience + 150);
}

TEST(Win, TheFirstCatHoodDoublesTheGoldAndASecondDoesNothing) {
    Win win({CharacterPropId::LOCKE, CharacterPropId::EDGAR});
    win.monster(0, monsterWithNoDrops(), 0, 100);
    win.state.at(BattlerSlot::character(0)).relicEffects5.bits = static_cast<std::uint8_t>(RelicEffect5::DOUBLE_GP);
    win.state.at(BattlerSlot::character(1)).relicEffects5.bits = static_cast<std::uint8_t>(RelicEffect5::DOUBLE_GP);
    EXPECT_EQ(messages(win.play()).back(), "message 38 second 200");
}

TEST(Win, AnExpEggAddsTheShareTwice) {
    Win win({CharacterPropId::LOCKE});
    win.monster(0, monsterWithNoDrops(), 7, 0);
    win.state.at(BattlerSlot::character(0)).relicEffects5.bits = static_cast<std::uint8_t>(RelicEffect5::DOUBLE_EXPERIENCE);
    win.play();
    EXPECT_EQ(win.state.party.characters[0].experience, game::startingRecord(CharacterPropId::LOCKE).experience + 14);
}

TEST(Win, ThreeLevelsAreToldOfOnceAndGogoLearnsNothing) {
    // CheckLevelUp :15744-15747: one message per member; :15395-15397 and :15431-15433: Gogo learns
    // no spells.
    Win win({CharacterPropId::GOGO});
    game::CharacterRecord& gogo = win.state.party.characters[0];
    gogo.level = 10;
    std::uint32_t needed = 0;
    for (int level = 2; level <= 13; ++level) needed += levelUpExp(static_cast<std::uint8_t>(level));
    gogo.experience = needed * 8 - 5;
    win.monster(0, monsterWithNoDrops(), 5, 0);
    const std::vector<std::string> said = messages(win.play());
    EXPECT_EQ(gogo.level, 13);  // 10 to 13: three levels
    EXPECT_EQ(std::count(said.begin(), said.end(), "message 46 second 0"), 1);
}

TEST(Win, TheLoresAreToldOfLastFirst) {
    Win win({CharacterPropId::STRAGO});
    win.state.loresLearned.set(0);
    win.state.loresLearned.set(5);
    const std::vector<std::string> said = messages(win.play());
    const auto lore = [](int n) { return "message 45 first " + std::to_string(static_cast<int>(AttackId::CONDEMNED) + n); };
    EXPECT_EQ(said, (std::vector<std::string>{lore(5), lore(0)}));
    EXPECT_TRUE(win.state.party.loresKnown.test(5));
}

TEST(Win, MogLearnsTheDanceFallen) {
    Win win({CharacterPropId::LOCKE, CharacterPropId::MOG});
    win.state.alive.remove(BattlerSlot::character(1));
    win.state.allyCount = 1;
    const std::vector<std::string> said = messages(win.play());
    EXPECT_EQ(said, (std::vector<std::string>{"message 64"}));
}

TEST(Win, DropsComeByOneDrawPerFallenMonsterHighestSlotFirst) {
    // :15474-15530: below 32 the rare drop; places gather the same item; the highest slot's shows
    // first.
    const MonsterId two = monsterWithTwoDrops();
    const MonsterItems& items = getMonsterItems(two);
    for (const bool rare : {true, false}) {
        Win win({CharacterPropId::LOCKE});
        win.monster(1, two, 0, 0);
        win.state.rng = battle::BattleRng(drawingRare(rare));
        const std::uint8_t before = win.state.rng.position();
        const std::vector<std::string> said = messages(win.play());
        const ItemId dropped = rare ? items.rareDrop : items.commonDrop;
        EXPECT_EQ(said, (std::vector<std::string>{"message 32 first " + std::to_string(static_cast<int>(dropped))}));
        EXPECT_EQ(win.state.rng.position(), static_cast<std::uint8_t>(before + 1));
    }
    // Two monsters dropping the same item: one message, two of it.
    Win same({CharacterPropId::LOCKE});
    same.monster(0, two, 0, 0).monster(4, two, 0, 0);
    same.state.rng = battle::BattleRng(drawingRare(false));
    const std::uint8_t start = same.state.rng.position();
    if (rngByte(static_cast<std::uint8_t>(start + 2)) >= battle::kRareDropBelow) {
        const std::vector<std::string> said = messages(same.play());
        EXPECT_EQ(said, (std::vector<std::string>{"message 33 first " + std::to_string(static_cast<int>(items.commonDrop)) +
                                                  " second 2"}));
    }
}

// :15482-15497: the drop takes every fallen slot, its item read through the slot's index word. A slot a formation
// change emptied keeps its Wound and holds no monster (Cmd_20 :13219-13228), its word $FFFF, so its drop is read 64 KB
// past the table: the run's second-to-last byte for a common drop, its last for a rare one.
TEST(Win, AFallenSlotWithNoMonsterDropsTheByteReadPastTheTable) {
    static const std::array<std::uint8_t, kMonsterItemsRunBytes> pastTheTable = [] {
        std::array<std::uint8_t, kMonsterItemsRunBytes> bytes{};
        bytes.fill(static_cast<std::uint8_t>(ItemId::EMPTY));
        bytes[0xFFFE] = static_cast<std::uint8_t>(ItemId::THUNDERBLADE);
        bytes[0xFFFF] = static_cast<std::uint8_t>(ItemId::JEWEL_RING);
        return bytes;
    }();
    const auto emptied = [](Win& win) {
        win.monster(2, monsterWithNoDrops(), 0, 0);
        battle::Battler& slot = win.state.at(BattlerSlot::monster(2));
        slot.present = false;
        slot.monster.reset();
    };
    for (const bool rare : {false, true}) {
        Win win({CharacterPropId::LOCKE});
        emptied(win);
        win.state.monsterItemsRun = MonsterItemsRun{pastTheTable};
        win.state.rng = battle::BattleRng(drawingRare(rare));
        const ItemId dropped = rare ? ItemId::JEWEL_RING : ItemId::THUNDERBLADE;
        EXPECT_EQ(messages(win.play()),
                  (std::vector<std::string>{"message 32 first " + std::to_string(static_cast<int>(dropped))}))
            << rare;
    }
    // Over the compiled run the bytes past the table are nothing.
    Win compiled({CharacterPropId::LOCKE});
    emptied(compiled);
    EXPECT_TRUE(messages(compiled.play()).empty());
}

TEST(Win, NoGoldEndsTheWinUntoldAndTheGilIsHeldToItsCap) {
    Win none({CharacterPropId::LOCKE});
    none.monster(0, monsterWithNoDrops(), 0, 0);
    for (const std::string& line : messages(none.play())) {
        EXPECT_NE(line.rfind("message 38", 0), 0u) << line;
    }
    Win rich({CharacterPropId::LOCKE});
    rich.monster(0, monsterWithNoDrops(), 0, 60'000);
    rich.state.party.gil = 9'990'000;
    rich.play();
    EXPECT_EQ(rich.state.party.gil, 9'999'999u);
}

TEST(Win, MagicPointsAreToldOfWhenTerraHoldsMagicite) {
    // :15377-15388, :15408-15417.
    Win win({CharacterPropId::TERRA});
    win.state.startingFormation = FormationId{};
    for (int battle = 0; battle < 512; ++battle) {
        if (magicPointsForBattle(static_cast<std::uint16_t>(battle)) != 0) {
            win.state.startingFormation = static_cast<FormationId>(battle);
            break;
        }
    }
    const std::uint8_t points = magicPointsForBattle(static_cast<std::uint16_t>(win.state.startingFormation));
    win.state.switches.set(game::kMagicPointsEarnedSwitch);
    const std::vector<std::string> said = messages(win.play());
    EXPECT_NE(std::find(said.begin(), said.end(), "message 53 first " + std::to_string(points)), said.end());
}

// --- the write-back ---------------------------------------------------------------------------------

TEST(WriteBack, ATakenPartyMembersWholePartyByteIsCleared) {
    // RemoveChar :11879-11885: `stz $1850,x`.
    BattleState state = battleWithParty({CharacterPropId::LOCKE, CharacterPropId::EDGAR});
    state.party.membership[1].backRow = true;
    state.party.membership[1].enabled = true;
    state.party.membership[1].visible = true;
    battle::Battler& edgar = state.at(BattlerSlot::character(1));
    edgar.actor = CharacterPropId::EDGAR;
    edgar.record = 1;
    edgar.recordIndex = battle::RecordIndex::ofRecord(*edgar.record);
    state.takenFromTheParty.add(BattlerSlot::character(1));
    state.outcome = battle::BattleWon{};
    const battle::BattleResult result = battle::writeBack(state);
    EXPECT_EQ(result.party.membership[1].party, 0);
    EXPECT_EQ(result.party.membership[1].slot, 0);
    EXPECT_FALSE(result.party.membership[1].backRow);
    EXPECT_FALSE(result.party.membership[1].enabled);
    EXPECT_FALSE(result.party.membership[1].visible);
}

// --- a member no record holds ----------------------------------------------------------------------------

// Member `position` of `state` seated with no record, keeping `index`: its record's place holds no one.
void seatWithNoRecord(BattleState& state, int position, battle::RecordIndex index) {
    battle::Battler& member = state.at(BattlerSlot::character(position));
    if (member.record) {
        state.party.characters[*member.record].actor = static_cast<CharacterPropId>(0xFF);
    }
    member.record.reset();
    member.recordIndex = index;
}

TEST(Win, AMemberNoRecordHoldsGainsExperienceAndLevelsInTheRecordPastTheRecords) {
    // AddExp :15389-15394 and the level check :15418-15424 on go through the record offset, the fill's $FFFF
    // for a member no record holds: the record past the records.
    Win win({CharacterPropId::LOCKE, CharacterPropId::CYAN});
    seatWithNoRecord(win.state, 1, battle::RecordIndex::ofSetupGraphics(CharacterGfxId::CYAN));
    game::CharacterRecord& past = win.state.pastTheRecords.recordForNoRecord;
    past.level = 10;
    std::uint32_t needed = 0;
    for (int level = 2; level <= 11; ++level) needed += levelUpExp(static_cast<std::uint8_t>(level));
    past.experience = needed * 8 - 1;
    const std::uint32_t lockeBefore = win.state.party.characters[0].experience;
    const std::uint32_t recordOneBefore = win.state.party.characters[1].experience;
    win.monster(0, monsterWithNoDrops(), 301, 0);
    win.play();
    EXPECT_EQ(past.experience, needed * 8 - 1 + 150);
    EXPECT_EQ(past.level, 11);
    EXPECT_EQ(win.state.party.characters[0].experience, lockeBefore + 150);
    EXPECT_EQ(win.state.party.characters[1].experience, recordOneBefore);
}

// How many times `state`'s requests tell "gained a level".
int levelMessagesTold(const BattleState& state) {
    int told = 0;
    for (const auto& request : state.requests) {
        if (const auto* script = std::get_if<battle::RunBattleScript>(&request)) {
            for (const auto& command : script->commands) {
                const auto* message = std::get_if<battle::BattleMessage>(&command);
                if (message != nullptr && message->message == battle::kMessageGainedALevel) ++told;
            }
        }
    }
    return told;
}

// CheckLevelUp at a level of 0 (battle_main.asm:15717-15735) sums every word of the run from two bytes before
// the steps. Over the compiled run that is 8 × the 98 steps, 2,637,112 — level 98's need too, so a record that
// reaches it climbs on to 99, the message told once (:15744-15747).
TEST(Win, TheRecordPastTheRecordsAtLevelZeroNeedsEveryWordOfTheRun) {
    Win win({CharacterPropId::LOCKE});
    game::CharacterRecord& past = win.state.pastTheRecords.recordForNoRecord;
    past.level = 0;
    past.experience = 2'637'111;
    battle::AbilityMessagesShown shown;
    EXPECT_TRUE(battle::reachEarnedLevels(win.state, past, 1, true, shown));
    EXPECT_EQ(past.level, 0);
    EXPECT_EQ(levelMessagesTold(win.state), 0);

    past.experience = 2'637'112;
    EXPECT_FALSE(battle::reachEarnedLevels(win.state, past, 1, true, shown));
    EXPECT_EQ(past.level, kMaxLevel);
    EXPECT_EQ(levelMessagesTold(win.state), 1);
}

// A level reached through an esper whose bonus byte is past the seventeen jumps through the bonus table past its end
// (DoLevelUp :15784-15786): the jump is recorded and nothing is leveled.
TEST(Win, ReachingALevelThroughABonusPastTheTableRecordsTheJumpAndLevelsNothing) {
    Win win({CharacterPropId::LOCKE});
    constexpr std::uint8_t kEsperPastTheEspers = 40;
    constexpr std::uint8_t kBonusPastTheTable = 0x11;
    EsperPropertiesByNumber espers{};
    std::copy(win.state.esperProperties.begin(), win.state.esperProperties.end(), espers.begin());
    espers[kEsperPastTheEspers].bonus = static_cast<EsperBonus>(kBonusPastTheTable);
    win.state.esperProperties = espers;
    game::CharacterRecord& past = win.state.pastTheRecords.recordForNoRecord;
    past.level = 10;
    past.experience = 9'000'000;
    past.esper = EquippedEsper::fromByte(kEsperPastTheEspers);
    const game::CharacterRecord before = past;
    battle::AbilityMessagesShown shown;
    battle::reachEarnedLevels(win.state, past, 1, true, shown);
    ASSERT_TRUE(win.state.handedToTheCartridge);
    EXPECT_EQ(*win.state.handedToTheCartridge,
              (battle::JumpPastATable{.where = battle::PastATable::LevelUpBonus, .index = kBonusPastTheTable}));
    EXPECT_EQ(past.level, before.level);
    EXPECT_EQ(past.maxHp, before.maxHp);
    EXPECT_EQ(past.maxMp, before.maxMp);
}

TEST(WriteBack, AMemberNoRecordHoldsHandsItsStatusHpAndMpBackToTheRecordPastTheRecords) {
    // UpdateSRAM :12107-12119 writes through the record offset.
    BattleState state = battleWithParty({CharacterPropId::LOCKE});
    battle::Battler& kefka = state.at(BattlerSlot::character(1));
    kefka.actor = CharacterPropId::KEFKA_1;
    kefka.recordIndex = battle::RecordIndex::ofSetupGraphics(CharacterGfxId::KEFKA);
    kefka.hp = 777;
    kefka.mp = 55;
    kefka.maxMp = 60;
    kefka.status = StatusSet::of(StatusId::POISON, StatusId::FLOAT);
    state.outcome = battle::BattleWon{};
    const battle::BattleResult result = battle::writeBack(state);
    EXPECT_EQ(result.pastTheRecords.recordForNoRecord.hp, 777);
    EXPECT_EQ(result.pastTheRecords.recordForNoRecord.mp, 55);
    EXPECT_EQ(result.pastTheRecords.recordForNoRecord.status, StatusSet::of(StatusId::POISON, StatusId::FLOAT));
}

TEST(WriteBack, TheBytesPastTheRecordsAreHandedBackWhole) {
    // The battle writes $7F:1630-$7F:1633 nowhere: what the start holds there is what it hands back.
    BattleState state = battleWithParty({CharacterPropId::LOCKE});
    state.pastTheRecords.weaponBelowTheFirst = ItemId::MITHRILKNIFE;
    state.pastTheRecords.upperPlanesOfTheEquipmentRows = {0x12, 0x34, 0x56, 0x78};
    state.outcome = battle::BattleWon{};
    const battle::BattleResult result = battle::writeBack(state);
    EXPECT_EQ(result.pastTheRecords, state.pastTheRecords);
    EXPECT_EQ(result.pastTheRecords.upperPlanesOfTheEquipmentRows,
              (std::array<std::uint8_t, battle::kUpperPlaneBytesOfTheEquipmentRows>{0x12, 0x34, 0x56, 0x78}));
}

TEST(WriteBack, AMemberNoRecordHoldsIsRemovedThroughTheirRecordIndex) {
    // UpdateSRAM :12094-12106 removes a possessor through RemoveChar, which clears the byte the record index
    // reaches; the battle's list is copied over the inventory after it (:12123-12134).
    BattleState state = battleWithParty({CharacterPropId::LOCKE});
    state.party.playTimeAtLastSave.seconds = 42;
    state.party.steps = 0x010203;
    state.party.membership[2] = {.party = 1, .slot = 2, .enabled = true, .visible = true};
    state.inventory.items[230] = itemOf(ItemId::ETHER, 4);
    battle::Battler& seat = state.at(BattlerSlot::character(1));
    seat.actor = CharacterPropId::KEFKA_1;
    state.takenFromTheParty.add(BattlerSlot::character(1));
    state.outcome = battle::BattleWon{};

    seat.recordIndex = battle::RecordIndex::ofSetupGraphics(CharacterGfxId::KEFKA);
    EXPECT_EQ(battle::writeBack(state).party.playTimeAtLastSave.seconds, 0);
    seat.recordIndex = battle::RecordIndex::ofSetupGraphics(CharacterGfxId::GESTAHL);
    EXPECT_EQ(battle::writeBack(state).party.steps, 0x010200u);
    seat.recordIndex = battle::RecordIndex::ofSetupGraphics(CharacterGfxId::CYAN);
    EXPECT_EQ(battle::writeBack(state).party.membership[2], game::PartyMembership{});
    seat.recordIndex = battle::RecordIndex::none();
    const battle::BattleResult none = battle::writeBack(state);
    EXPECT_EQ(none.party.inventory[230].item, ItemId::ETHER);  // the list overwrites the cleared item id
    EXPECT_EQ(none.party.inventory[230].quantity, 4);
}

TEST(WriteBack, AWagerHeldInTwoSlotsIsTakenFromTheLastUntilItRunsOut) {
    // UpdateSRAM :12135-12150: last slot first; the slot that runs out is emptied with `lda #$ff`, and
    // the search goes on for empty slots, so slot 2's Elixirs are kept.
    BattleState state;
    state.colosseum = true;
    state.colosseumWager = ItemId::ELIXIR;
    state.inventory.items[2] = itemOf(ItemId::ELIXIR, 5);
    state.inventory.items[9] = itemOf(ItemId::ELIXIR, 1);
    state.inventory.items[4] = itemOf(ItemId::POTION, 3);
    state.outcome = battle::BattleWon{};
    const battle::BattleResult result = battle::writeBack(state);
    EXPECT_EQ(result.party.inventory[9].item, ItemId::EMPTY);
    EXPECT_EQ(result.party.inventory[2].quantity, 5);
    EXPECT_EQ(result.party.inventory[4].quantity, 3);
    // One slot, more than one: one is taken.
    state.inventory.items[9] = BattleItem{};
    EXPECT_EQ(battle::writeBack(state).party.inventory[2].quantity, 4);
}

}  // namespace
}  // namespace ostinato::test
