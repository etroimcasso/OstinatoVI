# Battle commands — properties and the command-keyed tables

Every player battle command — FIGHT, MAGIC, STEAL, BLITZ, and the rest — has a row of properties and appears in a handful of small tables the battle engine consults: which commands a status still lets you use, which re-pick their target, which carry an attack number, how long each delays the ATB gauge, and how a relic swaps one command for another. This file covers all of that data and its accessors.

There are 30 real commands, `BattleCommandId::FIGHT` (0) through `BattleCommandId::MAGITEK` (29). Every table here is a simple mapping keyed by `BattleCommandId` — the command is the identity. The *dispatch* side (the jump tables that actually run a command, roll its random handler, or initialize its targeting) is the runtime battle engine and is not part of this data layer.

## Public surface

```cpp
#include "data/battle_commands.h"

using ostinato::BattleCommandId;

// A command's properties: who can use it, and its default targeting mode.
const auto& fight = ostinato::battleCommandProperties(BattleCommandId::FIGHT);
fight.flags.has(ostinato::BattleCommandFlags::GOGO);   // usable by Gogo?
fight.targeting;                                        // a Targeting byte

// The ATB advance-wait a command adds, in ticks.
ostinato::commandAdvanceWait(BattleCommandId::JUMP);    // 224

// The packed targeting-init byte a command starts from.
ostinato::commandTargetingInit(BattleCommandId::SKETCH);  // {0x80}
```

`battleCommandProperties()` (no argument) returns a span of all 30 entries in command-id order.

## Command properties

```cpp
struct BattleCommandProperties {
    FlagSet<BattleCommandFlags> flags;   // who can use it (Gogo/Mimic/Imp)
    Targeting                   targeting;  // default targeting mode
};                                          // sizeof 2 — the two ROM bytes

struct BattleCommandPropertiesEntry { BattleCommandId command; BattleCommandProperties record; };
```

`flags` is a [`FlagSet`](typed-wrappers.md) over `BattleCommandFlags` — `GOGO` (the command can be copied by Gogo), `MIMIC` (mimickable), `IMP` (usable while an imp), and `UNKNOWN`. `targeting` is a [`Targeting`](typed-wrappers.md) byte holding the default cursor mode (manual/auto, one target vs. group, default side, the `MENU`/`SELF` sentinels).

### Every command byte a battle reads

A battle reads a command's properties at every command byte under 128 (`kCommandBytes`), so a command past the cartridge's 32 rows reads the bytes that follow the table. `BattleCommandPropertiesByCommand` is those 128 rows:

```cpp
std::span<const BattleCommandProperties, kCommandBytes> compiledBattleCommandProperties();  // the 32, then zeros
BattleCommandPropertiesByCommand battleCommandPropertiesFrom(std::span<const std::uint8_t> fromTheTable);
```

A battle started from the cartridge takes `assets::IngestedContent::commandProperties`, read in place from `RomAsset::BATTLE_CMD_PROP`'s region; with no cartridge, `compiledBattleCommandProperties()`. `BattleStart::commandProperties` and `BattleState::commandProperties` carry the span, and a party member's command rows and an Imp's grayed rows read it ([battle/start.md](../battle/start.md#battle-commands)); a reader the cartridge bounds under the table reads `battleCommandProperties(command)`.

## Command-membership masks

```cpp
inline constexpr BattleCommandSet kConfusedAllowedCommands;  // muddled / charmed / colosseum
inline constexpr BattleCommandSet kBerserkAllowedCommands;   // berserk / zombie
inline constexpr BattleCommandSet kRetargetCommands;         // re-pick target after selection
```

A `BattleCommandSet` is a four-byte set — one bit per command 0-31 — with a single query:

```cpp
kConfusedAllowedCommands.has(BattleCommandId::FIGHT);   // true
kRetargetCommands.has(BattleCommandId::DANCE);          // true
```

The bit layout is the ROM's `GetBitPtr` order: command *n* lives in byte *n*/8, bit 1&nbsp;<<&nbsp;(*n*%8). You never need the layout to *use* the set — `has()` hides it — but it is why the four raw bytes are what they are, and the tests check membership both ways. `has()` and `set()` take a command under 32.

### The random pick's run

A party member picking one of its own commands at random tests each row against the confused mask and, under the berserk rules, the berserk mask — and a row can hold any command byte under 128. A byte of 32 or more reads past the mask's four bytes, into what the cartridge keeps after the two masks. So the pick does not test through `has()`; it tests through the run (`src/data/battle_tables.h`):

```cpp
inline constexpr std::size_t kRandomPickTestedBytes = 16;  // the bytes a test reads from its mask's start
inline constexpr std::size_t kRandomPickRunBytes = sizeof(BattleCommandSet) + kRandomPickTestedBytes;  // 20
using RandomPickRun = std::span<const std::uint8_t, kRandomPickRunBytes>;

RandomPickRun compiledRandomPickRun();                            // the two masks, then zeros
bool confusedPickAllows(RandomPickRun run, BattleCommandId command);  // bit n % 8 of byte n / 8
bool berserkPickAllows(RandomPickRun run, BattleCommandId command);   // the same from the fifth byte
```

For the menu's commands both tests answer as the masks do. Past them, the cartridge's twenty bytes (`IngestedContent::randomPickRun`, read in place from `RomAsset::CONFUSED_CMD_TBL`) let the confused test pass `$20`, `$26`, `$30` and twenty bytes past the command table, the two tests together `$30` and nine of those. With no cartridge, `compiledRandomPickRun()` holds the two masks and zeros: the confused test reads the berserk mask for a command of 32 to 63, as on the cartridge, and zeros from 64 on; the berserk test reads zeros from 32 on.

```cpp
const RandomPickRun run = compiledRandomPickRun();
confusedPickAllows(run, BattleCommandId::STEAL);          // true, as the mask has it
confusedPickAllows(run, static_cast<BattleCommandId>(0x20));  // true: the berserk mask's first bit
berserkPickAllows(run, static_cast<BattleCommandId>(0x20));   // false
```

A battle takes the run as `BattleStart::randomPickRun` and keeps it as `BattleState::randomPickRun`. A command byte with bit 7 is a removed row; the pick skips it before either test, and both tests take a byte under 128.

## Command-id lists

Three plain lists name the commands that get special handling; each entry names its own command, so the list reads directly:

```cpp
inline constexpr std::array<BattleCommandId, 10> kRandomHandlerCommands;  // special random-use handler
inline constexpr std::array<BattleCommandId, 8>  kUpdateStateCommands;    // enabled-state update handler
inline constexpr std::array<BattleCommandId, 6>  kInitFunctionCommands;   // init function on setup
```

`kRandomHandlerCommands` is walked by the random-command consumer in interleaved even/odd pairs (Gogo and Mimic pick a random command and dispatch its handler); this layer is the flat list, the pairing is consumer math.

## Per-command mappings

Two tables map every real command to a value:

```cpp
struct CommandAdvanceWaitEntry   { BattleCommandId command; std::uint8_t wait; };
struct CommandTargetingInitEntry { BattleCommandId command; CommandTargetingInit init; };

inline constexpr std::array<CommandAdvanceWaitEntry, 30>   kCommandAdvanceWait;
inline constexpr std::array<CommandTargetingInitEntry, 30> kCommandTargetingInit;
```

- `kCommandAdvanceWait` is the ATB advance-wait (in ticks, a decimal magnitude) the command adds before its action runs — JUMP's 224 is the visible outlier.
- `kCommandTargetingInit` is the command's aiming byte, wrapped in `CommandTargetingInit`. It splits into three non-overlapping fields (`$E1 | $18 | $06 == $FF`), read as raw fields (`directBits()`, `initialTarget()`, `dispatchIndex()`) or by name:

  ```cpp
  auto t = ostinato::commandTargetingInit(BattleCommandId::MORPH);  // {0x18}
  t.mayTargetTheFallen();        // true  ($10)
  t.keepsTargetsThatAreGone();   // true  ($08)
  t.attackLoad();                // CommandAttackLoad::PlainHit ($06 field 0)
  ```

  The `$E1` bits are `noCharacterTargets()` ($80), `randomTarget()` ($40), `fallBackToEarlierTargets()` ($20) and `excludesTheUser()` ($01). The `$06` field says how the command loads its attack: a plain hit, the item in hand, the spell chosen, or a thrown item or tool. How aiming uses them is in [battle/targeting.md](../battle/targeting.md).

## Pair tables

Two tables pair each command with a second named value:

```cpp
struct RelicCommandSwap  { BattleCommandId from; BattleCommandId to; };
struct CommandAttackBase { BattleCommandId command; AttackId attackBase; };

inline constexpr std::array<RelicCommandSwap, 5>  kRelicCommandSwaps;
inline constexpr std::array<CommandAttackBase, 5> kCommandAttackBases;
```

- `kRelicCommandSwaps` — a relic replaces `from` with `to` (steal→capture, slot→gp rain, sketch→control, magic→x-magic, fight→jump).
- `kCommandAttackBases` — the base `AttackId` an attack-carrying command counts up from (summon→Ramuh, lore→Condemned, magitek→Fire Beam, blitz→Pummel, swdtech→Dispatch).

## Backing data / where to change

Rows live in `src/data/generated/` — `battle_cmd_prop_data.inc` (the property records, `#include`d into the array in `src/data/battle_commands.cpp`) and `battle_cmd_tables_data.inc` (the satellite tables, `#include`d at namespace scope in `battle_commands.h`). Every value is named:

```cpp
    { BattleCommandId::FIGHT, BattleCommandProperties{
        FlagSet<BattleCommandFlags>::of(BattleCommandFlags::GOGO, BattleCommandFlags::MIMIC,
                                        BattleCommandFlags::IMP, BattleCommandFlags::UNKNOWN),
        Targeting::of(TargetFlags::MANUAL, TargetFlags::INIT_SINGLE, TargetFlags::ENEMY) } },
```

To change who can use a command or how it targets by default, edit its `flags` / `targeting` builders; to retune an ATB delay, edit its `wait`; to change a relic swap, edit its `from`/`to`. A deliberate change must also update the matching entry in the fixtures under `tests/fixtures/` (`battle_cmd_prop_expected.h`, `battle_cmd_tables_expected.h`), which hold the original ROM bytes.

The ROM's command-properties and command-delay tables have 32 slots; the last two (`$1E`/`$1F`) are unused `NONE`/`MENU` padding with no command, so they are not modeled here — the fixtures still verify their raw bytes.

## What's tested

`tests/test_battle_commands.cpp` — every property record and every satellite table compared in full against its fixture (no subsets), the two padding rows verified as unused, the `GetBitPtr`-order membership on all three masks, the random pick's two tests over the cartridge's run for every byte under 128 and over the compiled run, the `CommandTargetingInit` field decode, and the accessors hand-traced to their ROM values.

## Used by

The party side of a battle's start ([battle/start.md](../battle/start.md)): `buildCommandList()` reads `kRelicCommandSwaps` and each command's targeting.

Aiming ([battle/targeting.md](../battle/targeting.md)): `initTargeting()` reads each command's aiming byte from `kCommandTargetingInit` and its targeting byte from `battleCommandProperties()`.

The player's commands ([battle/core.md](../battle/core.md)): `takePlayerActions()` adds the bases in `kCommandAttackBases` and drops the targets of the commands in `kRetargetCommands`.

The command menu ([battle/commands.md](../battle/commands.md#the-command-menu)): `refreshCommandMenu()` reads each command's Imp flag from `battleCommandProperties()`.

A party member acting on its own ([battle/commands.md](../battle/commands.md#automatic-actions)): `chooseOwnCommand()` skips a row with bit 7 and keeps the rows `confusedPickAllows()` lets through, and under the berserk rules those `berserkPickAllows()` lets through too, over `BattleState::randomPickRun`; the commands that pick their attack at random are the ones in `kRandomHandlerCommands`. Each menu command chosen takes its `commandAdvanceWait()`.
