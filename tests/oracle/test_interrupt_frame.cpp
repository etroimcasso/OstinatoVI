// The frame interrupt's frame below the graphics program's frame wait (src/cartridge/frame/interrupt_frame.h), laid
// out from BattleNMI btlgfx_main.asm:1630-1639: what lands at $15DB, the actor of the record below the first, at each
// of the three depths the battle waits for a frame at, and the cells the rule refuses to name.

#include <gtest/gtest.h>

#include <cstdint>
#include <stdexcept>
#include <string>

#include "cartridge/cells/battle/state.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {
namespace {

using cells::kBelowTheRecordsActor;
using cells::kWorkRam;

// The waits' stack pointers, measured on the real machine: the loop's (battle_main.asm:72-73), a win's or a
// loss's wrap-up's (:12076-12080 reached from WinBattle's and LoseBattle's calls), and a special ending's.
constexpr std::uint16_t kLoopsWait = 0x15E7;
constexpr std::uint16_t kWinsOrLosssWrapUpWait = 0x15E0;
constexpr std::uint16_t kSpecialEndingsWrapUpWait = 0x15E3;

TEST(InterruptFrame, AtTheLoopsWaitTheActorIsTheDirectPagesHighByte) {
    // $15DB lies twelve below $15E7: the direct page's high byte (`phd`, :1636).
    EXPECT_EQ(byteTheInterruptLeaves(kBelowTheRecordsActor, kLoopsWait), cells::kDirectPageHighByteTheInterruptSaves);
    EXPECT_EQ(cartridge::routines::kLoopsFrameWaitStackPointer, kLoopsWait);
}

TEST(InterruptFrame, AtAWinsOrALosssWrapUpWaitTheActorIsTheAccumulatorsHighByte) {
    // $15DB lies five below $15E0: the high byte of the accumulator (`pha`, :1632), $0001 at the wait.
    EXPECT_EQ(byteTheInterruptLeaves(kBelowTheRecordsActor, kWinsOrLosssWrapUpWait), 0x00);
    EXPECT_EQ(byteTheInterruptLeaves(kWorkRam + 0x15DA, kWinsOrLosssWrapUpWait), 0x01);
}

TEST(InterruptFrame, AtASpecialEndingsWrapUpWaitTheActorIsXsLowByte) {
    // $15DB lies eight below $15E3: the low byte of X (`phx`, :1633), $0002 at the wait.
    EXPECT_EQ(byteTheInterruptLeaves(kBelowTheRecordsActor, kSpecialEndingsWrapUpWait), 0x02);
    EXPECT_EQ(byteTheInterruptLeaves(kWorkRam + 0x15DC, kSpecialEndingsWrapUpWait), 0x00);
}

TEST(InterruptFrame, ACellYsPushCoversIsRefusedWithNoLoopsCall) {
    // Y (`phy`, :1634) at nine and ten below the wait: the loop's call's own Y, known at the loop's wait alone.
    EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15E4)), std::logic_error);
    EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15E5)), std::logic_error);
}

// The sixteen bytes at the loop's own wait after a call with Y $00FE: the program bank, the two statuses, the
// accumulator, X, Y, the data bank, the direct page and the zero word, each where BattleNMI pushes it (:1630-1638).
// The program counter's two bytes depend on where in its wait the interrupt lands. Both statuses carry the call's
// overflow over the bits fixed on the way to the wait: $24 after a call in $34, $64 after one in $74.
TEST(InterruptFrame, TheWholeFrameAtTheLoopsWait) {
    const auto at = [](std::uint16_t below) { return kWorkRam + kLoopsWait - below; };
    const auto frameAfter = [&](std::uint8_t callsStatus, std::uint8_t pushedStatus) {
        const RegistersAtTheLoopsCall call{.y = 0x00FE, .status = callsStatus};
        EXPECT_EQ(byteTheInterruptLeaves(at(0), kLoopsWait, call), 0xC1);
        EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(at(1), kLoopsWait, call)), std::logic_error);
        EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(at(2), kLoopsWait, call)), std::logic_error);
        EXPECT_EQ(byteTheInterruptLeaves(at(3), kLoopsWait, call), pushedStatus);
        EXPECT_EQ(byteTheInterruptLeaves(at(4), kLoopsWait, call), pushedStatus);
        EXPECT_EQ(byteTheInterruptLeaves(at(5), kLoopsWait, call), 0x00);
        EXPECT_EQ(byteTheInterruptLeaves(at(6), kLoopsWait, call), 0x01);
        EXPECT_EQ(byteTheInterruptLeaves(at(7), kLoopsWait, call), 0x00);
        EXPECT_EQ(byteTheInterruptLeaves(at(8), kLoopsWait, call), 0x02);
        EXPECT_EQ(byteTheInterruptLeaves(at(9), kLoopsWait, call), 0x00);
        EXPECT_EQ(byteTheInterruptLeaves(at(10), kLoopsWait, call), 0xFE);
        EXPECT_EQ(byteTheInterruptLeaves(at(11), kLoopsWait, call), 0x7E);
        EXPECT_EQ(byteTheInterruptLeaves(at(12), kLoopsWait, call), 0x00);
        EXPECT_EQ(byteTheInterruptLeaves(at(13), kLoopsWait, call), 0x00);
        EXPECT_EQ(byteTheInterruptLeaves(at(14), kLoopsWait, call), 0x00);
        EXPECT_EQ(byteTheInterruptLeaves(at(15), kLoopsWait, call), 0x00);
        for (std::uint16_t below = 0; below <= 15; ++below) {
            EXPECT_EQ(theInterruptLeavesAByteThere(at(below), kLoopsWait, call), below != 1 && below != 2) << below;
        }
    };
    frameAfter(0x34, 0x24);
    frameAfter(0x74, 0x64);
}

// The status the frame interrupt pushes at the loop's wait: the accumulator narrow and interrupts disabled with the
// call's overflow, whatever the call's widths, carry, negative and zero.
TEST(InterruptFrame, TheStatusPushedAtTheLoopsWaitCarriesTheCallsOverflow) {
    EXPECT_EQ(statusTheInterruptPushesAtTheLoopsWait(0x34), kStatusTheInterruptPushesWithOverflowClear);
    EXPECT_EQ(statusTheInterruptPushesAtTheLoopsWait(0x74), kStatusTheInterruptPushesWithOverflowClear | kOverflowBit);
    EXPECT_EQ(statusTheInterruptPushesAtTheLoopsWait(0xB5), kStatusTheInterruptPushesWithOverflowClear);
    EXPECT_EQ(statusTheInterruptPushesAtTheLoopsWait(0xF4), kStatusTheInterruptPushesWithOverflowClear | kOverflowBit);
    EXPECT_EQ(kStatusTheInterruptPushesWithOverflowClear, 0x24);
    EXPECT_EQ(kOverflowBit, 0x40);
}

TEST(InterruptFrame, ACellAnotherPushOrNoneCoversIsRefused) {
    // Away from the loop's wait: the program counter (S-1, S-2) and the two statuses (S-3, S-4).
    for (const std::uint16_t below : {1, 2, 3, 4}) {
        EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor,
                                                              static_cast<std::uint16_t>(0x15DB + below))),
                     std::logic_error)
            << below;
    }
    // The program bank (S), the data bank (S-11) and the zero word (S-14, S-15) at any wait.
    EXPECT_EQ(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15DB), 0xC1);
    EXPECT_EQ(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15DB + 11), 0x7E);
    EXPECT_EQ(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15DB + 14), 0x00);
    EXPECT_EQ(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15DB + 15), 0x00);
    // Above the wait's stack pointer, and past the frame's last byte.
    EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15DA)), std::logic_error);
    EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15EB)), std::logic_error);
    // A cell outside work RAM's first bank.
    EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(0x7F15DB, kLoopsWait)), std::logic_error);
}

// A refusal names the wait's stack pointer and the cell as the listing writes them, in hexadecimal.
TEST(InterruptFrame, ARefusalNamesTheWaitAndTheCellInHexadecimal) {
    try {
        static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15EB));
        FAIL() << "no refusal";
    } catch (const std::logic_error& refusal) {
        const std::string what = refusal.what();
        EXPECT_NE(what.find("$15EB"), std::string::npos) << what;
        EXPECT_NE(what.find("$15DB"), std::string::npos) << what;
    }
}

// Every graphics call is made with the accumulator narrow, the index registers wide, decimal clear and interrupts
// disabled; negative, overflow, zero and carry are the battle program's last instructions'.
TEST(InterruptFrame, AGraphicsCallsStatusIsCheckedOnItsWidthsDecimalAndInterrupts) {
    const GraphicsCall call{.command = 0x04};
    for (const std::uint8_t status : {0x24, 0x25, 0x26, 0x64, 0xA4, 0xA7, 0xE5}) {
        EXPECT_NO_THROW(checkTheStatusAtACall(call, status)) << static_cast<int>(status);
    }
    for (const std::uint8_t status : {0x34, 0x2C, 0x20, 0x04, 0x14}) {
        EXPECT_THROW(checkTheStatusAtACall(call, status), std::logic_error) << static_cast<int>(status);
    }
}

// A loop wait at or below the trampolines' top plus the handler's reach below where the interrupt lands plus the
// interrupt's deepest landing below the loop's wait is the console's crash; one byte above it runs on.
TEST(InterruptFrame, TheTrampolinesAreReachedFromALoopWaitAtTheRulesDepth) {
    const auto threshold = static_cast<std::uint16_t>(kTrampolinesTop + kInterruptHandlerReachBelowItsLanding +
                                                      kInterruptsDeepestLandingBelowTheLoopsWait);
    EXPECT_TRUE(theInterruptCrashesAtTheLoopsWait(threshold));
    EXPECT_FALSE(theInterruptCrashesAtTheLoopsWait(static_cast<std::uint16_t>(threshold + 1)));
    EXPECT_FALSE(theInterruptCrashesAtTheLoopsWait(kLoopsWait));
    EXPECT_EQ(threshold, 0x1556);
}

// A wait whose stack pointer lies past work RAM's stack, in the register space.
TEST(InterruptFrame, AWaitPastWorkRamsStackIsOutsideIt) {
    EXPECT_FALSE(aWaitsStackLiesOutsideWorkRam(kLoopsWait));
    EXPECT_FALSE(aWaitsStackLiesOutsideWorkRam(0x1FFF));
    EXPECT_TRUE(aWaitsStackLiesOutsideWorkRam(0x2000));
    EXPECT_TRUE(aWaitsStackLiesOutsideWorkRam(0x8000));
}

}  // namespace
}  // namespace ostinato::cartridge
