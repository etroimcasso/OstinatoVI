// The animation recorder (--animations): battle animations played by the cartridge's own graphics program on a
// running machine, each logged by frame to `animations/<name>.log`.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "machine/machine_state.h"
#include "tool/starting_state.h"

namespace damage_trace {

// One animation to record: the script command the battle program would queue for it and the params block it
// plays with.
struct AnimationRequest {
    std::string name;
    std::array<std::uint8_t, 4> command{};
    std::array<std::uint8_t, 16> params{};
};

// Reads the list --animations names: one animation a line, `<name> <command, 8 hex digits> <params, 32 hex
// digits>`; a line starting with `#` and a blank line are skipped. Throws std::runtime_error naming the line.
[[nodiscard]] std::vector<AnimationRequest> readAnimationList(const std::filesystem::path& file);

// Records each animation from the state `from` holds, a fresh machine for each: the cartridge runs until the
// battle program makes its first script call ($04), and that call plays a script holding the one command and its
// params block in place of the battle's own. Nothing is pressed but for a battle event ($0F), whose call has A
// pressed for one frame in every sixteen, for its dialogs. The log of each, under <directory>/animations/:
//
//     animation <name> <command> <params>   the request
//     call <tick>                           the script call entered (BtlGfx_04): ticks count from the restored state
//     tick <tick>                           a frame of the call's ended; the lines to the next `tick` are its own
//     start <tick> <thread> $BB:AAAA         a thread made (its active flag set): its slot and where its script starts
//     stop <tick> <thread>                  a thread's active flag cleared
//     dispatch <tick> <thread> $BB:AAAA <byte>
//                                           ExecAnimCmd entered: the thread's slot (0-84), where its command byte
//                                           stands and the byte
//     frame <tick> <thread> $BB:AAAA <byte> the step taking a frame byte and storing the place after it: the thread,
//                                           the frame byte's place and the byte
//     thread <tick> <thread> <field>=<hex>...
//                                           a thread's record at the tick's end, the fields that changed since the
//                                           tick before, by name, each as the bytes it holds in address order
//     sprites <tick> $AAAA <hex run>        the sprite records the frame's interrupt uploads ($7E:0300-$051F), the
//                                           runs that changed since the tick before
//     return <tick> <frames>                the call's return to the battle program and the frames it took
//     capped <tick> <frames>                the call still open at the cap; the log ends here
//
// Each byte is kept from the writes the recorder's watches see, never read off the running machine; at the end the
// kept bytes are checked against the machine's and a byte a write the watches did not see changed is reported.
// Answers 0 when every animation returned under the cap with every byte seen.
int runAnimations(std::span<const std::uint8_t> image, const std::filesystem::path& directory,
                  const StartingState& from, std::span<const AnimationRequest> requests);

}  // namespace damage_trace
