// The machine hosting the cartridge: its routines' openings checked, the routines bound, the escapes declared, and
// the start as far as the reset code.

#include "cartridge/machine.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>

#include "retropp/guest_escape.h"
#include "retropp/isa.h"
#include "retropp/memory_region.h"
#include "retropp/snes.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;

Machine::Machine(std::span<const std::uint8_t> image, MachineHooks& hooks) : hooks_(hooks) {
    vm_.hostRom(image);
    for (const RoutineOpening& routine : kOpenings) {
        const std::vector<std::uint8_t> bytes =
            vm_.read(retropp::MemoryRegion{.at = routine.at, .size = static_cast<std::uint32_t>(routine.length)});
        if (!std::equal(bytes.begin(), bytes.end(), routine.bytes.begin())) {
            throw std::runtime_error(std::string{"the cartridge does not hold "} + routine.name +
                                     " where the US cartridges do");
        }
    }
    vm_.registerEscapes(retropp::escapes(retropp::GuestEscape{
        .key = kResetKey, .at = kReset, .handler = [this](retropp::Vm&, std::uint32_t) { reset_ = true; }}));
    bindRoutines();
    declareTheEscapes();
}

void Machine::bindRoutines() {
    Routines& r = routines_;
    const retropp::RoutineBinding byteWide{
        .inputs = {retropp::snes::X, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
        .isa = retropp::Isa::Wdc65816};
    r.calcMagicDmg = vm_.bindRoutine<Call>(kCalcMagicDmg, byteWide);
    r.calcDmg = vm_.bindRoutine<Call>(kCalcDmg, byteWide);
    r.relicDmgEffect = vm_.bindRoutine<Call>(kRelicDmgEffect, byteWide);
    r.applyDmgMult = vm_.bindRoutine<Multiply>(
        kApplyDmgMult, {.inputs = {retropp::snes::C, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
                        .output = retropp::snes::C,
                        .isa = retropp::Isa::Wdc65816});
    r.applyAndShowDmg = vm_.bindRoutine<Call>(
        kApplyAndShowDmg, {.inputs = {retropp::snes::X, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
                           .isa = retropp::Isa::Wdc65816});
    r.calcReflectDmg = vm_.bindRoutine<TargetCall>(
        kCalcReflectDmg,
        {.inputs = {retropp::snes::C, retropp::snes::X, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
         .isa = retropp::Isa::Wdc65816});
    r.calcTargetDmg = vm_.bindRoutine<TargetCall>(
        kCalcTargetDmg,
        {.inputs = {retropp::snes::X, retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
         .isa = retropp::Isa::Wdc65816});
    r.updateStatus = vm_.bindRoutine<PassCall>(
        kUpdateStatus,
        {.inputs = {retropp::snes::P, retropp::snes::DB, retropp::snes::D}, .isa = retropp::Isa::Wdc65816});
    r.magicStatusEffect = vm_.bindRoutine<TargetCall>(
        kMagicStatusEffect,
        {.inputs = {retropp::snes::X, retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
         .isa = retropp::Isa::Wdc65816});
    r.doAttackerEffect = vm_.bindRoutine<Call>(kDoAttackerEffect, byteWide);
    r.doTargetEffect = vm_.bindRoutine<TargetCall>(
        kDoTargetEffect,
        {.inputs = {retropp::snes::X, retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
         .isa = retropp::Isa::Wdc65816});
    r.initGfxParams = vm_.bindRoutine<Call>(kInitGfxParams, byteWide);
    r.coverEffect = vm_.bindRoutine<Call>(kCoverEffect, byteWide);
    r.learnGenjuMagic = vm_.bindRoutine<TargetCall>(
        kLearnGenjuMagic,
        {.inputs = {retropp::snes::C, retropp::snes::X, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
         .isa = retropp::Isa::Wdc65816});
    r.doLevelUp = vm_.bindRoutine<Call>(kDoLevelUp, byteWide);

    r.checkAiTarget = vm_.bindRoutine<TargetsCall>(
        kCheckAiTarget,
        {.inputs = {retropp::snes::A, retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
         .output = retropp::snes::P,
         .isa = retropp::Isa::Wdc65816});
    const std::vector<std::uint8_t> table = vm_.read(retropp::MemoryRegion{
        .at = kAiConditionTable, .size = static_cast<std::uint32_t>(kAiConditionRoutines.size() * 2)});
    for (std::size_t number = 0; number < kAiConditionRoutines.size(); ++number) {
        const auto word = static_cast<std::uint16_t>(table[number * 2] | table[number * 2 + 1] << 8);
        if (word != kAiConditionRoutines[number]) {
            throw std::runtime_error("the cartridge's table of AI conditions does not point where the US "
                                     "cartridges' does at condition " + std::to_string(number));
        }
        r.aiConditions.push_back(vm_.bindRoutine<ConditionCall>(
            kBattleProgramBank | word,
            {.inputs = {retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
             .output = retropp::snes::P,
             .isa = retropp::Isa::Wdc65816}));
    }

    r.initAi = vm_.bindRoutine<SetupCall>(
        kInitAi, {.inputs = {retropp::snes::C, retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
                  .isa = retropp::Isa::Wdc65816});
    r.execMonsterAction = vm_.bindRoutine<Call>(kExecMonsterAction, byteWide);
    r.execAiRetal = vm_.bindRoutine<Call>(kExecAiRetal, byteWide);
    for (std::size_t i = 0; i < kAiCommands.size(); ++i) {
        r.aiCommands[i] = vm_.bindRoutine<Call>(
            kAiCommands[i], {.inputs = {retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
                             .isa = retropp::Isa::Wdc65816});
    }
    for (std::size_t i = 0; i < kOwnActions.size(); ++i) {
        r.ownActions[i] = vm_.bindRoutine<Call>(
            kOwnActions[i], {.inputs = {retropp::snes::Y, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
                             .isa = retropp::Isa::Wdc65816});
    }
    // The commands' bodies are called where the cartridge's own table points (kCommandBodies), each on the frame
    // ExecCmd gives it.
    const std::vector<std::uint8_t> commandTable = vm_.read(
        retropp::MemoryRegion{.at = kCommandTable, .size = static_cast<std::uint32_t>(kCommandBodies.size() * 2)});
    for (std::size_t command = 0; command < kCommandBodies.size(); ++command) {
        const auto word = static_cast<std::uint16_t>(commandTable[command * 2] | commandTable[command * 2 + 1] << 8);
        if (word != kCommandBodies[command]) {
            throw std::runtime_error("the cartridge's table of command bodies does not point where the US "
                                     "cartridges' does at command " + std::to_string(command));
        }
    }
    r.execSelfAttack = vm_.bindRoutine<Call>(kExecSelfAttack, byteWide);
    r.execAttack = vm_.bindRoutine<Call>(kExecAttack, byteWide);

    r.addExp = vm_.bindRoutine<Call>(kAddExp, byteWide);
    r.learnItemMagic = vm_.bindRoutine<Call>(kLearnItemMagic, byteWide);
    r.checkLevelUp = vm_.bindRoutine<Call>(kCheckLevelUp, byteWide);
    r.learnAbilities = vm_.bindRoutine<AbilitiesCall>(
        kLearnAbilities, {.inputs = {retropp::snes::C, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
                          .isa = retropp::Isa::Wdc65816});
    r.learnRage = vm_.bindRoutine<Call>(kLearnRage, byteWide);
    r.execBtlGfx = vm_.bindRoutine<AbilitiesCall>(
        kExecBtlGfx, {.inputs = {retropp::snes::C, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
                      .isa = retropp::Isa::Wdc65816});

    // The graphics program's handlers, found through its own table.
    const std::vector<std::uint8_t> graphicsTable = vm_.read(retropp::MemoryRegion{
        .at = kGraphicsCommandTable, .size = static_cast<std::uint32_t>(kGraphicsCommandHandlers.size() * 2)});
    std::array<std::uint32_t, kGraphicsCommandHandlers.size()> handlers{};
    for (std::size_t command = 0; command < handlers.size(); ++command) {
        const auto word = static_cast<std::uint16_t>(graphicsTable[command * 2] | graphicsTable[command * 2 + 1] << 8);
        if (word != kGraphicsCommandHandlers[command]) {
            throw std::runtime_error("the cartridge's table of graphics commands does not point where the US "
                                     "cartridges' does at command " + std::to_string(command));
        }
        handlers[command] = kGraphicsProgramBank | word;
    }
    r.addItemObtained = vm_.bindRoutine<Call>(retropp::snes::rtl(handlers[kAddItemObtained]), byteWide);
    r.mergeItemsObtained = vm_.bindRoutine<Call>(retropp::snes::rtl(handlers[kMergeItemsObtained]), byteWide);
    r.updateSram = vm_.bindRoutine<Call>(kUpdateSram, byteWide);
    r.decompCutsceneProg = vm_.bindRoutine<Call>(kDecompCutsceneProg, byteWide);
    r.fieldCall = vm_.bindRoutine<RegistersCall>(
        kBattleExt, {.inputs = {retropp::snes::C, retropp::snes::X, retropp::snes::Y, retropp::snes::P,
                                retropp::snes::DB, retropp::snes::D},
                     .isa = retropp::Isa::Wdc65816});
    r.frameWorkCall = vm_.bindRoutine<RegistersCall>(
        retropp::snes::rtl(kBattleExt), {.inputs = {retropp::snes::C, retropp::snes::X, retropp::snes::Y, retropp::snes::P,
                                                    retropp::snes::DB, retropp::snes::D},
                                         .isa = retropp::Isa::Wdc65816});
    r.updateBattleTime = vm_.bindRoutine<Call>(retropp::snes::rtl(kUpdateBattleTimeExt), byteWide);
    const retropp::RoutineBinding graphicsRoutine{
        .inputs = {retropp::snes::C, retropp::snes::P, retropp::snes::DB, retropp::snes::D},
        .isa = retropp::Isa::Wdc65816};
    r.initCharGfxMain = vm_.bindRoutine<AbilitiesCall>(kInitCharGfxMain, graphicsRoutine);
    r.updateCharPal = vm_.bindRoutine<AbilitiesCall>(kUpdateCharPal, graphicsRoutine);
    r.refreshALook = vm_.bindRoutine<AbilitiesCall>(kRefreshALook, graphicsRoutine);
    r.copyStatusesForGraphics = vm_.bindRoutine<AbilitiesCall>(kCopyStatusesForGraphics, graphicsRoutine);
    r.sceneInit = vm_.bindRoutine<AbilitiesCall>(retropp::snes::rtl(kSceneInit), graphicsRoutine);
    r.initCharMenuOrder = vm_.bindRoutine<AbilitiesCall>(kInitCharMenuOrder, graphicsRoutine);
}

void Machine::declareTheEscapes() {
    // A battle's steps end at the loop's head and at TerminateBattle's return, each answering in place of the code
    // there with the stack pointer the step left, and returning from the stack pointer the hooks give. The battle
    // run on the field's stack arms the second at its close call when the battle closes there
    // (FieldStack::graphicsCalled()).
    const auto stepEnd = [this](bool closed) {
        return retropp::routine(retropp::RoutineBinding{.inputs = {retropp::snes::S}, .output = retropp::snes::S},
                                [this, closed](std::uint16_t stackPointer) -> std::uint16_t {
                                    return hooks_.endTheStep(stackPointer, closed);
                                });
    };
    vm_.registerEscapes(retropp::escapes(
        // The field's call of the battle, made at Battle_ext: an RTL stands in for its first instruction, popping
        // the way into the field's code or the loop's head from the stack the hooks seat. The core asks what
        // stands at an escape once its answer has run, so the escape stays armed through its answer and is
        // disarmed at the instruction the RTL lands on, before ExecBattle's own call reaches Battle_ext.
        retropp::GuestEscape{.key = kFieldCallKey,
                             .at = retropp::snes::rtl(kBattleExt),
                             .replaces = retropp::routine(
                                 retropp::RoutineBinding{.inputs = {retropp::snes::S}, .output = retropp::snes::S},
                                 [this](std::uint16_t stackPointer) -> std::uint16_t {
                                     return hooks_.enterTheBattle(stackPointer);
                                 }),
                             .armed = false},
        retropp::GuestEscape{.key = kFieldCodeEnteredKey,
                             .at = kExecBattleAfterItsCalls,
                             .handler =
                                 [this](retropp::Vm&, std::uint32_t) {
                                     vm_.escapes()[kFieldCallKey].armed(false);
                                     vm_.escapes()[kFieldCodeEnteredKey].armed(false);
                                 },
                             .armed = false},
        retropp::GuestEscape{.key = kBattleProgramBeginsKey,
                             .at = kBattleMain,
                             .handler =
                                 [this](retropp::Vm&, std::uint32_t) {
                                     vm_.escapes()[kBattleProgramBeginsKey].armed(false);
                                     hooks_.battleProgramBegan();
                                 },
                             .armed = false},
        retropp::GuestEscape{.key = kLoopResumedKey,
                             .at = kBattleLoopAfterItsFirst,
                             .handler =
                                 [this](retropp::Vm&, std::uint32_t) {
                                     vm_.escapes()[kFieldCallKey].armed(false);
                                     vm_.escapes()[kLoopResumedKey].armed(false);
                                     hooks_.loopResumed();
                                 },
                             .armed = false},
        retropp::GuestEscape{.key = kCallResumedKey,
                             .at = kExecBtlGfxAfterItsCall,
                             .handler =
                                 [this](retropp::Vm&, std::uint32_t) {
                                     vm_.escapes()[kFieldCallKey].armed(false);
                                     vm_.escapes()[kCallResumedKey].armed(false);
                                 },
                             .armed = false},
        retropp::GuestEscape{.key = kLoopFrameWaitKey,
                             .at = kLoopFrameWait,
                             .handler = [this](retropp::Vm&, std::uint32_t) { hooks_.reachedTheFrameWait(); },
                             .armed = false},
        retropp::GuestEscape{.key = kLoopHeadKey, .at = kBattleLoop, .replaces = stepEnd(false), .armed = false},
        retropp::GuestEscape{.key = kBattleClosedKey, .at = kTerminateBattleReturn, .replaces = stepEnd(true),
                             .armed = false},
        // The reset vector's code, which a landing past a table can run into: an RTL stands in for its first
        // instruction, popping from the stack pointer the hooks give.
        retropp::GuestEscape{.key = kJmpResetKey,
                             .at = retropp::snes::rtl(kJmpReset),
                             .replaces = retropp::routine(
                                 retropp::RoutineBinding{.inputs = {retropp::snes::S}, .output = retropp::snes::S},
                                 [this](std::uint16_t stackPointer) -> std::uint16_t {
                                     return hooks_.resetVectorReached(stackPointer);
                                 }),
                             .armed = false}));
    // A routine run on the frame its callers give it ends at the exit its kReturnLandings row names, in place of
    // the instruction there and with no step ended. An exit in the battle program's bank ends the field's call by
    // RTS; one in another bank, the long call's (frameWorkCall), by RTL.
    retropp::EscapeMap landings;
    for (const ReturnLanding& landing : kReturnLandings) {
        const bool inTheBattleProgramsBank = (landing.at & kBankBits) == (kBattleExt & kBankBits);
        landings.declarations.push_back(retropp::GuestEscape{
            .key = landing.key,
            .at = inTheBattleProgramsBank ? landing.at : retropp::snes::rtl(landing.at),
            .replaces = retropp::routine(
                retropp::RoutineBinding{.inputs = {retropp::snes::S}, .output = retropp::snes::S},
                [this](std::uint16_t stackPointer) -> std::uint16_t { return hooks_.leaveTheStep(stackPointer); }),
            .armed = false});
    }
    vm_.registerEscapes(landings);

    // The graphics program's entry answers here: the accumulator, the command its low byte, the cells the graphics program
    // reads at their places, the stack pointer it is entered with, the index registers and the status. The answer
    // returns by RTL from the stack pointer the hooks give. The status
    // ExecBtlGfx saved lies four bytes above the stack pointer, under its long call's return. Every call's live
    // status is checked on the register widths, decimal and the interrupt disable, the bits every call is made with.
    constexpr std::uint16_t kSavedStatusAbove = 4;
    const auto cell = [](std::uint32_t at) { return retropp::Location::memory(kWorkRam | at); };
    vm_.registerEscapes(retropp::escapes(retropp::GuestEscape{
        .key = kGraphicsKey,
        .at = retropp::snes::rtl(kExecBtlGfxExt),
        .replaces = retropp::routine(
            retropp::RoutineBinding{.inputs = {retropp::snes::C, cell(0x0010), cell(0x2D6E), cell(0x2D72),
                                               cell(0x2E72), cell(0x2E76), cell(0x2F35), cell(0x2F39), cell(0x2F3D),
                                               cell(0x2F49), cell(0x11E4), retropp::snes::S, retropp::snes::X, retropp::snes::Y,
                                               retropp::snes::P},
                                    .output = retropp::snes::S},
            [this](std::uint16_t accumulator, std::uint8_t slot, std::uint32_t script, std::uint8_t scriptEnd,
                   std::uint32_t item, std::uint8_t itemLast, std::uint32_t first4, std::uint32_t middle4,
                   std::uint32_t last4, std::uint8_t formationFlags, std::uint8_t fieldFlags,
                   std::uint16_t stackPointer, std::uint16_t x, std::uint16_t y,
                   std::uint8_t status) -> std::uint16_t {
                GraphicsCall call{.command = static_cast<std::uint8_t>(accumulator & 0xFF),
                                  .slot = slot,
                                  .formationFlags = formationFlags,
                                  .fieldFlags = fieldFlags,
                                  .stackPointer = stackPointer,
                                  .x = x,
                                  .y = y,
                                  .accumulator = accumulator};
                call.status = vm_.read(retropp::MemoryRegion{
                    .at = kWorkRam + static_cast<std::uint16_t>(stackPointer + kSavedStatusAbove), .size = 1})[0];
                checkTheStatusAtACall(call, status);
                const auto unpack = [](auto& bytes, std::size_t from, std::uint32_t word) {
                    for (std::size_t i = 0; i < 4; ++i) {
                        bytes[from + i] = static_cast<std::uint8_t>(word >> (8 * i) & 0xFF);
                    }
                };
                unpack(call.script, 0, script);
                call.script[4] = scriptEnd;
                unpack(call.item, 0, item);
                call.item[4] = itemLast;
                unpack(call.messageVariables, 0, first4);
                unpack(call.messageVariables, 4, middle4);
                unpack(call.messageVariables, 8, last4);
                return hooks_.graphicsCalled(call);
            }),
        .armed = false}));
    // While the graphics program sets a scene (scene_init), the sound program's entry answers here in its place,
    // from its three cells. The machine is parked before the reset code loads the sound driver
    // (field/reset.asm:38), so the sound program's wait for the driver's echo (PlaySong :329-330) would never end.
    vm_.registerEscapes(retropp::escapes(retropp::GuestEscape{
        .key = kSoundKey,
        .at = retropp::snes::rtl(kExecSoundExt),
        .replaces = retropp::routine(
            retropp::RoutineBinding{.inputs = {cell(kSoundCommandCell), cell(kSoundSongCell), cell(kSoundVolumeCell)}},
            [this](std::uint8_t command, std::uint8_t song, std::uint8_t volume) {
                hooks_.soundCalled(SoundCall{.command = command, .song = song, .volume = volume});
            }),
        .armed = false}));
}

void Machine::start() {
    // The machine runs on the game's own tick, a microsecond at a time, until the reset escape fires, and is
    // parked there.
    vm_.run(retropp::Vm::Advance::OnTick);
    for (int step = 0; step < kStartStepsAllowed && !reset_; ++step) {
        vm_.advanceTick(kStartStep);
    }
    vm_.stop();
    if (!reset_) {
        throw std::runtime_error("the cartridge did not reach its reset code");
    }
    parked_ = vm_.state();
}

}  // namespace ostinato::cartridge
