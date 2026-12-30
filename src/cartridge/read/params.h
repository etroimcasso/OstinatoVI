// A params block and a bounce's queue command read back from the cartridge's bytes into the port's values: what
// an animation plays with, a bounce off Reflect and a Launcher's or Super Ball's hits.
//
//     const battle::AttackAnimationParams params = cartridge::frameParamsFromBytes(block);   // 16 bytes
//     const battle::ReflectedAttackShown bounce = cartridge::reflectedShown(command, block);  // $09 and its block
#pragma once

#include <cstdint>
#include <span>

#include "battle/battle_script.h"

namespace ostinato::cartridge {

// The flags, the attacker and the three battler sets a block's first eight bytes hold.
[[nodiscard]] battle::AttackAnimationParams paramsFromBytes(std::span<const std::uint8_t> block);

// The whole block as an animation reads it: paramsFromBytes()'s fields with the critical flash and a monster's
// special attack from the flags, the covered ally from byte 8 (no one at 0, as every block starts cleared,
// ClearGfxParams battle_main.asm:16352-16363) and each party slot's block from bytes 10-13.
[[nodiscard]] battle::AttackAnimationParams frameParamsFromBytes(std::span<const std::uint8_t> block);

// A bounce off Reflect ($09) and a Launcher's or Super Ball's hits ($15) as the queue's four-byte command and the
// params block it plays with hold them: the attack in the command's third byte; the block's first ten bytes the
// battler each slot's bounce went on to, or the targets one per hit from the highest, $FF for none; bytes 10-13 a
// bounce's blocks per party slot; bytes 14-15 the bounces that hit, or the attacker of the hits (GfxCmd_09
// btlgfx_main.asm:25033-25243, GfxCmd_15 :25249-25367).
[[nodiscard]] battle::ReflectedAttackShown reflectedShown(std::span<const std::uint8_t> command,
                                                          std::span<const std::uint8_t> block);
[[nodiscard]] battle::ScatteredHitsShown scatteredShown(std::span<const std::uint8_t> command,
                                                        std::span<const std::uint8_t> block);

}  // namespace ostinato::cartridge
