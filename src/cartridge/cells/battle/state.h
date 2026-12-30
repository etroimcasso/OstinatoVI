// The cells a battle's state is held in that no routine's scenario writes: the battle's own flags and
// settings, its lines and the player's records, each battler's clocks and counters, the party's
// command menus, spell lists and skills, and the memory Mimic keeps.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says
// `using namespace cells;` inside ostinato::cartridge.
#pragma once

#include <cstdint>

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/records.h"

namespace ostinato::cartridge::cells {

// --- the battle's flags and settings -------------------------------------------------------------

// $B0: bit 7 the battler has more of its turn to take (set :269-270, cleared :286-287, read
// :12458-12459), bit 6 a preemptive strike (:7639-7640), bit 5 the monsters' names are to be shown
// again (set :269-270, cleared :105-106), bit 2 the party's run action is waiting (:15090-15091,
// cleared :111-112).
inline constexpr std::uint32_t kBattleFlags0 = kWorkRam + 0x00B0;
// $B0's bits 3, 1 and 0: cleared by the start (:6072) and set by no instruction.
inline constexpr std::uint8_t kBattleFlags0NeverSetBits = 0x0B;
inline constexpr std::uint8_t kStillActingBit = 0x80;
inline constexpr std::uint8_t kPreemptiveBit = 0x40;
inline constexpr std::uint8_t kMonsterNamesChangedBit = 0x20;
// The monsters' name data the battle program builds for the graphics program (UpdateMonsterGfxBuf :15169-15262):
// four name words, $FFFF for an empty line, then four count words.
inline constexpr std::uint32_t kMonsterNameData = kWorkRam + 0x200D;
inline constexpr std::uint32_t kMonsterNameDataBytes = 16;
// The names the graphics program last drew (w7eebff), the same sixteen bytes: a name update draws and spends a frame
// when the data differs from them and no menu window is open, then copies the data here (UpdateMonsterNames
// btlgfx_main.asm:321-349). Zero from power-on; nothing else writes it.
inline constexpr std::uint32_t kMonsterNamesDrawn = kWorkRam + 0xEBFF;
// The battle menu window's flag (w7e7bca): set as a window opens, a frame after a menu is asked for (window_open
// btlgfx_main.asm:9500-9512), and cleared as its close ends (:9434-9439), where the names are drawn again if they
// changed. A name update draws nothing while it is set.
inline constexpr std::uint32_t kMenuWindowOpen = kWorkRam + 0x7BCA;
inline constexpr std::uint8_t kRunActionWaitingBit = 0x04;
// The end-of-battle event "end the battle now" as kEndOfBattleEvent holds it, at twice its number
// (CheckBattleEnd :11892-11897, BattleEnd_04 :11983-11985); kEndOfBattleEventsOn below turns the events
// on.
inline constexpr std::uint8_t kEndTheBattleNow = 2 * 4;
// The field's timer flags: bit 5 a story countdown ran out (set by the field's timers the interrupt runs,
// DecTimersMenuBattle field/event.asm:5562-5650; read by CheckBattleEnd :11900-11904).
inline constexpr std::uint32_t kFieldTimerFlags = kWorkRam + 0x1DD1;
inline constexpr std::uint8_t kCountdownRanOutBit = 0x20;
// The field's available characters: bit 3, Shadow available, which a win's end check tests and Shadow's
// leaving clears (CheckBattleEnd :11958, ShadowLeaves :11991); BattleState::shadowAvailable.
inline constexpr std::uint32_t kAvailableCharacters = kWorkRam + 0x1EDE;
inline constexpr std::uint8_t kShadowAvailableBit = 0x08;
// The play time at the last save, hours and minutes, which a battle's start reads (:14189-14191), and its
// seconds. The configuration's cells are the party's (cells/ending/party.h).
inline constexpr std::uint32_t kSaveHours = kWorkRam + 0x1863;
inline constexpr std::uint32_t kSaveMinutes = kWorkRam + 0x1864;
inline constexpr std::uint32_t kSaveSeconds = kWorkRam + 0x1865;
// The steps walked are three bytes from kSteps (cells/status/effects.h), the low one first.
inline constexpr std::uint32_t kStepBytes = 3;
// What the field leaves the battle besides the party: the party's z-level, which ExecBattle loads before it calls
// the battle (field/battle.asm:75) and the battle's start then zeroes and reuses (InitBattle :6073); and the cell
// below the first character record, the record below the first's actor (UpdateEquip :2311).
inline constexpr std::uint32_t kPartyZLevel = kWorkRam + 0x00B2;
inline constexpr std::uint32_t kBelowTheRecordsActor = kWorkRam + 0x15DB;
// What the frame interrupt leaves at kBelowTheRecordsActor at the loop's frame wait: the high byte of the direct
// page it saves (`phd`, BattleNMI btlgfx_main.asm:1636). It interrupts the graphics program's frame wait (WaitVblank
// :3566-3570), which the loop's `jsr ExecBtlGfx` (battle/battle_main.asm:72-73) reaches at a stack pointer of
// $15E7, so the saved direct page lands at $15DA-$15DB. It is 0 because the battle runs on direct page 0. The
// wrap-up's waits lie deeper and leave other registers' bytes there (cartridge/frame/interrupt_frame.h), and a wait
// whose own work pushes as deep writes the cell after the interrupt.
inline constexpr std::uint8_t kDirectPageHighByteTheInterruptSaves = 0;
// Past the party's records, in work RAM's second bank: the record a slot no record holds is read and written
// through (the record offset $FFFF, $7F:15FF-$7F:1623), and the three bytes of the record below the first its
// sixteen-bit index carries there — its weapon and the high bytes of its maxima (UpdateEquip :2343-2362).
inline constexpr std::uint32_t kSecondBank = 0x7F0000;
inline constexpr std::uint32_t kRecordForNoRecord = kSecondBank + 0x15FF;
inline constexpr std::uint32_t kWeaponBelowTheFirst = kSecondBank + 0x15FA;
inline constexpr std::uint32_t kMaxHpHighByteBelowTheFirst = kSecondBank + 0x15E7;
inline constexpr std::uint32_t kMaxMpHighByteBelowTheFirst = kSecondBank + 0x15EB;
// Four bytes the battle program neither reads nor writes, sixteen past the record for no record's helmet
// ($7F:1620): in the first party slot's sheet, the upper bit planes of the rows that helmet, armor and the two
// relics are the lower planes of, which the Clear look's redraw reads and zeroes (btlgfx_main.asm:6920-6930)
// and a load of the sheet zeroes (battle::PastTheRecords::upperPlanesOfTheEquipmentRows).
inline constexpr std::uint32_t kUpperPlanesOfTheEquipmentRows = kSecondBank + 0x1630;
// $2E98 + 2 × slot and $2EA0 + 2 × slot: each party slot's statuses as the battle last copied them for the
// graphics program, the first two bytes and the last two (UpdateCharGfxBuf :15269-15272, from :1116 and
// :5773). battle::BattleState::statusesForThePresentation.
inline constexpr std::uint32_t kStatusesForTheGraphics12 = kWorkRam + 0x2E98;
inline constexpr std::uint32_t kStatusesForTheGraphics34 = kWorkRam + 0x2EA0;
// The level of the last attack made (InitBattle sets 20, :6130-6131). A party member's equipment refresh
// leaves the shield hand's hit rate there until an attack sets a level (UpdateEquip :2301-2304,
// CalcEquipEffect :2640-2641).
inline constexpr std::uint32_t kLastAttackLevel = kWorkRam + 0x11AF;
// The attacker's stat the last attack was made with, beside the level.
inline constexpr std::uint32_t kLastAttackStat = kWorkRam + 0x11AE;
// The attack's first flags byte: bit 0 a physical hit, which CheckRetal reads (:12567-12569). Loaded with
// the attack's record (InitTarget :6452-6480); an equipment refresh leaves the member's stamina there
// (UpdateEquip :2334-2339).
inline constexpr std::uint32_t kAttackRecordFlags = kWorkRam + 0x11A2;
inline constexpr std::uint8_t kPhysicalHitBit = 0x01;
// The attack's third flags byte: bit 5 cannot be dodged, set over whatever the last record left by Magic's
// queuing of the battle event `$06` (Cmd_02 :3671-3672), before the spell's own record replaces the byte
// (InitCmdTarget :4150-4152, LoadMagicProp :6858-6868).
inline constexpr std::uint32_t kAttackRecordFlags3 = kWorkRam + 0x11A4;
// The gauge setting: $FF shown, 0 hidden (:6121-6123).
inline constexpr std::uint32_t kGaugeShown = kWorkRam + 0x2021;
inline constexpr std::uint8_t kGaugeShownByte = 0xFF;
// Time stopped by a sub-menu: 0 running (:6124), the graphics program's own value while a sub-menu is
// open (btlgfx_main.asm:18875, :18912).
inline constexpr std::uint32_t kTimeStoppedByMenu = kWorkRam + 0x2F41;
// Roulette's choice: a word naming one battler, $FFFF none (GlobalCounter_00 :15041-15048).
inline constexpr std::uint32_t kRouletteTarget = kWorkRam + 0x2F42;
// The run buttons held (btlgfx_main.asm:1603, :1614): 1 when the party runs on the frame, 0 otherwise.
inline constexpr std::uint32_t kPartyRunning = kWorkRam + 0x2F45;
inline constexpr std::uint8_t kPartyRunsByte = 1;
// The formation's third byte (FormationAux::audioFlags): bit 0 set where the party cannot run with the
// run buttons (btlgfx_main.asm:1605-1606).
inline constexpr std::uint32_t kFormationAudioFlags = kWorkRam + 0x2F4B;
inline constexpr std::uint8_t kRunningDisabledBit = 0x01;
// $3A46 (kAimFlags) bit 2: Gau has just turned up on the Veldt (GauAppears :12014-12015), cleared by the
// loop step that drops the party's choices for him (:81-84).
inline constexpr std::uint8_t kGauJoiningBit = 0x04;
// Where the monsters a formation change loads take their HP and MP from, the byte above $3A46: bit 7 set
// when they keep their slots' (Cmd_20 :13210-13214, read by LoadMonsterProp :7370-7371); bits 6-0 the
// start's zero fill, which the change moves up and back down in place.
inline constexpr std::uint32_t kMonsterHpSource = kWorkRam + 0x3A47;
inline constexpr std::uint8_t kNotRestoredBit = 0x80;
// The battlers to be on the field once the action is over (UpdateDead :12293-12297).
inline constexpr std::uint32_t kJoining = kWorkRam + 0x2F4E;
// The battler acting and the battler counterattacking, $FF none (:289, :12461).
inline constexpr std::uint32_t kActingBattler = kWorkRam + 0x3406;
inline constexpr std::uint32_t kCounteringBattler = kWorkRam + 0x3407;
// The characters whose escape has just succeeded (:15086).
inline constexpr std::uint32_t kPartyJustEscaped = kWorkRam + 0x3A38;
// The time updates so far, a word (:2747-2748 and on).
inline constexpr std::uint32_t kTurnCounter = kWorkRam + 0x3A3E;
// The party members fighting against the party who are still fighting (UpdateDead :12299-12321).
inline constexpr std::uint32_t kAliveEnemyCharacters = kWorkRam + 0x3A42;
// The party members whose menus are to be refreshed (UpdateCmdList :13568-13569).
inline constexpr std::uint32_t kMenusToRefresh = kWorkRam + 0x3A58;
// The three lines: each a ring of 256 slots holding twice a battler's index, with where the line
// starts and where it ends, a byte each (QueueAction :469-573).
inline constexpr std::uint32_t kAdvanceWaitLine = kWorkRam + 0x3720;
inline constexpr std::uint32_t kActionLine = kWorkRam + 0x3820;
inline constexpr std::uint32_t kCounterLine = kWorkRam + 0x3920;
inline constexpr std::uint32_t kAdvanceWaitLineStart = kWorkRam + 0x3A64;
inline constexpr std::uint32_t kActionLineStart = kWorkRam + 0x3A66;
inline constexpr std::uint32_t kCounterLineStart = kWorkRam + 0x3A68;
// The player's records: four of eight bytes in a ring, read from the word at kRecordsNext
// (GetPlayerAction :12620-12653): the party slot ($FF none waiting), the command, the attack, the
// targets, X-Magic's second attack and its targets.
inline constexpr std::uint32_t kPlayerRecords = kWorkRam + 0x2BAE;
inline constexpr std::uint32_t kRecordsNext = kWorkRam + 0x3A6A;
inline constexpr std::uint32_t kPlayerRecordSize = 8;
inline constexpr std::uint32_t kPlayerRecordCount = 4;
inline constexpr std::uint8_t kNoRecordWaiting = 0xFF;
// The frame counter as the clock last ran (UpdateBattleTime :2675-2681, :2717-2718).
inline constexpr std::uint32_t kLastClockFrame = kWorkRam + 0x3A6C;
inline constexpr std::uint32_t kFrameCounter = kWorkRam + 0x000E;
// Every party member's second relic effects together.
inline constexpr std::uint32_t kPartyRelicEffects2 = kWorkRam + 0x3A6D;
// The dance the menu last chose, 0 before one is (:12736-12737, read :3715).
inline constexpr std::uint32_t kLastDance = kWorkRam + 0x3A6F;
// The party members present as the battle starts.
inline constexpr std::uint32_t kPartyPresentAtStart = kWorkRam + 0x3A8D;
// Wait mode: 1 on, 0 off (:6111-6113). The monsters' speed factor (:6114-6120). Which of the sixteen
// timer jobs runs next (:2730 and on). The party member who last used Rage, 0 before one has (:3346).
// A hidden monster keeps the battle going: $FF, else 0 (:13090-13091, :13136).
inline constexpr std::uint32_t kWaitMode = kWorkRam + 0x3A8F;
inline constexpr std::uint32_t kMonsterSpeedFactor = kWorkRam + 0x3A90;
inline constexpr std::uint32_t kCounterPhase = kWorkRam + 0x3A91;
inline constexpr std::uint32_t kLastRager = kWorkRam + 0x3A93;
inline constexpr std::uint32_t kBattleMayNotEnd = kWorkRam + 0x3A95;
inline constexpr std::uint8_t kBattleMayNotEndByte = 0xFF;
// The tools the party owns, a bit each from the first tool (InitInventory :13943-13954).
inline constexpr std::uint32_t kToolsOwned = kWorkRam + 0x3A9B;
inline constexpr std::uint8_t kFirstToolItem = 0xA3;
inline constexpr std::uint8_t kToolCount = 8;
// The end-of-battle events: $FF on, 0 off for the final battle's first stage (:6078-6082, :6326);
// where the final battle's background scrolls to, $FF none (:6326, :12255).
inline constexpr std::uint32_t kEndOfBattleEventsOn = kWorkRam + 0x3EE0;
inline constexpr std::uint32_t kFinalBattleScroll = kWorkRam + 0x3EE1;
inline constexpr std::uint8_t kEventsOnByte = 0xFF;
// What Mimic repeats (SaveForMimic :333-368, _c201d9 :298-327, the start :6329-6331): the last
// command and attack, its targets; X-Magic's second, Mimic's own command where there is none; a Jump's
// command, Mimic's where the last was not a Jump, and its targets.
inline constexpr std::uint32_t kMimicLast = kWorkRam + 0x3F20;
inline constexpr std::uint32_t kMimicLastTargets = kWorkRam + 0x3F22;
inline constexpr std::uint32_t kMimicSecond = kWorkRam + 0x3F24;
inline constexpr std::uint32_t kMimicSecondTargets = kWorkRam + 0x3F26;
inline constexpr std::uint32_t kMimicJump = kWorkRam + 0x3F28;
inline constexpr std::uint32_t kMimicJumpTargets = kWorkRam + 0x3F2A;
// The party members who have summoned their esper this battle, a party slot's bit each (set by
// FixPlayerAttack :12700-12703, read by UpdateEnabledMagic :14380-14385, cleared between the final
// battle's stages :12230), and those who have used their desperation attack.
inline constexpr std::uint32_t kEspersSummoned = kWorkRam + 0x3F2E;
inline constexpr std::uint32_t kDesperationUsed = kWorkRam + 0x3F2F;
// The morphed battler, twice its index ($FF none, its top bit set); Morph's meter, a word whose high
// byte is the meter shown; and the meter's speed, a word (UpdateMorph :1729-1752, DecMorphCounter
// :2815-2832).
inline constexpr std::uint32_t kMorphedPartyMember = kWorkRam + 0x3EE2;
inline constexpr std::uint32_t kMorphMeter = kWorkRam + 0x3F30;
inline constexpr std::uint32_t kMorphCounterSpeed = kWorkRam + 0x3F32;
// Which battlers' counterattack AI has not run this step, and which have not been attacked, a word
// each with a bit clear for each (:116, :12473).
inline constexpr std::uint32_t kCounterAiNotRunState = kWorkRam + 0x33FC;
inline constexpr std::uint32_t kNotAttackedThisStepState = kWorkRam + 0x33FE;

// --- each battler, a byte or a word at twice its index -------------------------------------------

inline constexpr std::uint32_t kGauge = kWorkRam + 0x3218;              // the ATB gauge, a word
inline constexpr std::uint32_t kAdvanceWaitDuration = kWorkRam + 0x322C;  // $FF none chosen
inline constexpr std::uint8_t kNoAdvanceWait = 0xFF;
inline constexpr std::uint32_t kFirstCounterAction = kWorkRam + 0x32CD;  // $FF none waiting
inline constexpr std::uint32_t kDanceDanced = kWorkRam + 0x32E1;        // $FF none chosen
inline constexpr std::uint32_t kEsperIndex = kWorkRam + 0x3344;
inline constexpr std::uint32_t kEsperTargeting = kWorkRam + 0x3345;
inline constexpr std::uint32_t kNameShownAs = kWorkRam + 0x3380;        // a word
inline constexpr std::uint16_t kNoNameShownAs = 0xFFFF;
inline constexpr std::uint32_t kAdvanceWaitCounter = kWorkRam + 0x3AB4;  // a word
inline constexpr std::uint32_t kAtbRateCell = kWorkRam + 0x3AC8;         // a word
inline constexpr std::uint32_t kStatusTimer = kWorkRam + 0x3ADC;
inline constexpr std::uint32_t kStatusTimerStep = kWorkRam + 0x3ADD;
inline constexpr std::uint32_t kDamageOverTimePhase = kWorkRam + 0x3AF0;
inline constexpr std::uint32_t kMorphGauge = kWorkRam + 0x3B04;
inline constexpr std::uint32_t kCondemnedNumber = kWorkRam + 0x3B05;
inline constexpr std::uint32_t kSpeed = kWorkRam + 0x3B19;
// After the vigor: a party member's speed laid a second time (:6758-6760); for a monster, the high
// byte of the vigor LoadMonsterProp stores sixteen bits wide, 0 (:7424-7431).
inline constexpr std::uint32_t kSpeedAgain = kWorkRam + 0x3B2D;
inline constexpr std::uint32_t kEquipmentStatus23 = kWorkRam + 0x3C6C;  // statuses 2 and 3
inline constexpr std::uint32_t kRelics = kWorkRam + 0x3CD0;
inline constexpr std::uint32_t kSpellCount = kWorkRam + 0x3CF8;
inline constexpr std::uint32_t kRunProgress = kWorkRam + 0x3D70;
inline constexpr std::uint32_t kRunFactor = kWorkRam + 0x3D71;
inline constexpr std::uint32_t kExperience = kWorkRam + 0x3D84;          // a word
inline constexpr std::uint32_t kPoisonMultiplier = kWorkRam + 0x3E24;

// --- the party's menus and skills ----------------------------------------------------------------

// Each party slot's four commands, three bytes each: the command ($FF removed), the command again with
// bit 7 set where it is shown gray (UpdateCmdList :13610-13611 rotates the verdict in), and its
// targeting, 0 for a removed command (InitCmdList :13785-13793).
inline constexpr std::uint32_t kCommandMenus = kWorkRam + 0x202E;
inline constexpr std::uint32_t kCommandMenuSize = 12;
inline constexpr std::uint32_t kCommandRowSize = 3;
// A row's second byte below the verdict rotated into its bit 7, and a spell entry's: the byte rotated right at every
// refresh, which the battle reads bit 7 of alone.
inline constexpr std::uint8_t kVerdictHistoryBits = 0x7F;
inline constexpr std::uint8_t kGrayBit = 0x80;
// Each party slot's spell list (InitSpellList :14049-14200, ValidateSpellList :14206-14296): 79
// entries of four bytes — the esper, then the spells by their places, then the lores — each the spell
// ($FF none; a lore by its own number), bit 7 of the second byte set where it cannot be cast
// (UpdateEnabledMagic :14387-14393), the targeting and the MP cost.
inline constexpr std::uint32_t kSpellLists = kWorkRam + 0x208E;
inline constexpr std::uint32_t kSpellListSize = 0x13C;
inline constexpr std::uint32_t kSpellEntrySize = 4;
inline constexpr std::uint8_t kNotCastableBit = 0x80;
inline constexpr std::uint8_t kNoSpell = 0xFF;
inline constexpr std::uint8_t kFirstLoreAttack = 0x8B;
// Where each party slot's spell list starts, a word each (InitBattle's table copy, :6074-6077).
inline constexpr std::uint32_t kSpellListPlaces = kWorkRam + 0x302C;
// The party's spell list as InitSpellList lays it out: 54 spells by place, then 24 lores by number
// (:14124-14148, :14068-14076); and for every attack, its place in that list plus one, 0 for an esper
// and $FF where the party has none (:14052-14054, :14149-14158).
inline constexpr std::uint32_t kPartySpells = kWorkRam + 0x3034;
inline constexpr std::uint32_t kPartyLores = kWorkRam + 0x306A;
inline constexpr std::uint32_t kSpellPlaces = kWorkRam + 0x3084;
inline constexpr std::uint32_t kAttackCount = 256;
// The espers' attacks follow on from here, kEspers of them (cells/ending/records.h).
inline constexpr std::uint32_t kFirstEsperAttack = 0x36;
// The SwdTechs known less one (InitSkills :14475-14478), the Blitzes and lores known (:14480-14482,
// InitSpellList :14070), the rages known in order, $FF after the last (:14493-14512), and the dances,
// each by its own number where known and $FF where not (:14483-14492).
inline constexpr std::uint32_t kSwdtechsKnownLessOne = kWorkRam + 0x2020;
inline constexpr std::uint32_t kBlitzCount = kWorkRam + 0x3A80;
inline constexpr std::uint32_t kLoreCount = kWorkRam + 0x3A87;
inline constexpr std::uint32_t kRageCount = kWorkRam + 0x3A9A;
inline constexpr std::uint32_t kRageList = kWorkRam + 0x257E;
inline constexpr std::uint32_t kDanceList = kWorkRam + 0x267E;
inline constexpr std::uint8_t kNotKnown = 0xFF;
// The party members wearing a Genji Glove: $10 each, 0 for one without (UpdateEquipBattle
// :6746-6751).
inline constexpr std::uint32_t kGenjiGlove = kWorkRam + 0x2E6E;
inline constexpr std::uint8_t kGenjiGloveByte = 0x10;

}  // namespace ostinato::cartridge::cells
