# Engine — The cartridge's battle program

Guide for working with the shipped game's own battle program on a machine hosting the player's cartridge. Read this if you want to run a battle on the cartridge beside the port's, change how the port's state is laid into the cartridge's memory, add a graphics call the cartridge's battle program makes, or read something out of a battle the cartridge is running.

## What this area is

The game binary is the port's C++. A few things the shipped game does depend on bytes the battle program finds wherever an index past one of its tables lands, and for those the port runs the cartridge's own battle program instead of writing it again ([../battle/handed-to-the-cartridge.md](../battle/handed-to-the-cartridge.md)). This library is that program's host: a SNES machine from the engine with the player's cartridge on it, the battle entered as the field enters it, every call the battle makes to the graphics program answered as the graphics program answers it, the port's battle laid into its memory, and what it leaves read back out. The test tools use the same library to hold the port up against the cartridge routine by routine and battle by battle ([`tools/damage-trace/README.md`](../../../tools/damage-trace/README.md)).

Everything lives in `src/cartridge/`, namespace `ostinato::cartridge`, built as the library `ostinato-cartridge`, which the game links. Its cells headers hold `$7E:xxxx` addresses in namespace `cartridge::cells`, and `cartridge/routines.h` the routines' addresses in namespace `cartridge::routines`. The library runs the US cartridges' code; a routine or table not where the US cartridges hold it is refused when the machine is built.

## Index

| File | Covers |
|---|---|
| [machine.md](machine.md) | `Machine`: the image hosted, started to the reset code and parked, the routines bound, the checks an image is held to, the escapes and the hooks they hand on to, the parked state. |
| [frames.md](frames.md) | `FieldStack`: a battle run on the field's stack, a step at a time; a graphics call parked and resumed; a routine run on the frame its callers give it; the frame interrupt's frame below a wait; the status every call is made in; the waits the console crashes at. |
| [laying.md](laying.md) | `StateLayer`, `CellWriter` and `MachineCells`: the port's battle laid into the cartridge's cells; the lists' slots and positions taken from the machine's own; what the state leaves out kept as the machine holds it; `ScriptPlaces`, where each monster script step lies. |
| [battle.md](battle.md) | `Battle`: the graphics program's answers — the opening, the loop's frame wait, a wrap-up's wait, a script, the celebration — and their two drivers, a `FrameSource` inside the call or a host a frame at a time; `Frame`, `FrameSource`, `BattleHooks`; the course a battle settles on. |
| [battle-run.md](battle-run.md) | `BattleRun`: the cartridge's battle program kept running beside the port's battle a host frame at a time, the port's state laid at every loop frame wait, shown from a jump past a table; its requests, its view, its course and its result. |
| [reading.md](reading.md) | What a running battle is read back as: the requests a graphics call asks for, a battle script, the picture's view, the party's looks and place, the bytes past the records, what the game keeps; and the cells another program left, with the writer of every cell of work RAM and the cells a landing past a table reads. |
