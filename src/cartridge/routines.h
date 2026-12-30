// The cartridge's battle routines: each routine's address and the calls that return to it, the opening bytes an
// image is checked by, and the frame the battle program calls them in, in namespace routines. A file that names them says
// `using namespace routines;` inside ostinato::cartridge.
#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>

#include "battle/past_a_table.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/graphics_commands.h"

namespace ostinato::cartridge::routines {

inline constexpr std::uint32_t kCalcMagicDmg = 0xC22B69;
inline constexpr std::uint32_t kCalcDmg = 0xC22B9D;
inline constexpr std::uint32_t kRelicDmgEffect = 0xC20D4A;
inline constexpr std::uint32_t kApplyDmgMult = 0xC2370B;
inline constexpr std::uint32_t kCalcTargetDmg = 0xC20B83;
inline constexpr std::uint32_t kApplyAndShowDmg = 0xC262EF;
inline constexpr std::uint32_t kCalcReflectDmg = 0xC23483;
inline constexpr std::uint32_t kUpdateStatus = 0xC24391;
inline constexpr std::uint32_t kMagicStatusEffect = 0xC24406;
inline constexpr std::uint32_t kDoAttackerEffect = 0xC23E7D;
inline constexpr std::uint32_t kDoTargetEffect = 0xC2387E;
inline constexpr std::uint32_t kInitGfxParams = 0xC257C2;
inline constexpr std::uint32_t kCoverEffect = 0xC2123B;
inline constexpr std::uint32_t kLearnGenjuMagic = 0xC2602A;
inline constexpr std::uint32_t kDoLevelUp = 0xC260C2;
inline constexpr std::uint32_t kCheckAiTarget = 0xC21F25;
inline constexpr std::uint32_t kInitAi = 0xC22D71;
inline constexpr std::uint32_t kExecMonsterAction = 0xC202DC;
inline constexpr std::uint32_t kExecAiRetal = 0xC24BF4;
// The attack frame: an attack aimed at its own attacker, and every attack of a command.
inline constexpr std::uint32_t kExecSelfAttack = 0xC23167;
inline constexpr std::uint32_t kExecAttack = 0xC2317B;
// The three commands only a script queues: a variable changed, a switch changed, an effect.
inline constexpr std::array<std::uint32_t, 3> kAiCommands{0xC21DFA, 0xC21E1A, 0xC21E5E};
// Four of the battle's own actions: damage over time (Cmd_22), a spell with no caster (Cmd_26), status
// timers running out (Cmd_29) and Seize's drain (Cmd_2d).
inline constexpr std::array<std::uint32_t, 4> kOwnActions{0xC2500B, 0xC24F5F, 0xC25161, 0xC251B2};
// The player's records taken in (GetPlayerAction, battle/battle_main.asm:12620-12653), which the battle's
// clock runs first on every frame it is called (UpdateBattleTime :2671); and a command's advance wait and
// aim as it is chosen by anything but the menu (CalcCmdDelay :614-647).
inline constexpr std::uint32_t kGetPlayerAction = 0xC24D1F;
inline constexpr std::uint32_t kCalcCmdDelay = 0xC203E4;
// The equipment refresh the loop's head makes for every party slot whose flag is set (UpdateCharProp
// :5595-5631); a party member's command rows enabled or grayed (UpdateCmdList :13560-13617); and a party
// member's spells, esper and lores enabled or grayed (UpdateEnabledMagic :14362-14397).
inline constexpr std::uint32_t kUpdateCharProp = 0xC22095;
inline constexpr std::uint32_t kUpdateCmdList = 0xC2527D;
inline constexpr std::uint32_t kUpdateEnabledMagic = 0xC25763;
// The calls each AI routine returns to as the battle program makes them: loading a monster's
// properties calls InitAI, taking a turn calls ExecMonsterAction, making a counterattack calls
// ExecAIRetal, and running a command calls the command's routine through its table.
inline constexpr std::uint32_t kInitAiCall = 0xC22C3A;
inline constexpr std::uint32_t kExecMonsterActionCall = 0xC20139;
inline constexpr std::uint32_t kExecAiRetalCall = 0xC24B97;
inline constexpr std::uint32_t kCommandCall = 0xC213FE;
// The other calls the trace follows them from: a scripted battle seating a party member with a script
// calls InitAI; a party member with a script whose gauge fills reaches ExecMonsterAction with a jump
// from QueueAction, so the turn returns to QueueAction's caller.
inline constexpr std::uint32_t kSeatedInitAiCall = 0xC2303E;
inline constexpr std::uint32_t kQueuedTurnJump = 0xC2034F;
inline constexpr std::uint32_t kQueueActionCall = 0xC2219E;
// A win's rewards: the experience added, the spells equipment teaches, the levels reached, the
// abilities a level teaches and the rages learned.
inline constexpr std::uint32_t kAddExp = 0xC26235;
inline constexpr std::uint32_t kLearnItemMagic = 0xC25FEF;
inline constexpr std::uint32_t kCheckLevelUp = 0xC2606D;
inline constexpr std::uint32_t kLearnAbilities = 0xC261B6;
inline constexpr std::uint32_t kLearnRage = 0xC24A07;
// The battle program's call to the graphics program (ExecBtlGfx), the graphics program's entry for it
// (ExecBtlGfx_ext, which a JSL enters) and its table of commands (BtlGfxTbl, a word per command, each
// the handler's address in the graphics program's bank; each handler ends with an RTL).
// The battle's end as every ending but two begins it (_c24903), and the title program's laying out
// over work RAM at $7E:5000 (DecompCutsceneProg, in the battle program's bank).
inline constexpr std::uint32_t kWrapUp = 0xC24903;
// The win (WinBattle), the loss (LoseBattle) and what the game keeps (UpdateSRAM).
inline constexpr std::uint32_t kWinBattle = 0xC25D57;
inline constexpr std::uint32_t kLoseBattle = 0xC25FCA;
inline constexpr std::uint32_t kUpdateSram = 0xC24936;
// The calls that reach them from the loop, whose returns lie on the frame each ending runs on: the loop's `jsr CheckBattleEnd` (battle_main.asm:113); the end check's
// `jsr WinBattle` (:11960) and `jsr LoseBattle` (:11921), and BattleEnd_04's `jsr _c24903` (:11984), which the
// end check reaches with no call; and WinBattle's and LoseBattle's own calls of the wrap-up (:15296, :15592).
inline constexpr std::uint32_t kBattleLoopEndCheckCall = 0xC20081;
inline constexpr std::uint32_t kWinBattleCall = 0xC2488C;
inline constexpr std::uint32_t kLoseBattleCall = 0xC2482E;
inline constexpr std::uint32_t kBattleEnd04WrapUpCall = 0xC248A1;
inline constexpr std::uint32_t kWinBattleWrapUpCall = 0xC25D71;
inline constexpr std::uint32_t kLoseBattleWrapUpCall = 0xC25FD0;
// Where the end check decides how the battle ends (CheckBattleEnd, battle/battle_main.asm:11891-11964), each the
// first byte of the instruction that commits to one ending: the five special endings' entries the end-of-battle
// event jumps to (BattleEnd_01 :11972, _02 :12023, _03 :12042, _05 :12034; _04 is kBattleEnd04WrapUpCall, and _06
// restarts the battle program without ending it); the timer's mark (`tsb $3ebc`, :11903) and Zone Eater's
// (`lda #$80`, :11913); and the loss's and the win's calls above. The end check reaches them in one order and only
// the first reached is the battle's ending: _01 runs on into _04, _02 into _05, and the timer's and Zone Eater's
// marks branch to _04.
inline constexpr std::uint32_t kBattleEnd01 = 0xC24897;
inline constexpr std::uint32_t kBattleEnd02 = 0xC248E0;
inline constexpr std::uint32_t kBattleEnd03 = 0xC248F0;
inline constexpr std::uint32_t kBattleEnd05 = 0xC248EB;
inline constexpr std::uint32_t kTimerEndsTheBattle = 0xC24802;
inline constexpr std::uint32_t kZoneEaterEndsTheBattle = 0xC2481B;
inline constexpr const char* kBattleEnd01Key = "the end check: ran out of time";
inline constexpr const char* kBattleEnd02Key = "the end check: Gau leapt";
inline constexpr const char* kBattleEnd03Key = "the end check: Banon fell";
inline constexpr const char* kBattleEnd04Key = "the end check: end now";
inline constexpr const char* kBattleEnd05Key = "the end check: rages learned";
inline constexpr const char* kTimerEndsTheBattleKey = "the end check: the timer ran out";
inline constexpr const char* kZoneEaterEndsTheBattleKey = "the end check: eaten by Zone Eater";
inline constexpr const char* kLoseBattleCallKey = "the end check: the loss";
inline constexpr const char* kWinBattleCallKey = "the end check: the win";
// Where the three ending checks end (kReturnLandings): the write-back's first instruction, which the end check's
// path reaches after each of the three returns.
inline constexpr const char* kEndCheckAtTheWriteBackKey = "the end check at the write-back";
inline constexpr std::uint32_t kDecompCutsceneProg = 0xC26828;
inline constexpr std::uint32_t kExecBtlGfx = 0xC26411;
inline constexpr std::uint32_t kExecBtlGfxExt = 0xC10000;
// The battle program's entry for the field (Battle_ext, `jmp BattleMain`) and BattleMain itself.
inline constexpr std::uint32_t kBattleExt = 0xC20000;
inline constexpr std::uint32_t kBattleMain = 0xC2000C;
// A whole battle driven a loop step at a time: the start's two routines as BattleMain calls them
// (battle/battle_main.asm:61, :64), the loop's head (BattleLoop :67-68) called once per step and ended
// when the step comes back round to it, and TerminateBattle's `plp` (:153), where the last step ends when the
// battle's close call (graphics command $09) was made at the loop's own depth. The graphics program calls the battle's clock through its entry
// for it (UpdateBattleTime_ext :42-43, a JSL, returning by RTL).
inline constexpr std::uint32_t kInitRam = 0xC2261E;
inline constexpr std::uint32_t kInitBattle = 0xC223ED;
inline constexpr std::uint32_t kBattleLoop = 0xC20019;
// A battler's advance wait ending (_gaugefull, battle/battle_main.asm:5731-5790), entered from the loop by a
// jump with the battler in X; it leaves by jumping back to the loop's head.
inline constexpr std::uint32_t kGaugeFull = 0xC22188;
// The loop's frame wait (`lda #$01` before `jsr ExecBtlGfx`, :72-73): the next graphics call is the step's
// frame wait, the point a step's cells are read at.
inline constexpr std::uint32_t kLoopFrameWait = 0xC20023;
inline constexpr const char* kLoopFrameWaitKey = "the loop's frame wait";
// The stack pointer the graphics program waits for the frame at when the loop calls it there: the loop's ten
// bytes, its `jsr ExecBtlGfx` return, ExecBtlGfx's narrow X and Y, status and long return (:16369-16383) and
// BtlGfx_01's two wide index registers and `jsr WaitVblank` (btlgfx_main.asm:393-395) below the field's stack top.
// Measured on the real machine.
inline constexpr std::uint16_t kLoopsFrameWaitStackPointer = 0x15E7;
// The calls whose returns lie on the frames the loop's routines run on below the loop's own, each the address of its first byte, and where each routine's return lands
// (kReturnLandings):
// - a command's body and the command rows and spells worked out after it: ExecAction's `jsr ExecCmd` (:267), below
//   its `pea BattleLoop-1` (:197) and above ExecCmd's `phx` and `php` (:3091-3092); ExecCmd's `jsr AfterAction2`
//   (:3124); and AfterAction2's `jsr UpdateCmdList` (:1360) and `jsr UpdateEnabledMagic` (:1344), whose returns
//   land on the `asl $3204,x` after each (:1361, :1345);
// - the player's records taken in: the loop's `jsr ExecBtlGfx` (:73), ExecBtlGfx's `jsl ExecBtlGfx_ext`
//   (:16383) below its `phx`, `phy` and `php` (:16370-16372), BtlGfx_01's `jsl UpdateBattleTime_ext`
//   (btlgfx_main.asm:406) below its two wide index registers (:393-394), and UpdateBattleTime's
//   `jsr GetPlayerAction` (:2671) below its `php` (:2669), whose return lands on `lda $2f41` (:2672);
// - a command's advance wait: a party member's from QueueAction's routines, `jsr CalcCmdDelay` (:567) or, for
//   Rage, Dance and Magitek, (:607), each landing on the `jmp CreateNormalAction` after it (:568, :608); a
//   monster's from its script, ExecMonsterAction's `jsr ExecAI` (:457), ExecAI's `jsr ExecAICmd` (:4224) below
//   its `phx` and `php` (:4216-4217) and the script command's `jsr CalcCmdDelay` (:4442), landing on the
//   `jsr CreateDefaultAction` after it (:4443).
inline constexpr std::uint32_t kExecActionCommandCall = 0xC201A0;
inline constexpr std::uint32_t kExecCmdAfterActionCall = 0xC2141D;
inline constexpr std::uint32_t kAfterAction2CommandListCall = 0xC20895;
inline constexpr std::uint32_t kAfterTheCommandList = 0xC20898;
inline constexpr const char* kAfterTheCommandListKey = "AfterAction2 after the command list";
inline constexpr std::uint32_t kAfterAction2EnabledMagicCall = 0xC2086C;
inline constexpr std::uint32_t kAfterTheEnabledMagic = 0xC2086F;
inline constexpr const char* kAfterTheEnabledMagicKey = "AfterAction2 after the enabled magic";
inline constexpr std::uint32_t kLoopFrameWaitCall = 0xC20025;
inline constexpr std::uint32_t kExecBtlGfxExtCall = 0xC26425;
inline constexpr std::uint32_t kBtlGfx01ClockCall = 0xC1021F;
// The frame's work at the loop's frame wait, run on the loop's frame: BtlGfx_01's
// `jsr _c12f79` (btlgfx_main.asm:398), whose return lands on its `jsr _c102ca` (:399), and its call of the clock
// (kBtlGfx01ClockCall, :406), whose return lands on its `ply` (:407). Each exit stands before the graphics program
// goes on to the menus, the status window and the death fade.
inline constexpr std::uint32_t kRefreshALookCall = 0xC10206;
inline constexpr std::uint32_t kBtlGfx01AfterTheLooks = 0xC10209;
inline constexpr const char* kBtlGfx01AfterTheLooksKey = "BtlGfx_01 after the look refresh";
inline constexpr std::uint32_t kBtlGfx01AfterTheClock = 0xC10223;
inline constexpr const char* kBtlGfx01AfterTheClockKey = "BtlGfx_01 after the clock";
// The calls whose returns a menu opening leaves on the stack (BtlGfx_02 :463-486): its `jsr _c10286` (:481) and
// _c10286's second `jsr _c102b2` (:513), whose return's high byte stands at $15DB when the clock opens the menu on
// the loop's frame; and RandA's `jsr MultAB` (battle_main.asm:12399), whose return a run roll leaves there.
inline constexpr std::uint32_t kBtlGfx02MenuQueueCall = 0xC10279;
inline constexpr std::uint32_t kMenuQueueUpdateSlotCall = 0xC102A9;
inline constexpr std::uint32_t kRandAMultAbCall = 0xC24B73;
inline constexpr std::uint32_t kUpdateBattleTimeIntakeCall = 0xC2111E;
inline constexpr std::uint32_t kAfterTheIntake = 0xC21121;
inline constexpr const char* kAfterTheIntakeKey = "UpdateBattleTime after the intake";
inline constexpr std::uint32_t kQueueActionDelayCall = 0xC203B3;
inline constexpr std::uint32_t kAfterTheMembersDelay = 0xC203B6;
inline constexpr const char* kAfterTheMembersDelayKey = "a member's action after its delay";
inline constexpr std::uint32_t kQueueActionRandomDelayCall = 0xC203DE;
inline constexpr std::uint32_t kAfterTheRandomDelay = 0xC203E1;
inline constexpr const char* kAfterTheRandomDelayKey = "a random action after its delay";
inline constexpr std::uint32_t kExecMonsterActionAiCall = 0xC202F1;
inline constexpr std::uint32_t kExecAiCommandCall = 0xC21A3D;
inline constexpr std::uint32_t kAiCommandDelayCall = 0xC21B3E;
inline constexpr std::uint32_t kAfterTheScriptsDelay = 0xC21B41;
inline constexpr const char* kAfterTheScriptsDelayKey = "a script's command after its delay";
// ExecCmd's `sta $3417` (:3115), the second instruction after a command body's return: the first, `lda #$ff` at
// $C21401 (:3114), is where the trace's three scripted commands return (trace_log.h) and loads a register alone;
// the store writes a cell, so the exit stands at it before it runs.
inline constexpr std::uint32_t kExecCmdAfterTheBody = 0xC21403;
inline constexpr const char* kAfterTheCommandBodyKey = "ExecCmd after the body";
// The loop's `jsr UpdateCharProp` (:74), five bytes past kLoopFrameWait — its two instructions, `lda #$01` of
// two bytes and `jsr ExecBtlGfx` of three — where the regions parser places BATTLE_LOOP_UPDATE_CHAR_PROP_CALL
// (src/data/generated/rom_regions_data.inc); and the instruction after the call's three bytes (`lda $3a58`,
// :75), where the refresh's `rts` lands.
inline constexpr std::uint32_t kBattleLoopRefreshCall = 0xC20028;
inline constexpr std::uint32_t kBattleLoopAfterTheRefresh = 0xC2002B;
inline constexpr const char* kLoopAfterTheRefreshKey = "the loop after the refresh";
inline constexpr std::uint32_t kTerminateBattleReturn = 0xC200CA;
inline constexpr std::uint32_t kUpdateBattleTimeExt = 0xC20003;
inline constexpr const char* kLoopHeadKey = "the loop's head";
inline constexpr const char* kBattleClosedKey = "the battle closed";
// The field's call of the battle, which a battle run whole is entered by, on the field's stack as the
// shipped game runs it: FieldMain's `jsr ExecBattle` (field/reset.asm:127), whose return is the top of
// the field's stack; ExecBattle after the field routines it calls first (field/battle.asm:71, `ldx $0803`),
// whose own pushes of the status, data bank and direct page and whose `jsl Battle_ext` (:77-80) lay the
// rest of the frame the battle runs below; and BattleMain's first instruction, where the field's part ends.
inline constexpr std::uint32_t kExecBattleCall = 0xC00113;
inline constexpr std::uint32_t kExecBattleAfterItsCalls = 0xC0C14A;
inline constexpr std::uint32_t kExecBattleBattleCall = 0xC0C15E;
// The top of the field's stack: Reset seats the stack pointer there (field/reset.asm:17-18).
inline constexpr std::uint16_t kFieldStackTop = 0x15FF;
// The status ExecBattle reaches :71 with: PushCharFlags returns from its last compare (`cpy #$0010`,
// field/obj.asm:3666-3668) with the carry and zero bits set, the accumulator narrow and the index registers
// wide (:3664), after DisableInterrupts turned interrupts off (field/reset.asm:503). ExecBattle's loads at
// :71-75 then set the zero and negative bits from the party's z-level before its `php`.
inline constexpr std::uint8_t kFieldCallStatus = 0x27;
// The field's data bank and direct page, both zero from Reset (field/reset.asm:19-24).
inline constexpr std::uint8_t kFieldDataBank = 0x00;
inline constexpr std::uint16_t kFieldDirectPage = 0x0000;
// The field's object holding the party, whose facing ExecBattle copies aside (:71-74): the first object, so the
// read lands in work RAM.
inline constexpr std::uint32_t kFieldPartyObject = cells::kWorkRam + 0x0803;
// The second instruction of the loop's head (`lda $3402`, :69), where a step resumed on the field's
// stack puts back the three bytes its entry stood on.
inline constexpr std::uint32_t kBattleLoopAfterItsFirst = kBattleLoop + 2;
inline constexpr const char* kFieldCallKey = "the field calls the battle";
inline constexpr const char* kFieldCodeEnteredKey = "the field's code entered";
inline constexpr const char* kBattleProgramBeginsKey = "the battle program begins";
inline constexpr const char* kLoopResumedKey = "the loop resumed on the field's stack";
// ExecBtlGfx's instruction after its long call of the graphics program (`plp; ply; plx; rts`, :16384-16387), where a
// graphics call parked on the field's stack and resumed goes on: its status and index registers restored from what
// ExecBtlGfx pushed, its accumulator the call's.
inline constexpr std::uint32_t kExecBtlGfxAfterItsCall = 0xC26429;
inline constexpr const char* kCallResumedKey = "a graphics call resumed on the field's stack";
// CreateAction's copy of the targets being made into the new action's slot: `lda $b8` with the
// accumulator wide, then `sta $3520,y` (:12957-12961), between the labels @4eec and @4f08.
inline constexpr std::uint32_t kCreateActionTargetsCopy = 0xC24F00;
inline constexpr const char* kTargetsCopyKey = "CreateAction's copy of the targets";
// Magic's `lda #$20; tsb $11a4` after it queues the battle event $06 (Cmd_02 :3671-3672), between the
// labels @1741 and _175f: the tsb's read of $11A4 is the next one.
inline constexpr std::uint32_t kMagicEventUndodgeable = 0xC2175A;
inline constexpr const char* kMagicEventUndodgeableKey = "Magic's undodgeable bit after its battle event";
// Where the battle program jumps through a table of routines by an index it takes from a cell, so that an index
// past the table's end lands in the middle of other code: the instruction that takes the index (`tax`) and the
// jump right after it.
//   - A level up's esper bonus (DoLevelUp :15782-15786): the bonus byte of the leveled record's esper, read from
//     the esper's row of the esper table, doubled; the table of bonuses (GenjuBonusTbl :15842-15859) holds
//     seventeen. The level-up loop names the slot being leveled at $2F38 before it checks the record (:15426-15428).
//   - A command run (ExecCmd :3110-3113), and a command an attack is run as (_c21554 :3323-3328): the command at
//     $B5 doubled in the narrow index register; the table of commands (CmdTbl :4157-4209) holds fifty-two. A
//     party member's random pick queues any command its two tests let through (RandCharAction :692-703), so a
//     pick of $34-$7F reaches this jump.
inline constexpr std::uint32_t kLevelUpBonusIndex = 0xC260F0;
inline constexpr std::uint32_t kCommandIndex = kCommandCall - 1;
inline constexpr std::uint32_t kAttacksCommandIndex = 0xC2155C;
using battle::kCommandTableRows;
using battle::kLevelUpBonuses;
// The esper table (GenjuProp): eleven bytes a row, the level-up bonus the last.
inline constexpr std::uint32_t kEsperTable = 0xD86E00;
inline constexpr std::uint32_t kEsperRowBytes = 11;
inline constexpr std::uint32_t kEsperBonusByte = 10;
// Where the two dispatches taken by a `jsr` return to: DoLevelUp's `plx` after its bonus (:15787) and ExecCmd's
// `lda #$ff` after the command's body (:3114), each past the index's `tax` and the three-byte `jsr`. The attack's
// command is taken by a `jmp` (_c21554 :3328), which pushes no return of its own.
inline constexpr std::uint32_t kLevelUpBonusDispatchReturn = kLevelUpBonusIndex + 4;
inline constexpr std::uint32_t kCommandDispatchReturn = kCommandCall + 3;
inline constexpr const char* kLevelUpBonusDispatchReturnKey = "a level up's bonus dispatch returned to";
// Where a BRK or a COP lands: both native vectors hold $FFFF (header.asm's reserved bytes at $FFE4-$FFE7), the last
// byte of bank $00, which the cartridge's first bank answers.
inline constexpr std::uint32_t kBreakLanding = 0xC0FFFF;
inline constexpr const char* kBreakLandingKey = "a BRK or a COP taken";
inline constexpr const char* kLevelUpBonusIndexKey = "a level up's bonus taken as an index";
inline constexpr const char* kCommandIndexKey = "a command taken as an index";
inline constexpr const char* kAttacksCommandIndexKey = "an attack's command taken as an index";
inline constexpr std::uint32_t kGraphicsCommandTable = 0xC10008;
inline constexpr std::uint32_t kGraphicsProgramBank = 0xC10000;
// The graphics program's routines for the party's sheets, looks and place in the scene (btlgfx/btlgfx_main.asm):
// the four sheets loaded (InitCharGfxMain :8203-8475), one frame of the vanish fade (UpdateCharPal :6440-6523),
// one party slot's look refreshed (_c12f79 :6699-6785), the party's HP, MP and statuses copied for the graphics
// program (_c10df3 :1910-1962), the scene set up from the scripted setup and the party seated — the slot shown
// as an enemy, the slots shown in the party, the cast's places, each block's place flag and the song (scene_init,
// _c2bd43 :41239-41362, called long and returning long) — and the HUD's lines and the slots with graphics worked
// out from them (InitCharMenuOrder :2075-2127). On this cartridge the first three lie three bytes before the
// listing's addresses for them and the last three at the listing's.
inline constexpr std::uint32_t kInitCharGfxMain = 0xC13ABB;
inline constexpr std::uint32_t kUpdateCharPal = 0xC12DD0;
inline constexpr std::uint32_t kRefreshALook = 0xC12F76;
inline constexpr std::uint32_t kCopyStatusesForGraphics = 0xC10DF3;
inline constexpr std::uint32_t kSceneInit = 0xC2BD43;
inline constexpr std::uint32_t kInitCharMenuOrder = 0xC10F1F;
// The sound program's entry (ExecSound_ext, sound/sound_main.asm:81-82), called long with the command in $1300,
// the song in $1301 and the volume in $1302; scene_init calls it twice. It returns long, its last act the command
// cell zeroed (Exit :288-299).
inline constexpr std::uint32_t kExecSoundExt = 0xC50004;
inline constexpr std::uint16_t kSoundCommandCell = 0x1300;
inline constexpr std::uint16_t kSoundSongCell = 0x1301;
inline constexpr std::uint16_t kSoundVolumeCell = 0x1302;
inline constexpr const char* kSoundKey = "sound";
// Where each command's handler sits on the US cartridges (BtlGfx_00 to BtlGfx_0d); the table must
// point at them.
inline constexpr std::array<std::uint16_t, 14> kGraphicsCommandHandlers{{
    0x01EC, 0x01FB, 0x0257, 0x024C, 0x950F, 0x01CC, 0x0197, 0x0170, 0x0117, 0x00AF, 0x00AB, 0x0171, 0x002D, 0x0024,
}};
// The graphics commands a battle's run acts on (cartridge/graphics_commands.h): the opening, one frame, the
// script, the celebration, the final battle's scroll and the battle closed; the two that keep the items obtained,
// which run as the cartridge holds them; and the one that answers the menu queue's position, which the battle
// program never asks for.
using graphics::kAddItemObtained;
using graphics::kCloseBattle;
using graphics::kMenuQueuePosition;
using graphics::kMergeItemsObtained;
using graphics::kOneFrame;
using graphics::kOpenBattleScene;
using graphics::kOpenMenu;
using graphics::kScrollFinalBattle;
using graphics::kVictory;
inline constexpr const char* kGraphicsKey = "graphics";
// A script's target test, the condition that names a target and the first step of six others.
inline constexpr std::uint32_t kAiTargetTest = 0xC21D34;
// The table of a script's condition routines (AICondTbl), a word per condition in the game's
// numbering, each the routine's address in the battle program's bank.
inline constexpr std::uint32_t kAiConditionTable = 0xC21D55;
inline constexpr std::uint32_t kBattleProgramBank = 0xC20000;
// The table of the commands' bodies (CmdTbl, battle/battle_main.asm:4157-4209), a word per command, each the
// body's address in the battle program's bank; the command call (kCommandCall) jumps through it.
inline constexpr std::uint32_t kCommandTable = 0xC219C7;
// Where each body of the commands $00 to $1E sits (Cmd_00 to Cmd_1e); the table must point at them. Magic
// and X-Magic share one body, so do Lore and Magitek, and Mimic's is the body that does nothing.
inline constexpr std::array<std::uint16_t, 31> kCommandBodies{{
    0x15C8, 0x1897, 0x1741, 0x1936, 0x1927, 0x1591, 0x1610, 0x1847, 0x188D, 0x1885, 0x159D,
    0x195B, 0x175F, 0x151F, 0x1976, 0x1726, 0x1560, 0x199D, 0x151E, 0x177D, 0x194C, 0x196A,
    0x17F6, 0x1741, 0x1907, 0x1763, 0x171E, 0x171A, 0x17E5, 0x175F, 0x19B2,
}};
// Where each condition's routine sits (AICond_00 to AICond_1c); the table must point at them.
inline constexpr std::array<std::uint16_t, 29> kAiConditionRoutines{{
    0x1D2C, 0x1C40, 0x1C3F, 0x1C3B, 0x1C5E, 0x1C70, 0x1BB7, 0x1BC8, 0x1BD7, 0x1C26,
    0x1D2C, 0x1C86, 0x1C9C, 0x1C90, 0x1CC6, 0x1CBA, 0x1CCC, 0x1CDC, 0x1CE4, 0x1CFA,
    0x1CA2, 0x1CB4, 0x1C7F, 0x1D34, 0x1D0D, 0x1CD2, 0x1C2C, 0x1D16, 0x1D22,
}};

// `Reset` (field/reset.asm), where the reset vector's `jml` lands after `clc; xce`
// (field/header.asm): the first instruction the game runs in native mode.
inline constexpr std::uint32_t kReset = 0xC00019;

// The machine is advanced a microsecond at a time until the reset escape fires, so it is parked
// within an instruction or two of it; the whole start takes a few microseconds, and this many steps
// is far more than enough before the start is called a failure.
inline constexpr std::chrono::nanoseconds kStartStep{1'000};
inline constexpr int kStartStepsAllowed = 100'000;

inline constexpr const char* kResetKey = "reset";

// The reset vector's code (`JmpReset`, field/header.asm:16-22: `sei; clc; xce; jml Reset`), which a landing past a
// table that reaches it runs into Reset again: a battle run on the machine that reaches it ends in the console's reset.
inline constexpr std::uint32_t kJmpReset = 0xC0FF00;
inline constexpr const char* kJmpResetKey = "the reset vector reached";

struct RoutineOpening {
    const char* name;
    std::uint32_t at;
    std::array<std::uint8_t, 5> bytes;
    std::size_t length;
};
// Each routine's first instruction, as the cartridge holds it.
inline constexpr std::array<RoutineOpening, 121> kOpenings{{
    {"FieldMain's call of ExecBattle", kExecBattleCall, {0x20, 0x3E, 0xC1, 0x4C, 0x7F}, 5},  // jsr ExecBattle; jmp
    {"ExecBattle after its calls", kExecBattleAfterItsCalls, {0xAE, 0x03, 0x08, 0x8E, 0xA6}, 5},  // ldx $0803; stx
    {"ExecBattle's call of the battle", kExecBattleBattleCall, {0x22, 0x00, 0x00, 0xC2, 0x2B}, 5},  // jsl Battle_ext; pld
    {"Battle_ext", kBattleExt, {0x4C, 0x0C, 0x00, 0x00}, 3},                         // jmp BattleMain
    {"BattleMain", kBattleMain, {0x08, 0xE2, 0x30, 0x00}, 3},                        // php; shortai
    {"InitRAM", kInitRam, {0x7B, 0xA2, 0x5F, 0x9D}, 4},                              // tdc; ldx #$5f; sta
    {"InitBattle", kInitBattle, {0x08, 0xC2, 0x30, 0xA2}, 4},                        // php; longai; ldx
    {"BattleLoop", kBattleLoop, {0xE6, 0xBE, 0xAD, 0x02}, 4},                        // inc $be; lda $3402
    {"_gaugefull", kGaugeFull, {0xA9, 0x80, 0x20, 0xAB, 0x5B}, 5},                    // lda #$80; jsr SetFlag1
    {"the loop's frame wait", kLoopFrameWait, {0xA9, 0x01, 0x20, 0x11}, 4},          // lda #$01; jsr ExecBtlGfx
    {"TerminateBattle's return", kTerminateBattleReturn, {0x28, 0x6B, 0x00, 0x00}, 2},  // plp; rtl
    {"UpdateBattleTime_ext", kUpdateBattleTimeExt, {0x4C, 0x1B, 0x11, 0x00}, 3},     // jmp UpdateBattleTime
    {"CreateAction's copy of the targets", kCreateActionTargetsCopy, {0xA5, 0xB8, 0x99, 0x20, 0x35}, 5},  // lda $b8; sta $3520,y
    {"Magic's undodgeable bit after its battle event", kMagicEventUndodgeable, {0xA9, 0x20, 0x0C, 0xA4, 0x11}, 5},  // lda #$20; tsb $11a4
    {"CalcMagicDmg", kCalcMagicDmg, {0xAD, 0xAF, 0x11, 0x00}, 3},    // lda $11af
    {"CalcDmg", kCalcDmg, {0xAD, 0xA2, 0x11, 0x00}, 3},              // lda $11a2
    {"RelicDmgEffect", kRelicDmgEffect, {0x08, 0xAD, 0xA4, 0x11}, 4},  // php; lda $11a4
    {"ApplyDmgMult", kApplyDmgMult, {0x5A, 0xA4, 0xBC, 0x00}, 3},    // phy; ldy $bc
    {"CalcTargetDmg", kCalcTargetDmg, {0x08, 0xE2, 0x20, 0xAD}, 4},  // php; sep #$20; lda $11a6
    {"the apply-and-show routine", kApplyAndShowDmg, {0xDA, 0x5A, 0x64, 0xF0}, 4},  // phx; phy; stz $f0
    {"CalcReflectDmg", kCalcReflectDmg, {0xDA, 0x48, 0x20, 0x00}, 3},                // phx; pha; jsr
    {"UpdateStatus", kUpdateStatus, {0xDA, 0x08, 0xC2, 0x20}, 4},                    // phx; php; rep #$20
    {"MagicStatusEffect", kMagicStatusEffect, {0x08, 0xC2, 0x20, 0xB9}, 4},          // php; rep #$20; lda $3ee4,y
    {"DoAttackerEffect", kDoAttackerEffect, {0xDA, 0x08, 0xE2, 0x30}, 4},            // phx; php; sep #$30
    {"DoTargetEffect", kDoTargetEffect, {0xDA, 0x5A, 0x08, 0xE2}, 4},                // phx; phy; php; sep
    {"InitGfxParams", kInitGfxParams, {0x08, 0xE2, 0x30, 0x64}, 4},                  // php; sep #$30; stz $a0
    {"CoverEffect", kCoverEffect, {0xDA, 0x08, 0xA5, 0xB2}, 4},                      // phx; php; lda $b2
    {"LearnGenjuMagic", kLearnGenjuMagic, {0xDA, 0x20, 0x93, 0x62}, 4},              // phx; jsr GetGenjuPropPtr
    {"DoLevelUp", kDoLevelUp, {0x08, 0xFE, 0x08, 0x16}, 4},                          // php; inc $1608,x
    {"CheckAITarget", kCheckAiTarget, {0xDA, 0x5A, 0x48, 0x64}, 4},                  // phx; phy; pha; stz $b8
    {"the AI's target test", kAiTargetTest, {0xAD, 0x2E, 0x3A, 0x48}, 4},            // lda $3a2e; pha
    // The test's clearing of its targets for the monster itself, the same byte twice.
    {"the AI's target test's clear", kAiTargetTest + 0x1B, {0x64, 0xFC, 0x64, 0xFC}, 4},  // stz $fc; stz $fc
    {"InitAI", kInitAi, {0xDA, 0x48, 0x08, 0xC2}, 4},                                // phx; pha; php; rep
    {"ExecMonsterAction", kExecMonsterAction, {0xC2, 0x20, 0x9C, 0x98}, 4},          // rep #$20; stz $3a98
    {"ExecAIRetal", kExecAiRetal, {0x08, 0xC2, 0x20, 0x9C}, 4},                      // php; rep #$20; stz
    {"Cmd_2e", kAiCommands[0], {0xA6, 0xB6, 0x20, 0x45}, 4},                         // ldx $b6; jsr GetBattleVar
    {"Cmd_2f", kAiCommands[1], {0xA6, 0xB9, 0x20, 0x57}, 4},                         // ldx $b9; jsr _c21e57
    {"Cmd_30", kAiCommands[2], {0xA5, 0xB6, 0x0A, 0xAA}, 4},                         // lda $b6; asl; tax
    {"Cmd_22", kOwnActions[0], {0xAD, 0x77, 0x3A, 0xF0}, 4},                         // lda $3a77; beq
    {"Cmd_26", kOwnActions[1], {0xA5, 0xB8, 0xA6, 0xB6}, 4},                         // lda $b8; ldx $b6
    {"Cmd_29", kOwnActions[2], {0xAE, 0x7D, 0x3A, 0x20}, 4},                         // ldx $3a7d; jsr _c2298a
    {"Cmd_2d", kOwnActions[3], {0xB9, 0xA1, 0x3A, 0x29}, 4},                         // lda $3aa1,y; and #$ef
    {"GetPlayerAction", kGetPlayerAction, {0xAC, 0x6A, 0x3A, 0xB9, 0xAE}, 5},         // ldy $3a6a; lda $2bae,y
    {"CalcCmdDelay", kCalcCmdDelay, {0x08, 0xE2, 0x30, 0x8D, 0x7A}, 5},               // php; shortai; sta $3a7a
    {"UpdateCharProp", kUpdateCharProp, {0xA2, 0x03, 0xBD, 0x30, 0x2F}, 5},           // ldx #3; lda $2f30,x
    {"UpdateCmdList", kUpdateCmdList, {0xDA, 0x08, 0xC2, 0x30, 0x9B}, 5},             // phx; php; longai; txy
    {"UpdateEnabledMagic", kUpdateEnabledMagic, {0xE0, 0x08, 0xB0, 0x42, 0xDA}, 5},   // cpx #$08; bcs; phx
    {"ExecSelfAttack", kExecSelfAttack, {0xA9, 0x80, 0x14, 0xB3}, 4},                 // lda #$80; trb $b3
    {"ExecAttack", kExecAttack, {0xDA, 0xA5, 0xBD, 0x85}, 4},                         // phx; lda $bd; sta
    // The calls they return to.
    {"the call to InitAI", kInitAiCall, {0x20, 0x71, 0x2D, 0x00}, 3},                // jsr InitAI
    {"the call to ExecMonsterAction", kExecMonsterActionCall, {0x20, 0xDC, 0x02, 0x00}, 3},  // jsr
    {"the call to ExecAIRetal", kExecAiRetalCall, {0x20, 0xF4, 0x4B, 0x00}, 3},      // jsr ExecAIRetal
    {"the command call", kCommandCall, {0xFC, 0xC7, 0x19, 0x00}, 3},                  // jsr (CmdTbl,x)
    // The jumps through a table by an index taken from a cell, each from the instruction that takes the index.
    {"a command taken as an index", kCommandIndex, {0xAA, 0xFC, 0xC7, 0x19}, 4},        // tax; jsr (CmdTbl,x)
    {"an attack's command taken as an index", kAttacksCommandIndex, {0xAA, 0x7C, 0xC7, 0x19}, 4},  // tax; jmp (CmdTbl,x)
    {"a level up's bonus taken as an index", kLevelUpBonusIndex, {0xAA, 0xFC, 0x4E, 0x61}, 4},  // tax; jsr (GenjuBonusTbl,x)
    {"the seated party member's call to InitAI", kSeatedInitAiCall, {0x20, 0x71, 0x2D, 0x00}, 3},  // jsr InitAI
    {"QueueAction's jump to ExecMonsterAction", kQueuedTurnJump, {0x4C, 0xDC, 0x02, 0x00}, 3},     // jmp
    {"the call to QueueAction", kQueueActionCall, {0x20, 0x1C, 0x03, 0x00}, 3},                    // jsr QueueAction
    {"AddExp", kAddExp, {0x08, 0xC2, 0x21, 0xAD}, 4},                                // php; rep #$21; lda $2f35
    {"LearnItemMagic", kLearnItemMagic, {0xDA, 0xA0, 0x06, 0x00}, 4},                // phx; ldy #$0006
    {"CheckLevelUp", kCheckLevelUp, {0x64, 0xF8, 0x7B, 0xBD}, 4},                    // stz $f8; tdc; lda $1608,x
    {"LearnAbilities", kLearnAbilities, {0xA2, 0x00, 0x00, 0xC9}, 4},                // ldx #$0000; cmp #CHAR::TERRA
    {"LearnRage", kLearnRage, {0xA2, 0x0A, 0xBD, 0x02}, 4},                          // ldx #$0a; lda $2002,x
    {"ExecBtlGfx", kExecBtlGfx, {0xDA, 0x5A, 0x08, 0xE2}, 4},                        // phx; phy; php; sep #$20
    {"ExecBtlGfx_ext", kExecBtlGfxExt, {0x48, 0x7B, 0x68, 0x0A}, 4},                 // pha; tdc; pla; asl
    {"_c24903", kWrapUp, {0x20, 0x36, 0x0B, 0xA2}, 4},                               // jsr SaveMorphCounter; ldx
    {"DecompCutsceneProg", kDecompCutsceneProg, {0x08, 0xC2, 0x30, 0x48}, 4},        // php; rep #$30; pha
    {"WinBattle", kWinBattle, {0x08, 0x20, 0x67, 0x02}, 4},                          // php; jsr EndAction
    {"LoseBattle", kLoseBattle, {0x48, 0xA9, 0x01, 0x0C}, 4},                        // pha; lda #$01; tsb
    {"UpdateSRAM", kUpdateSram, {0xA2, 0x06, 0xBD, 0xD8}, 4},                        // ldx #$06; lda $3ed8,x
    // The graphics program's routines for the party's sheets, looks and place in the scene, and the sound
    // program's entry.
    {"InitCharGfxMain", kInitCharGfxMain, {0xAD, 0xB8, 0xEC, 0xC9, 0x2C}, 5},        // lda $ecb8; cmp #$2c
    {"UpdateCharPal", kUpdateCharPal, {0xAD, 0x98, 0x00, 0x1A, 0x29}, 5},            // lda $0098; inc; and
    {"the look refresh", kRefreshALook, {0xAD, 0x78, 0x7B, 0x29, 0x03}, 5},          // lda $7b78; and #$03
    {"the statuses copied for the graphics", kCopyStatusesForGraphics, {0x7B, 0xAA, 0xCA, 0x86, 0x10}, 5},  // tdc; tax; dex; stx $10
    {"scene_init", kSceneInit, {0xA9, 0xFF, 0x8D, 0x9D, 0x62}, 5},                   // lda #$ff; sta w7e629d
    {"InitCharMenuOrder", kInitCharMenuOrder, {0xA2, 0xFF, 0xFF, 0x8E, 0xD6}, 5},    // ldx #$ffff; stx w7e64d6
    {"ExecSound_ext", kExecSoundExt, {0x4C, 0x31, 0x01}, 3},                         // jmp ExecSound
    // Where the return of a routine run on the loop's frame lands (kReturnLandings); the ending checks' exit is
    // UpdateSRAM's own row above.
    {"the loop after the refresh", kBattleLoopAfterTheRefresh, {0xAD, 0x58, 0x3A, 0xF0, 0x03}, 5},  // lda $3a58; beq
    {"AfterAction2 after the command list", kAfterTheCommandList, {0x1E, 0x04, 0x32}, 3},     // asl $3204,x
    {"AfterAction2 after the enabled magic", kAfterTheEnabledMagic, {0x1E, 0x04, 0x32}, 3},   // asl $3204,x
    {"ExecCmd after the body", kExecCmdAfterTheBody, {0x8D, 0x17, 0x34, 0x20, 0x9B}, 5},       // sta $3417; jsr _c2629b
    {"UpdateBattleTime after the intake", kAfterTheIntake, {0xAD, 0x41, 0x2F}, 3},            // lda $2f41
    {"a member's action after its delay", kAfterTheMembersDelay, {0x4C, 0xCB, 0x4E}, 3},      // jmp CreateNormalAction
    {"a random action after its delay", kAfterTheRandomDelay, {0x4C, 0xCB, 0x4E}, 3},         // jmp CreateNormalAction
    {"a script's command after its delay", kAfterTheScriptsDelay, {0x20, 0xAD, 0x4E}, 3},     // jsr CreateDefaultAction
    {"BtlGfx_01 after the look refresh", kBtlGfx01AfterTheLooks, {0x20, 0xCA, 0x02}, 3},       // jsr _c102ca
    {"BtlGfx_01 after the clock", kBtlGfx01AfterTheClock, {0x7A, 0xFA, 0x6B}, 3},              // ply; plx; rtl
    // The calls whose returns lie on the loop's routines' frames.
    {"ExecAction's call of ExecCmd", kExecActionCommandCall, {0x20, 0xD3, 0x13}, 3},           // jsr ExecCmd
    {"ExecCmd's call of AfterAction2", kExecCmdAfterActionCall, {0x20, 0x3F, 0x08}, 3},        // jsr AfterAction2
    {"AfterAction2's call of UpdateCmdList", kAfterAction2CommandListCall, {0x20, 0x7D, 0x52}, 3},  // jsr UpdateCmdList
    {"AfterAction2's call of UpdateEnabledMagic", kAfterAction2EnabledMagicCall, {0x20, 0x63, 0x57}, 3},
    {"the loop's call of ExecBtlGfx", kLoopFrameWaitCall, {0x20, 0x11, 0x64}, 3},              // jsr ExecBtlGfx
    {"ExecBtlGfx's call of the graphics program", kExecBtlGfxExtCall, {0x22, 0x00, 0x00, 0xC1}, 4},  // jsl
    {"ExecBtlGfx after its call", kExecBtlGfxAfterItsCall, {0x28, 0x7A, 0xFA, 0x60}, 4},       // plp; ply; plx; rts
    {"BtlGfx_01's call of the clock", kBtlGfx01ClockCall, {0x22, 0x03, 0x00, 0xC2}, 4},        // jsl UpdateBattleTime_ext
    {"BtlGfx_01's call of the look refresh", kRefreshALookCall, {0x20, 0x76, 0x2F}, 3},        // jsr _c12f79
    {"BtlGfx_02's call of the menu queue update", kBtlGfx02MenuQueueCall, {0x20, 0x86, 0x02}, 3},  // jsr _c10286
    {"the menu queue update's last call", kMenuQueueUpdateSlotCall, {0x20, 0xB2, 0x02}, 3},    // jsr _c102b2
    {"RandA's call of MultAB", kRandAMultAbCall, {0x20, 0x81, 0x47}, 3},                       // jsr MultAB
    {"UpdateBattleTime's call of GetPlayerAction", kUpdateBattleTimeIntakeCall, {0x20, 0x1F, 0x4D}, 3},
    {"a member's call of CalcCmdDelay", kQueueActionDelayCall, {0x20, 0xE4, 0x03}, 3},         // jsr CalcCmdDelay
    {"a random action's call of CalcCmdDelay", kQueueActionRandomDelayCall, {0x20, 0xE4, 0x03}, 3},
    {"ExecMonsterAction's call of ExecAI", kExecMonsterActionAiCall, {0x20, 0x2F, 0x1A}, 3},   // jsr ExecAI
    {"ExecAI's call of ExecAICmd", kExecAiCommandCall, {0x20, 0xAF, 0x1A}, 3},                // jsr ExecAICmd
    {"a script command's call of CalcCmdDelay", kAiCommandDelayCall, {0x20, 0xE4, 0x03}, 3},
    // The calls whose returns lie on an ending check's frame.
    {"the loop's call of the end check", kBattleLoopEndCheckCall, {0x20, 0xED, 0x47, 0xA9, 0xFF}, 5},  // jsr; lda #$ff
    {"the end check's call of the win", kWinBattleCall, {0x20, 0x57, 0x5D}, 3},       // jsr WinBattle
    {"the end check's call of the loss", kLoseBattleCall, {0x20, 0xCA, 0x5F}, 3},     // jsr LoseBattle
    {"BattleEnd_04's call of the wrap-up", kBattleEnd04WrapUpCall, {0x20, 0x03, 0x49}, 3},  // jsr _c24903
    {"the win's call of the wrap-up", kWinBattleWrapUpCall, {0x20, 0x03, 0x49}, 3},   // jsr _c24903
    {"the loss's call of the wrap-up", kLoseBattleWrapUpCall, {0x20, 0x03, 0x49}, 3},  // jsr _c24903
    // Where the end check decides the ending.
    {"BattleEnd_01", kBattleEnd01, {0xA9, 0xFF}, 2},                                    // lda #$ff
    {"BattleEnd_02", kBattleEnd02, {0xAE, 0x0B, 0x30}, 3},                              // ldx $300b
    {"BattleEnd_03", kBattleEnd03, {0xA9, 0x36}, 2},                                    // lda #$36
    {"BattleEnd_05", kBattleEnd05, {0x20, 0x07, 0x4A}, 3},                              // jsr LearnRage
    {"the end check's timer mark", kTimerEndsTheBattle, {0x0C, 0xBC, 0x3E}, 3},         // tsb $3ebc
    {"the end check's Zone Eater mark", kZoneEaterEndsTheBattle, {0xA9, 0x80}, 2},      // lda #$80
    {"JmpReset", kJmpReset, {0x78, 0x18, 0xFB, 0x5C}, 4},                              // sei; clc; xce; jml
}};

// Where the return of a routine run on the frame its callers give it lands: an
// escape stands at the first instruction on the caller's path after the return where no other escape is declared —
// the machine holds one escape per address — and before the caller writes any cell, in place of that instruction,
// and ends the call with no step ended. The caller's instructions between the return and the exit run as the
// cartridge's own — a branch, a call's push into the frame, a register load — and none writes a cell. Each place is
// derived from the listing's local labels and the instruction lengths and proved by a kOpenings row of the bytes
// there.
struct ReturnLanding {
    const char* key;
    std::uint32_t at;
};
// The bank of a long address: a near return lands in the bank it is taken in.
inline constexpr std::uint32_t kBankBits = 0xFF0000;
inline constexpr std::array<ReturnLanding, 11> kReturnLandings{{
    {kLoopAfterTheRefreshKey, kBattleLoopAfterTheRefresh},  // the loop's `jsr UpdateCharProp`, :74
    {kBtlGfx01AfterTheLooksKey, kBtlGfx01AfterTheLooks},    // BtlGfx_01's `jsr _c12f79`, btlgfx_main.asm:398
    {kBtlGfx01AfterTheClockKey, kBtlGfx01AfterTheClock},    // BtlGfx_01's `jsl UpdateBattleTime_ext`, :406
    {kAfterTheCommandListKey, kAfterTheCommandList},        // AfterAction2's `jsr UpdateCmdList`, :1360
    {kAfterTheEnabledMagicKey, kAfterTheEnabledMagic},      // AfterAction2's `jsr UpdateEnabledMagic`, :1344
    {kAfterTheCommandBodyKey, kExecCmdAfterTheBody},        // ExecCmd's `jsr (CmdTbl,x)`, :3113
    {kAfterTheIntakeKey, kAfterTheIntake},                  // UpdateBattleTime's `jsr GetPlayerAction`, :2671
    {kAfterTheMembersDelayKey, kAfterTheMembersDelay},      // `jsr CalcCmdDelay`, :567
    {kAfterTheRandomDelayKey, kAfterTheRandomDelay},        // `jsr CalcCmdDelay`, :607
    {kAfterTheScriptsDelayKey, kAfterTheScriptsDelay},      // the script command's `jsr CalcCmdDelay`, :4442
    // The end check's `jsr UpdateSRAM` (:11961), which the win's return runs into (:11960) and the loss's (:11922)
    // and BattleEnd_04's (:11985) branch to — the exit of all three ending checks, at the write-back's first
    // instruction before it runs, the `jsr`'s push inside the end check's frame.
    {kEndCheckAtTheWriteBackKey, kUpdateSram},
}};

// The frame the battle program calls them in: data bank $7E and direct page $0000, so every cell is
// a work-RAM address. CalcDmg and RelicDmgEffect are entered with both register widths narrow,
// ApplyDmgMult, CalcTargetDmg and CoverEffect with the accumulator wide and the index registers
// narrow, and the two routines on the party's records with the accumulator narrow and the index
// registers wide; interrupts are off throughout.
inline constexpr std::uint8_t kBattleDataBank = 0x7E;
inline constexpr std::uint16_t kBattleDirectPage = 0x0000;
inline constexpr std::uint8_t kByteWideStatus = 0x34;
inline constexpr std::uint8_t kWideAccumulatorStatus = 0x14;
inline constexpr std::uint8_t kWideIndexStatus = 0x24;

// The graphics program's registers at its frame wait, which the frame interrupt saves (BattleNMI
// btlgfx_main.asm:1632-1633; interrupt_frame.h): the accumulator holds the frame flag the wait loads (WaitVblank
// :3567-3568), 1, under the high byte the graphics program's entry clears (ExecBtlGfx_ext :78); X holds the
// frame wait's command doubled, its place in the command table (ExecBtlGfx_ext :80-81). Measured the same at all
// 128 wrap-up waits of four routes.
inline constexpr std::uint16_t kAccumulatorAtTheFrameWait = 0x0001;
inline constexpr std::uint16_t kIndexAtTheFrameWait = 0x0002;
// The bytes the graphics program lays between its entry and its frame wait: BtlGfx_01's two wide index registers
// and its `jsr WaitVblank` (btlgfx_main.asm:393-395). The wait's stack pointer is the graphics call's less them.
inline constexpr std::uint16_t kGraphicsProgramBytesToTheWait = 6;
// The carry, in the status byte a routine is called or returns with.
inline constexpr std::uint8_t kCarryBit = 0x01;

// The read-set gate watches the battle's work RAM below the graphics buffers, the stack among it.
inline constexpr std::uint32_t kGateStart = cells::kWorkRam;
inline constexpr std::uint32_t kGateEnd = cells::kWorkRam + 0x4000;
// The end of work RAM's second bank, $7F:FFFF, and the watch over the cells past the battle's.
inline constexpr std::uint32_t kSecondWorkRamBankEnd = 0x800000;
inline constexpr const char* kBeyondKey = "beyond the battle's cells";

}  // namespace ostinato::cartridge::routines
