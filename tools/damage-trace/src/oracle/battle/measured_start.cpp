// The two measured battles' starts, played from power-on and read off the machine.

#include "oracle/battle/measured_start.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retropp/guest_escape.h"
#include "retropp/snes.h"
#include "retropp/vm.h"

#include "machine/machine_state.h"
#include "oracle/damage_oracle.h"

namespace ostinato::trace {
namespace {

// The battle program's entry, as the field's jump to it lands (battle/battle_main.asm:39-40).
constexpr std::uint32_t kBattleEntry = 0xC20000;
// How far past a script's last line a run looks for its battle.
constexpr std::uint64_t kRunOutFrames = 600;

// The script each measured battle is played by, and which of the battles it enters is the one measured.
struct MeasuredRoute {
    const char* script;
    int entries;
};
constexpr MeasuredRoute routeOf(cartridge::cells::MeasuredBattle battle) {
    return battle == cartridge::cells::MeasuredBattle::TheFirstFight ? MeasuredRoute{.script = "first-fight.inputs", .entries = 1}
                                                                     : MeasuredRoute{.script = "first-two-battles.inputs", .entries = 2};
}

// The machine's state on the tick before `route`'s battle is entered, played from power-on.
std::vector<std::uint8_t> stateBeforeTheEntry(std::span<const std::uint8_t> image, const MeasuredRoute& route) {
    const std::filesystem::path path = std::filesystem::path{OSTINATO_DAMAGE_TRACE_INPUTS} / route.script;
    std::ifstream inputs{path};
    if (!inputs) {
        throw std::runtime_error(path.string() + " could not be read");
    }
    const std::vector<InputStep> script = readInputScript(inputs);
    const std::uint64_t lastFrame = script.back().frame + kRunOutFrames;
    retropp::Vm::SNES machine{retropp::VmConfig{}};
    machine.hostRom(image);
    int entered = 0;
    machine.registerEscapes(retropp::escapes(retropp::GuestEscape{
        .key = "battle entry", .at = kBattleEntry, .handler = [&](retropp::Vm&, std::uint32_t) { ++entered; }}));
    machine.run(retropp::Vm::Advance::OnTick);
    std::vector<std::uint8_t> kept;
    for (std::uint64_t frame = 0; entered < route.entries && frame <= lastFrame; ++frame) {
        machine.buttons(retropp::snes::Ports{.one = buttonsAt(script, frame), .two = std::nullopt});
        machine.advanceTick();
        if (entered < route.entries) {
            kept = machine.state();
        }
    }
    machine.stop();
    if (entered < route.entries) {
        throw std::runtime_error(path.string() + " reached no battle " + std::to_string(route.entries));
    }
    return kept;
}

}  // namespace

const std::vector<std::uint8_t>& measuredStateBeforeTheEntry(const assets::HiRomImage& cartridge,
                                                              cartridge::cells::MeasuredBattle battle) {
    static std::map<cartridge::cells::MeasuredBattle, std::vector<std::uint8_t>> kept;
    if (const auto found = kept.find(battle); found != kept.end()) {
        return found->second;
    }
    return kept.emplace(battle, stateBeforeTheEntry(cartridge.bytes(), routeOf(battle))).first->second;
}

StartScenario measuredBattleStart(const assets::HiRomImage& cartridge, cartridge::cells::MeasuredBattle battle) {
    static std::map<cartridge::cells::MeasuredBattle, StartScenario> kept;
    if (const auto found = kept.find(battle); found != kept.end()) {
        return found->second;
    }
    const std::vector<std::uint8_t>& state = measuredStateBeforeTheEntry(cartridge, battle);
    DamageOracle oracle{cartridge.bytes()};
    oracle.start();
    if (!oracle.machine().restore(state)) {
        throw std::runtime_error("a measured battle's state did not restore");
    }
    return kept.emplace(battle, oracle.readStartScenario()).first->second;
}

std::optional<StartScenario> measuredStartFor(BattleAim aim, const assets::HiRomImage& cartridge) {
    const std::optional<cartridge::cells::MeasuredBattle> battle = measuredBattleOf(aim);
    if (!battle) {
        return std::nullopt;
    }
    return measuredBattleStart(cartridge, *battle);
}

}  // namespace ostinato::trace
