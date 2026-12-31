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

// One command of a request: the four-byte script command the battle program would queue and the params block it
// plays with.
struct AnimationCommand {
    std::array<std::uint8_t, 4> command{};
    std::array<std::uint8_t, 16> params{};
};

// Bytes a request lays for its call, from the place `at` on.
struct LaidBytes {
    std::uint32_t at = 0;
    std::vector<std::uint8_t> bytes;
};

// One animation to record: the commands the call's queue holds, in order, each with its params block; the
// work-RAM cells that hold given bytes from the call's entry; and the cartridge bytes the call reads in place of
// the cartridge's own.
struct AnimationRequest {
    std::string name;
    std::vector<AnimationCommand> commands;
    std::vector<LaidBytes> writes;
    std::vector<LaidBytes> instead;
};

// The most commands one request holds: the params blocks' sixteen places.
inline constexpr std::size_t kMostAnimationCommands = 16;

// Reads the list --animations names: one animation a line,
//
//     <name> <command> <params> [<command> <params>]... [write $7E:AAAA=<hex>]... [instead $BB:AAAA=<hex>]...
//
// each command 8 hex digits and each params block 32, one to kMostAnimationCommands of them; `write` a run of
// work-RAM cells ($7E-$7F) and `instead` a run of cartridge bytes (banks $C0-$FF), each given as an even number
// of hex digits from its place on. No two laid runs share a byte, and none touches the cells the recorder keeps.
// A line starting with `#` and a blank line are skipped. Throws std::runtime_error naming the line.
[[nodiscard]] std::vector<AnimationRequest> readAnimationList(const std::filesystem::path& file);

// Records each animation from the state `from` holds, a fresh machine for each: the cartridge runs until the
// battle program makes its first script call ($04), and that call plays a script holding the request's commands
// in place of the battle's own, the k-th command's params block laid in the k-th params place. The graphics
// program takes the queue's commands in order, four bytes each, and hands the next params place to each command
// that reads one ($06 does, $0F does not), so a request whose commands all read one pairs each with its own
// block. From the call's entry to its return, a `write` cell answers the guest's reads with its byte until the
// guest writes it, and an `instead` byte answers every read of it: the call plays as it would had the cells held
// those bytes and the cartridge those bytes when it began. Nothing is pressed but for a request holding a battle
// event ($0F), whose call has A pressed for one frame in every sixteen, for its dialogs. The log of each, under
// <directory>/animations/:
//
//     animation <name> <command> <params>...
//                                           the request's name and its commands, each with its params block
//     write $BB:AAAA <hex>                  a run of cells the request lays, one line each, after `animation`
//     instead $BB:AAAA <hex>                a run of cartridge bytes the request lays, one line each
//     call <tick>                           the script call entered (BtlGfx_04): ticks count from the restored state
//     tick <tick>                           a frame of the call's ended; the lines to the next `tick` are its own
//     start <tick> <thread> $BB:AAAA         a thread made (its active flag set): its slot and where its script starts
//     stop <tick> <thread>                  a thread's active flag cleared
//     dispatch <tick> <thread> $BB:AAAA <byte>
//                                           ExecAnimCmd entered: the thread's slot (0-84), where its command byte
//                                           stands and the byte (a laid byte where the request lays one)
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
