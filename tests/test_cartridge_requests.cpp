// What a graphics call of the cartridge's battle program asks of the port's presentation
// (cartridge/read/requests.h): one case per command, the celebration three ways.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <variant>
#include <vector>

#include "battle/battle_end.h"
#include "battle/battle_requests.h"
#include "battle/battle_script.h"
#include "ostinato/attack_id.h"
#include "ostinato/item_id.h"

#include "cartridge/calls.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/graphics_commands.h"
#include "cartridge/read/requests.h"
#include "cartridge/read/script.h"

namespace ostinato::test {
namespace {

using cartridge::GraphicsCall;
using cartridge::requestsOf;
using cartridge::ScriptCommandRead;

std::vector<battle::BattleRequest> requestsOfCommand(std::uint8_t command, std::uint8_t slot = 0) {
    return requestsOf(GraphicsCall{.command = command, .slot = slot}, {});
}

// The one request a call asks for, as `Request`.
template <typename Request>
Request onlyRequest(const std::vector<battle::BattleRequest>& requests) {
    EXPECT_EQ(requests.size(), 1u);
    return std::get<Request>(requests.at(0));
}

int closedMenu(const battle::BattleRequest& request) {
    return std::get<battle::CloseBattleMenu>(request).character.position();
}

int waitFrames(const battle::BattleRequest& request) {
    const auto& script = std::get<battle::RunBattleScript>(request);
    EXPECT_EQ(script.commands.size(), 1u);
    return std::get<battle::Wait>(script.commands.at(0)).frames;
}

std::uint8_t eventPlayed(const battle::BattleRequest& request) {
    const auto& script = std::get<battle::RunBattleScript>(request);
    EXPECT_EQ(script.commands.size(), 1u);
    return std::get<battle::BattleEventPlays>(script.commands.at(0)).event;
}

TEST(CartridgeRequests, TheOpeningOpensTheScene) {
    onlyRequest<battle::OpenBattleScene>(requestsOfCommand(cartridge::graphics::kOpenBattleScene));
}

TEST(CartridgeRequests, AFrameWaitAsksForNothing) {
    EXPECT_TRUE(requestsOfCommand(cartridge::graphics::kOneFrame).empty());
}

TEST(CartridgeRequests, AMenuOpensForTheSlotsPartyMember) {
    const auto open = onlyRequest<battle::OpenBattleMenu>(requestsOfCommand(cartridge::graphics::kOpenMenu, 2));
    EXPECT_EQ(open.character.position(), 2);
    EXPECT_FALSE(open.controllingMonster);
}

TEST(CartridgeRequests, AMenuWithTheControllingBitOpensTheMonstersMenu) {
    const auto open = onlyRequest<battle::OpenBattleMenu>(requestsOfCommand(
        cartridge::graphics::kOpenMenu, 1 | cartridge::graphics::kControllingMonsterBit));
    EXPECT_EQ(open.character.position(), 1);
    EXPECT_TRUE(open.controllingMonster);
}

TEST(CartridgeRequests, AMenuClosesForTheSlotsPartyMember) {
    EXPECT_EQ(onlyRequest<battle::CloseBattleMenu>(requestsOfCommand(cartridge::graphics::kCloseMenu, 3))
                  .character.position(),
              3);
}

TEST(CartridgeRequests, AScriptPlaysTheCommandsRead) {
    const std::vector<ScriptCommandRead> script{
        ScriptCommandRead{.bytes = {0x02, 0x10, 0x00, 0x00}, .command = battle::BattleMessage{.message = 0x10}},
        ScriptCommandRead{.bytes = {0x00, 0x00, 0x00, 0x00}},
        ScriptCommandRead{.bytes = {0x0F, 0x1B, 0x00, 0x00}, .command = battle::BattleEventPlays{.event = 0x1B}}};
    const auto played = onlyRequest<battle::RunBattleScript>(
        requestsOf(GraphicsCall{.command = cartridge::graphics::kPlayBattleScript}, script));
    ASSERT_EQ(played.commands.size(), 2u);
    EXPECT_EQ(std::get<battle::BattleMessage>(played.commands[0]).message, 0x10);
    EXPECT_EQ(std::get<battle::BattleEventPlays>(played.commands[1]).event, 0x1B);
}

// A script's commands whose handlers return at once, and the params step, show nothing on the console and are left
// out of the script played.
TEST(CartridgeRequests, AScriptLeavesOutTheCommandsThatShowNothing) {
    std::vector<ScriptCommandRead> script;
    for (const std::uint8_t command : {0x00, 0x04, 0x05, 0x07, 0x08, 0x80}) {
        script.push_back(ScriptCommandRead{.bytes = {command, 0x00, 0x00, 0x00}});
    }
    script.push_back(
        ScriptCommandRead{.bytes = {0x02, 0x10, 0x00, 0x00}, .command = battle::BattleMessage{.message = 0x10}});
    const auto played = onlyRequest<battle::RunBattleScript>(
        requestsOf(GraphicsCall{.command = cartridge::graphics::kPlayBattleScript}, script));
    ASSERT_EQ(played.commands.size(), 1u);
    EXPECT_EQ(std::get<battle::BattleMessage>(played.commands[0]).message, 0x10);
}

// A script command the console shows and the port's script has no kind for throws: an attack's message text, a name
// of a kind the port has none for (3, and 6 on), and a slot past the script table's 27 rows, with or without bit 7.
TEST(CartridgeRequests, AScriptCommandThePortCannotShowThrows) {
    for (const ScriptCommandRead& read : {ScriptCommandRead{.bytes = {0x0A, 0x05, 0x00, 0x00}},
                                          ScriptCommandRead{.bytes = {0x01, 0x03, 0x20, 0x00}},
                                          ScriptCommandRead{.bytes = {0x01, 0x06, 0x20, 0x00}},
                                          ScriptCommandRead{.bytes = {0x1B, 0x00, 0x00, 0x00}},
                                          ScriptCommandRead{.bytes = {0x9B, 0x00, 0x00, 0x00}}}) {
        const std::vector<ScriptCommandRead> script{read};
        EXPECT_THROW(static_cast<void>(requestsOf(GraphicsCall{.command = cartridge::graphics::kPlayBattleScript}, script)),
                     std::logic_error)
            << static_cast<int>(read.bytes[0]);
    }
}

// The script table's last five rows run the pose reset's handler and read as the pose reset of the party member in
// byte 1.
TEST(CartridgeScript, TheTablesLastFiveRowsReadAsThePoseReset) {
    const std::vector<std::uint8_t> queue{0x16, 0x01, 0x00, 0x00, 0x1A, 0x02, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00};
    const std::vector<ScriptCommandRead> script = cartridge::readScript(cartridge::ScriptBytes{.queue = queue});
    ASSERT_EQ(script.size(), 2u);
    for (std::size_t i = 0; i < script.size(); ++i) {
        ASSERT_TRUE(script[i].command) << i;
        EXPECT_EQ(std::get<battle::PoseReset>(*script[i].command).battler.index(), static_cast<int>(i + 1));
    }
}

// A script byte runs the slot its low seven bits name: $81 shows the name $01 shows, and $8E and $96 run the pose
// reset, read through readScript() and played through requestsOf().
TEST(CartridgeScript, AScriptByteWithBitSevenRunsItsSlot) {
    const std::vector<std::uint8_t> queue{0x81, 0x00, 0x05, 0x00, 0x8E, 0x01, 0x00, 0x00,
                                          0x96, 0x02, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00};
    const std::vector<ScriptCommandRead> script = cartridge::readScript(cartridge::ScriptBytes{.queue = queue});
    ASSERT_EQ(script.size(), 3u);
    EXPECT_EQ(script[0].bytes[0], 0x81);
    ASSERT_TRUE(script[0].command);
    EXPECT_EQ(std::get<battle::AttackNameShown>(*script[0].command).attack, static_cast<AttackId>(5));
    ASSERT_TRUE(script[1].command);
    EXPECT_EQ(std::get<battle::PoseReset>(*script[1].command).battler.index(), 1);
    ASSERT_TRUE(script[2].command);
    EXPECT_EQ(std::get<battle::PoseReset>(*script[2].command).battler.index(), 2);
    const auto played = onlyRequest<battle::RunBattleScript>(
        requestsOf(GraphicsCall{.command = cartridge::graphics::kPlayBattleScript}, script));
    ASSERT_EQ(played.commands.size(), 3u);
    EXPECT_EQ(std::get<battle::AttackNameShown>(played.commands[0]).attack, static_cast<AttackId>(5));
    EXPECT_EQ(std::get<battle::PoseReset>(played.commands[2]).battler.index(), 2);
}

// A call's command byte runs the slot its low seven bits name: $84 plays the script, $80 opens the scene, and $8E,
// slot $0E, lies past the table as $0E does.
TEST(CartridgeRequests, ACallWithBitSevenRunsItsSlot) {
    const std::vector<ScriptCommandRead> script{
        ScriptCommandRead{.bytes = {0x02, 0x10, 0x00, 0x00}, .command = battle::BattleMessage{.message = 0x10}}};
    const auto played = onlyRequest<battle::RunBattleScript>(requestsOf(GraphicsCall{.command = 0x84}, script));
    ASSERT_EQ(played.commands.size(), 1u);
    EXPECT_EQ(std::get<battle::BattleMessage>(played.commands[0]).message, 0x10);
    EXPECT_NO_THROW(onlyRequest<battle::OpenBattleScene>(requestsOfCommand(0x80)));
    EXPECT_THROW((void)requestsOfCommand(0x8E), std::logic_error);
}

TEST(CartridgeRequests, AnItemObtainedCarriesTheItemOfTheCallsRecord) {
    const GraphicsCall call{.command = cartridge::graphics::kAddItemObtained,
                            .item = {static_cast<std::uint8_t>(ItemId::FIRE_ROD), 0x20, 0x41, 0x01, 0xF0}};
    EXPECT_EQ(onlyRequest<battle::AddItemObtained>(requestsOf(call, {})).item, ItemId::FIRE_ROD);
}

TEST(CartridgeRequests, TheMonsterNamesAreRefreshed) {
    onlyRequest<battle::RefreshMonsterNames>(requestsOfCommand(cartridge::graphics::kRefreshMonsterNames));
}

TEST(CartridgeRequests, CommandSevenAsksForNothing) {
    EXPECT_TRUE(requestsOfCommand(cartridge::graphics::kDoesNothing).empty());
}

TEST(CartridgeRequests, ACelebrationWithTheFanfareOffClosesTheMenusAndWaitsAlone) {
    const auto requests = requestsOf(
        GraphicsCall{.command = cartridge::graphics::kVictory, .formationFlags = cartridge::cells::kFanfareOffBit}, {});
    ASSERT_EQ(requests.size(), 5u);
    for (int position = 0; position < 4; ++position) {
        EXPECT_EQ(closedMenu(requests[static_cast<std::size_t>(position)]), position);
    }
    EXPECT_EQ(waitFrames(requests[4]), battle::kCelebrationMenuCloseFrames);
}

TEST(CartridgeRequests, ACelebrationWithTheFieldsMusicPlayingOnHasNoFanfareButTheEvent) {
    const auto requests = requestsOf(
        GraphicsCall{.command = cartridge::graphics::kVictory, .fieldFlags = cartridge::cells::kFieldMusicPlaysOnBit},
        {});
    ASSERT_EQ(requests.size(), 6u);
    for (int position = 0; position < 4; ++position) {
        EXPECT_EQ(closedMenu(requests[static_cast<std::size_t>(position)]), position);
    }
    EXPECT_EQ(waitFrames(requests[4]), battle::kCelebrationMenuCloseFrames);
    EXPECT_EQ(eventPlayed(requests[5]), battle::kVictoryEvent);
}

TEST(CartridgeRequests, ACelebrationPlaysTheFanfareThenTheEvent) {
    const auto requests = requestsOf(GraphicsCall{.command = cartridge::graphics::kVictory}, {});
    ASSERT_EQ(requests.size(), 7u);
    for (int position = 0; position < 4; ++position) {
        EXPECT_EQ(closedMenu(requests[static_cast<std::size_t>(position)]), position);
    }
    EXPECT_EQ(waitFrames(requests[4]), battle::kCelebrationMenuCloseFrames);
    EXPECT_TRUE(std::holds_alternative<battle::VictoryFanfare>(requests[5]));
    EXPECT_EQ(eventPlayed(requests[6]), battle::kVictoryEvent);
}

TEST(CartridgeRequests, TheSceneCloses) {
    onlyRequest<battle::CloseBattleScene>(requestsOfCommand(cartridge::graphics::kCloseBattle));
}

TEST(CartridgeRequests, MergingTheItemsObtainedAsksForNothing) {
    EXPECT_TRUE(requestsOfCommand(cartridge::graphics::kMergeItemsObtained).empty());
}

TEST(CartridgeRequests, AMenuIsRefreshedForTheSlotsPartyMember) {
    EXPECT_EQ(onlyRequest<battle::RefreshBattleMenu>(requestsOfCommand(cartridge::graphics::kRefreshMenu, 1))
                  .character.position(),
              1);
}

TEST(CartridgeRequests, TheFinalBattlesBackgroundScrolls) {
    onlyRequest<battle::ScrollFinalBattleBackground>(requestsOfCommand(cartridge::graphics::kScrollFinalBattle));
}

TEST(CartridgeRequests, TheMenuQueuePositionAndCommandsPastTheTableThrow) {
    EXPECT_THROW((void)requestsOfCommand(cartridge::graphics::kMenuQueuePosition), std::logic_error);
    EXPECT_THROW((void)requestsOfCommand(0x0E), std::logic_error);
    EXPECT_THROW((void)requestsOfCommand(0xFF), std::logic_error);
}

}  // namespace
}  // namespace ostinato::test
