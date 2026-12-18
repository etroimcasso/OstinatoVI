// The byte of the frame interrupt's frame the oracle lays at $15DB at every frame wait the battle makes.

#include "oracle/damage_oracle.h"

#include <cstdint>

#include "cartridge/cells/battle/state.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/routines.h"

namespace ostinato::trace {

using namespace cartridge::routines;
using cartridge::byteTheInterruptLeaves;

void DamageOracle::layWhatTheInterruptLeavesAtTheWait(const GraphicsCall& call) {
    layTheActorBelowTheRecordsAtAWait(static_cast<std::uint16_t>(call.stackPointer - kGraphicsProgramBytesToTheWait));
}

void DamageOracle::layTheActorBelowTheRecordsAtAWait(std::uint16_t waitStackPointer) {
    writeByte(cartridge::cells::kBelowTheRecordsActor, byteTheInterruptLeaves(cartridge::cells::kBelowTheRecordsActor, waitStackPointer));
    // The frame's own work, when it pushes as deep, writes the cell after the interrupt has.
    if (actorLeftByTheFrame_) {
        writeByte(cartridge::cells::kBelowTheRecordsActor, *actorLeftByTheFrame_);
    }
}

}  // namespace ostinato::trace
