// A machine hosting the player's cartridge: the image on a SNES virtual machine, started as far as the game's reset
// code and parked there, the cartridge's routines bound, and the escapes a battle run on it needs declared.
//
//     cartridge::Machine machine{image, hooks};
//     machine.start();                                           // from a tick of a run loop
//     machine.routines().calcMagicDmg(x, status, dataBank, directPage);
//
// What the escapes find is handed on to a MachineHooks: where a call of the battle program enters it, where a step
// of its loop ends, the loop's frame wait, every call of the graphics and sound programs, and the reset vector's code
// reached. Nothing of a battle's run is kept here; the hooks keep it. Each escape but the one start() parks the
// machine at is declared disarmed; whoever runs a battle arms the ones it needs through vm().escapes() by the keys in
// cartridge/routines.h.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "retropp/vm.h"

#include "cartridge/calls.h"

namespace ostinato::cartridge {

// What a machine's escapes hand on. Each is called from inside a bound call, while the machine runs.
class MachineHooks {
public:
    virtual ~MachineHooks() = default;

    // The field's call of the battle, made at Battle_ext, with the call's stack pointer below its return: returns
    // the stack pointer the return standing in at Battle_ext pops from, into the field's code or the loop's head.
    virtual std::uint16_t enterTheBattle(std::uint16_t stackPointer) = 0;
    // BattleMain's first instruction reached.
    virtual void battleProgramBegan() = 0;
    // The loop's head ran its first instruction on a step resumed there.
    virtual void loopResumed() = 0;
    // The loop's frame wait is next (BattleLoop's graphics command $01).
    virtual void reachedTheFrameWait() = 0;
    // The loop's head reached, or TerminateBattle's return (`closed`) where the battle closes on the field's stack,
    // with the stack pointer found there: returns the stack pointer the step's end returns from.
    virtual std::uint16_t endTheStep(std::uint16_t stackPointer, bool closed) = 0;
    // A routine run on its callers' frame reached the exit its return landing names: returns the stack pointer the
    // call ends from.
    virtual std::uint16_t leaveTheStep(std::uint16_t stackPointer) = 0;
    // A call of the graphics program's entry, as the cells and registers it is made with hold it: returns the stack
    // pointer the answer returns from by RTL — the call's own to go on, or one the run's owner laid a way out above.
    virtual std::uint16_t graphicsCalled(const GraphicsCall& call) = 0;
    // The reset vector's code reached (routines::kJmpReset), with the stack pointer found there: returns the stack
    // pointer the return standing in there pops from by RTL.
    virtual std::uint16_t resetVectorReached(std::uint16_t stackPointer) = 0;
    // A call of the sound program's entry, made by the graphics program. The machine is parked before the reset
    // code loads the sound driver, so the entry is answered in the sound program's place.
    virtual void soundCalled(const SoundCall& call) = 0;
};

class Machine {
public:
    // The register shapes the cartridge's routines are bound with.
    using Call = void(std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);
    using Multiply = std::uint16_t(std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);
    using TargetCall = void(std::uint16_t, std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);
    using PassCall = void(std::uint8_t, std::uint8_t, std::uint16_t);
    using TargetsCall = std::uint8_t(std::uint8_t, std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);
    using ConditionCall = std::uint8_t(std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);
    using SetupCall = void(std::uint16_t, std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);
    using AbilitiesCall = void(std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);
    using RegistersCall = void(std::uint16_t, std::uint16_t, std::uint16_t, std::uint8_t, std::uint8_t, std::uint16_t);

    // The cartridge's routines, each bound where the US cartridges hold it.
    struct Routines {
        retropp::Routine<Call> calcMagicDmg;
        retropp::Routine<Call> calcDmg;
        retropp::Routine<Call> relicDmgEffect;
        retropp::Routine<Multiply> applyDmgMult;
        retropp::Routine<TargetCall> calcTargetDmg;
        retropp::Routine<Call> applyAndShowDmg;
        retropp::Routine<TargetCall> calcReflectDmg;
        retropp::Routine<PassCall> updateStatus;
        retropp::Routine<TargetCall> magicStatusEffect;
        retropp::Routine<Call> doAttackerEffect;
        retropp::Routine<TargetCall> doTargetEffect;
        retropp::Routine<Call> initGfxParams;
        retropp::Routine<Call> coverEffect;
        retropp::Routine<TargetCall> learnGenjuMagic;
        retropp::Routine<Call> doLevelUp;
        // The AI's routines answer in the carry, read from the status byte they return with.
        retropp::Routine<TargetsCall> checkAiTarget;
        // The condition routines by the game's numbering, each where the cartridge's table points.
        std::vector<retropp::Routine<ConditionCall>> aiConditions;
        retropp::Routine<SetupCall> initAi;
        retropp::Routine<Call> execMonsterAction;
        retropp::Routine<Call> execAiRetal;
        // The three commands, by the command number less 0x2E.
        std::array<retropp::Routine<Call>, 3> aiCommands;
        // Damage over time, a spell with no caster, status timers running out and Seize's drain.
        std::array<retropp::Routine<Call>, 4> ownActions;
        retropp::Routine<Call> execSelfAttack;
        retropp::Routine<Call> execAttack;
        // A win's rewards, and the two graphics commands that keep the items obtained.
        retropp::Routine<Call> addExp;
        retropp::Routine<Call> learnItemMagic;
        retropp::Routine<Call> checkLevelUp;
        retropp::Routine<AbilitiesCall> learnAbilities;
        retropp::Routine<Call> learnRage;
        retropp::Routine<AbilitiesCall> execBtlGfx;
        retropp::Routine<Call> addItemObtained;
        retropp::Routine<Call> mergeItemsObtained;
        // What the game keeps, and the title program's laying out.
        retropp::Routine<Call> updateSram;
        retropp::Routine<Call> decompCutsceneProg;
        // The field's call of the battle at Battle_ext, and a routine run on the loop's frame, entered with its own
        // accumulator, X and Y: the escape at Battle_ext keeps every register.
        retropp::Routine<RegistersCall> fieldCall;
        // The same call made long, for the loop's frame wait's own work: its routines return into the graphics
        // program's bank, so the call's return is a bank and an address, popped by RTL at the routine's exit.
        retropp::Routine<RegistersCall> frameWorkCall;
        // The clock the graphics program calls.
        retropp::Routine<Call> updateBattleTime;
        // The graphics program's routines for the party's sheets, looks and place in the scene, each entered with
        // the accumulator narrow and clear and the index registers wide.
        retropp::Routine<AbilitiesCall> initCharGfxMain;
        retropp::Routine<AbilitiesCall> updateCharPal;
        retropp::Routine<AbilitiesCall> refreshALook;
        retropp::Routine<AbilitiesCall> copyStatusesForGraphics;
        retropp::Routine<AbilitiesCall> sceneInit;
        retropp::Routine<AbilitiesCall> initCharMenuOrder;
    };

    // Host `image` (a cartridge image without a copier header), check every routine's opening and the cartridge's
    // tables of AI conditions, command bodies and graphics commands against the US cartridges', bind the routines and
    // declare the escapes, handing what they find to `hooks`, which must outlive the machine. Throws
    // std::runtime_error when a routine or a table is not where the US cartridges hold it, and whatever the engine
    // throws for an image it cannot host.
    Machine(std::span<const std::uint8_t> image, MachineHooks& hooks);

    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    // Start the cartridge as far as its reset code's switch to native mode and park it there. Called from a tick
    // of a run loop, once, before any routine is called. Throws std::runtime_error when the reset code is not
    // reached.
    void start();

    // Whether the machine is parked at its reset code.
    [[nodiscard]] bool atReset() const noexcept { return reset_; }
    // The machine as start() parked it (Vm::state()), for a host that runs a battle from there again with
    // Vm::restore(): what an earlier run left in the machine's memory, a landing that ran work RAM as code among it,
    // is gone, and the declared escapes, watches and routines stay as they are. Empty before start().
    [[nodiscard]] const std::vector<std::uint8_t>& parkedState() const noexcept { return parked_; }

    [[nodiscard]] retropp::Vm::SNES& vm() noexcept { return vm_; }
    [[nodiscard]] Routines& routines() noexcept { return routines_; }

private:
    void bindRoutines();
    void declareTheEscapes();

    retropp::Vm::SNES vm_;
    MachineHooks& hooks_;
    bool reset_ = false;
    std::vector<std::uint8_t> parked_;
    Routines routines_;
};

}  // namespace ostinato::cartridge
