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

TEST(InterruptFrame, ACellYsPushCoversIsRefused) {
    // Y (`phy`, :1634) at nine and ten below the wait: no register of the graphics program's names it.
    EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15E4)), std::logic_error);
    EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor, 0x15E5)), std::logic_error);
}

TEST(InterruptFrame, ACellAnotherPushOrNoneCoversIsRefused) {
    // The CPU's four and the status copy (S down to S-4), the data bank (S-11), the zero word (S-14, S-15).
    for (const std::uint16_t below : {0, 1, 2, 3, 4, 11, 14, 15}) {
        EXPECT_THROW(static_cast<void>(byteTheInterruptLeaves(kBelowTheRecordsActor,
                                                              static_cast<std::uint16_t>(0x15DB + below))),
                     std::logic_error)
            << below;
    }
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

}  // namespace
}  // namespace ostinato::cartridge
