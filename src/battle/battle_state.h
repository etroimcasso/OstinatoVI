// The state of a battle in progress: the ten battlers and everything the battle tracks between
// frames.
//
// This is logic only — nothing here draws. The presentation reads it (HP, the ATB gauges, who is
// acting) and drains BattleState::requests; the battle advances it with tickBattleTime() and
// stepBattle() (battle/battle_core.h).
//
// The behavior, and the line in the original each rule comes from, is specified in
// docs/contracts/battle_core.md.
#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "battle/action_queue.h"
#include "battle/battle_inventory.h"
#include "battle/battle_requests.h"
#include "battle/battle_rng.h"
#include "battle/items_obtained.h"
#include "battle/battler_set.h"
#include "battle/field_battle_flags.h"
#include "battle/field_direct_page.h"
#include "battle/past_a_table.h"
#include "battle/past_the_records.h"
#include "battle/player_intake.h"
#include "battle/record_index.h"
#include "battle/spell_lists.h"
#include "data/ai_scripts.h"
#include "data/battle_commands.h"
#include "data/battle_gfx_tables.h"
#include "data/battle_tables.h"
#include "data/character.h"
#include "data/esper_properties.h"
#include "data/item_properties.h"
#include "data/level_up.h"
#include "data/monster_items.h"
#include "data/monster_sprites.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/dance_id.h"
#include "ostinato/element_set.h"
#include "ostinato/equip_permissions.h"
#include "ostinato/esper_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/game_version.h"
#include "ostinato/item_effects.h"
#include "ostinato/item_id.h"
#include "ostinato/metamorph_info.h"
#include "ostinato/monster_attack_animation.h"
#include "ostinato/monster_flags.h"
#include "ostinato/monster_id.h"
#include "ostinato/monster_special_attack.h"
#include "ostinato/status_set.h"
#include "ostinato/targeting.h"
#include "ostinato/wallpaper_id.h"

namespace ostinato::battle {

// The part of the battlefield a battler stands in, left to right. A monster and a party member
// never stand in the same part. The monsters on each side of a pincer attack are told apart by it
// (battle/battle_layout.h).
enum class FieldSide : std::uint8_t {
    Left,
    Center,
    Right,
};

// The middle of a battler's sprite, in pixels from the top-left of the screen, where the battle's
// layout stands it (battle/battle_layout.h). An attacker turns to face its target by comparing these.
struct BattlerCenter {
    int x = 0;
    int y = 0;

    friend constexpr bool operator==(const BattlerCenter&, const BattlerCenter&) = default;
};

// The line a party member stands on: an angle from a point above the middle of the screen (256 is
// straight down) and a depth, its y in pixels (battle/battle_layout.h, partyMemberX).
struct PartyPlace {
    int angle = 0;
    int y = 0;

    friend constexpr bool operator==(const PartyPlace&, const PartyPlace&) = default;
};

// Which list an action waits in: a battler's own actions, its counterattacks, or the line of
// interrupting actions that run before anything else.
enum class ActionList : std::uint8_t {
    Turn,
    Counterattack,
    Immediate,
};

// Where one action waits: its list, the battler whose list it is (none for the interrupting
// actions), and how far from the front.
struct ActionPlace {
    ActionList list = ActionList::Turn;
    std::optional<BattlerSlot> battler;
    std::size_t position = 0;

    friend constexpr bool operator==(const ActionPlace&, const ActionPlace&) = default;
};

// The top of the shipped game's one table of waiting actions. Every action the battle adds takes
// the highest free place in that table, so an action takes the top place exactly when no waiting
// action holds it, and keeps it until it is taken off its list. The targets the top place last held
// stay there after its action is gone, and a Jump's ready stance faces them, whatever the Jump's own
// targets are (battle/battle_loop.cpp, startAdvanceWait). Kept by battle/actions.h alone.
struct TopActionSlot {
    std::optional<ActionPlace> holder;  // the action holding the place, none while it is free
    BattlerSet targets;                 // the targets the place holds
};

// The ATB gauge: how close a battler is to its next turn.
//
// The gauge fills by the battler's ATB rate on every time update. Its high byte is the meter: 1
// is empty, it climbs to 255, and when it passes 255 it reads 0 — full. The low byte is the part
// of an update the gauge has gained toward the next step of the meter; it is kept when the gauge
// fills, so a battler's next turn starts slightly ahead.
struct AtbGauge {
    std::uint16_t counter = 0xFFFF;

    friend constexpr bool operator==(const AtbGauge&, const AtbGauge&) = default;

    constexpr std::uint8_t meter() const { return static_cast<std::uint8_t>(counter >> 8); }

    constexpr bool isFull() const { return meter() == 0; }

    // How full the gauge looks: 0 (empty) to 255 (full).
    constexpr std::uint8_t fillLevel() const { return static_cast<std::uint8_t>(meter() - 1); }

    // Add one update's fill. Returns true when this fills the gauge, which then reads full.
    constexpr bool fill(std::uint16_t rate) {
        const unsigned sum = static_cast<unsigned>(counter) + rate;
        counter = static_cast<std::uint16_t>(sum);
        if (sum <= 0xFFFF) {
            return false;
        }
        setMeter(0);
        return true;
    }

    // Empty the gauge, keeping the part-step.
    constexpr void empty() { setMeter(1); }

    // Make a full gauge fill again at its next update.
    constexpr void setNearlyFull() { setMeter(0xFF); }

    // After a turn, a full gauge starts again from empty and any other gauge moves one step back,
    // unless it is one step from full.
    constexpr void stepBackAfterTurn() {
        if (meter() != 0xFF) {
            setMeter(static_cast<std::uint8_t>(meter() + 1));
        }
    }

    constexpr void setMeter(std::uint8_t meter) {
        counter = static_cast<std::uint16_t>((meter << 8) | (counter & 0x00FF));
    }
};

// What has to be worked out again for a battler once its action has finished. Each is done once,
// in this order, and cleared.
struct PendingUpdates {
    bool leaveTheField = false;      // Palidor carries the battler off (Jump-like flight)
    bool enabledMagic = false;       // which spells it can cast now
    bool removeAllActions = false;   // drop everything it had queued
    bool startCondemned = false;     // a condemned count starts
    bool stopCondemned = false;      // the condemned count stops
    bool commandList = false;        // its battle commands changed
    bool speed = false;              // its ATB rate
    bool morph = false;              // its menu after Morph or Revert
};

// Per-battler conditions the battle checks as it goes.
struct BattlerTriggers {
    bool runic = false;         // Runic is up: the next spell is absorbed
    bool retort = false;        // Retort is up: the next physical hit is countered
    bool regenDue = false;      // the damage-over-time timer for regen and sap fired
    bool poisonDue = false;     // the damage-over-time timer for poison fired
    bool piranha = false;       // dies without waiting for its counterattack
    bool usesControlMenu = false;  // controlling a monster: its menu shows the monster's attacks
    bool overcast = false;
    bool phantasm = false;      // Phantasm drains it like Sap
    bool monsterRunic = false;  // a monster's own Runic: it absorbs the spells cast at it
};

// The item a hand holds before a load, a Rage or a refresh puts one in it: the zero the battle's start
// leaves in every cell of $3A20-$3ED3 (InitBattle :6056-6060), which as an item number is the Dirk. A
// monster's off hand, an unloaded monster slot's two hands and an empty party seat's two hands hold it
// through the battle (InitChars :6204-6206 refreshes no empty seat); a Jump reads it as no spear (Cmd_16
// :3874-3877), and no Fight swings a hand nothing wrote.
inline constexpr ItemId kHandItemFilled = ItemId::DIRK;

// Whether a party slot may hold two weapons before its equipment refresh says: the battle's start fills the
// byte the Item menu reads with $FF (InitBattle :6061-6067), which the menu takes as a Genji Glove, since it
// tests the active character's byte for zero (btlgfx_main.asm:10720-10722, :20925-20927). The start's refresh
// writes every seated member's (UpdateEquipBattle :6749-6751); an empty slot's is written by its own refresh
// alone.
inline constexpr bool kMayHoldTwoWeaponsFilled = true;

// One of a battler's two hands, as the battle uses it to attack. A party member's weapon hand is its
// record's weapon slot and its shield hand its shield slot, either of which can hold a weapon; a
// monster's weapon hand holds its attack graphic (an item number, ItemId::EMPTY for 183 of them) and its
// shield hand the fill; a rager's two hands hold its monster's attack graphic. `item` holds
// kHandItemFilled until one of them is written.
struct Hand {
    ItemId item = kHandItemFilled;
    std::uint8_t battlePower = 0;     // the character's own plus the weapon's; 0 for a hand that does not attack
    std::uint8_t hitRate = 0;
    ElementSet element;
    ItemSpellCast spellCast;
    WeaponFlagSet weaponFlags;        // Two-hand is set only while a Gauntlet is worn
    ItemSpecialEffect blockEffect;    // the item's block and weapon-effect byte
};

// The block animations a party member's equipment can show, one per BlockGraphic.
struct BlockGraphicSet {
    std::uint8_t bits = 0;

    constexpr bool has(BlockGraphic graphic) const {
        return (bits & (1u << static_cast<std::uint8_t>(graphic))) != 0;
    }
    constexpr void add(BlockGraphic graphic) {
        bits = static_cast<std::uint8_t>(bits | (1u << static_cast<std::uint8_t>(graphic)));
    }
};

// The targeting byte the battle's start fills its cells with ($FF, InitBattle :6061-6067). A command menu row
// nothing built keeps it, since only a seated party member's rows are built over the fill, and so does the
// record made for no item before any record for an item is made (loadBattleInventory()).
inline constexpr Targeting kTargetingFilled{0xFF};

// One row of a party member's battle command menu. A default row is the start's fill: a row no one built,
// which an empty party slot keeps through the battle and its equipment refresh leaves as it is
// (UpdateCmdList :13584, :13611). A row whose command was taken away when the battle started is
// kMenuRowRemoved.
struct MenuCommand {
    BattleCommandId command = BattleCommandId::NONE;
    bool usable = false;  // shown in white rather than gray
    Targeting targeting = kTargetingFilled;
};

// The row of a command taken away when the battle started, as the start builds it: NONE, not usable, with no
// targeting (InitCmdList :13790-13793).
inline constexpr MenuCommand kMenuRowRemoved{.command = BattleCommandId::NONE, .usable = false, .targeting = Targeting{}};

// One row of a party member's menu while it controls a monster: one of the monster's control
// attacks (getMonsterControl()). A row with no attack holds NONE and cannot be chosen.
struct ControlMenuEntry {
    AttackId attack = AttackId::NONE;
    bool castable = false;  // the monster has the MP the attack costs
    Targeting targeting;    // the attack's own targeting
};

// The top bit of a battler's AI variable (Battler::aiVariable): set while it holds someone in Seize.
inline constexpr std::uint8_t kAiVariableHoldingSeize = 0x80;

// Where a script part stopped at a wait, and how many blocks it had skipped on the way there. The
// next run of the part reads from the part's top as always; when it reaches a step that acts having
// skipped the same number of blocks, it goes on from `at` instead. kNoResume: the part did not stop
// at a wait the last time it ran.
inline constexpr std::uint8_t kNoResume = 255;

struct AiResume {
    std::uint8_t blocksSkipped = kNoResume;
    const AiStep* at = nullptr;  // the step after the wait, in the script the part was read from
};

// Every status, for a battler that can be given any of them.
inline constexpr StatusSet kAllStatuses{{0xFF, 0xFF, 0xFF, 0xFF}};

// The statuses a battler is off the field with for the battle's checks — Wounded, Petrified or a Zombie — which the
// win's drop, the end check, the targeting and the looks test a slot by (the battle program's `bit #$c2` on the first
// status byte, eleven places in battle_main.asm, WinBattle :15483 among them).
inline constexpr StatusSet kFallen = StatusSet::of(StatusId::DEAD, StatusId::PETRIFY, StatusId::ZOMBIE);

// The special attack of a battler no monster's record has given one: it deals no damage, cannot be
// dodged and lifts Reflect (the battle's start leaves every bit of the byte set, InitBattle
// :6061-6067; CalcAttackEffect :8185-8235 reads it). A monster's load, a Rage and a caught Sketch
// replace it. A party member makes it when a scripted battle's AI gives it the Special attack.
inline constexpr MonsterSpecialAttack kNoMonsterSpecialAttack =
    MonsterSpecialAttack::removeReflect(13).withCantDodge().withNoDamage();

// The index word of a monster slot holding no monster: the battle's start fills every slot's with it
// (InitBattle :6061-6067), and a formation change writes it into every slot before the new formation's
// monsters load over the ones they fill (Cmd_20 :13222-13224). The win's drop reads a fallen slot's item
// through it (droppedItem(), data/monster_items.h).
inline constexpr std::uint16_t kNoMonsterIndex = 0xFFFF;

// The low byte of a monster chosen by no one: the start's fill of the monster a battler fights as
// (InitBattle :6061-6067), which a Rage copies or draws in place of.
inline constexpr std::uint8_t kNoRage = 0xFF;

// The number of the monster a battler rages as: the low byte of the monster it fights as, kNoRage for
// none. The Rage command, the random Rage action and SetRage read the word's low byte (Cmd_10
// :3335-3345, RandRage :966-990, SetRage :1001-1010), so a monster past 255 rages as its number less
// 256 and $FF is a monster chosen by no one.
constexpr std::uint8_t rageNumber(std::optional<MonsterId> fightsAs) {
    return fightsAs ? static_cast<std::uint8_t>(*fightsAs) : kNoRage;
}

// A monster slot's index word: its monster's number, kNoMonsterIndex for none.
constexpr std::uint16_t monsterIndexWord(std::optional<MonsterId> monster) {
    return monster ? static_cast<std::uint16_t>(*monster) : kNoMonsterIndex;
}

// A party slot's equipment-change flag as a final-battle stage after the first starts it: the byte the
// battle's start leaves in every cell it fills (InitBattle :6061-6067), which only the opening clears.
inline constexpr std::uint8_t kEquipmentChangeFlagFilled = 0xFF;

// The last time a battler was hit with something: who did it, and with what.
template <typename T>
struct Hit {
    BattlerSlot by = BattlerSlot::character(0);
    T with{};
};

// What a battler was last hit with. Monster AI conditions read them ("if hit by Fire").
struct LastHits {
    std::optional<Hit<BattleCommandId>> command;  // by any attack, with the command as it was chosen
    std::optional<Hit<AttackId>> spell;           // by a spell or skill
    std::optional<Hit<ItemId>> item;              // by an item
    std::optional<Hit<ElementSet>> element;       // by any attack, with its elements (none is a value)
};

// One of the ten battlers.
struct Battler {
    // In the battle and on the field.
    bool present = false;

    // --- whose turn it is --------------------------------------------------------------------
    bool takesMenuInput = false;     // its commands are chosen in the battle menu
    bool inBattleMenu = false;       // its menu is open
    bool atbStopped = false;         // its gauge is not filling: full, or frozen by an effect
    bool heldByStatus = false;       // dead, petrified or stopped: cannot take a turn
    bool actionQueued = false;       // its action is ready and waiting to run
    bool heldByControl = false;      // controlled, asleep, frozen or seized: cannot take a turn
    bool menuMayOpen = false;        // its menu opens when its gauge is full
    bool skipAdvanceWait = false;    // its next pending action is ready at once
    bool defending = false;          // Def
    bool dotActionPending = false;   // a damage-over-time action is waiting to run
    bool emptyGaugeAfterAction = false;  // its gauge empties once the current action ends
    bool requeuePending = false;     // its pending actions go back in line when it can act again

    PendingUpdates pendingUpdates;

    bool nearFatalSpellAvailable = true;  // its near-fatal relic spells can still be cast this battle
    bool airAnchored = false;             // Air Anchor: it dies on landing
    bool mayActAfterJump = true;          // on the ground: its menu may open and it may leap for a Jump

    // --- the clocks --------------------------------------------------------------------------
    AtbGauge gauge;
    std::uint16_t atbRate = 0;            // how much the gauge fills per time update

    // How long the battler waits between choosing its action and taking it, in advance-wait
    // steps; unset until its action is chosen, which waits as long as a wait can.
    std::optional<std::uint8_t> advanceWait;
    std::uint16_t advanceWaitCounter = 0;  // the advance wait so far, in the same steps

    // The status timers. They advance by statusTimerStep (larger under Haste, smaller under Slow)
    // once every 16 time updates; each time the sum passes 255 the timers below take one step.
    std::uint8_t statusTimer = 0;
    std::uint8_t statusTimerStep = 0;
    std::uint8_t stopTimer = 0;            // Stop wears off when it reaches 0
    std::uint8_t reflectTimer = 0;
    std::uint8_t freezeTimer = 0;
    std::uint8_t sleepTimer = 0;
    std::uint8_t condemnedNumber = 0;      // the countdown shown over a condemned battler; 0 = none
    std::uint8_t damageOverTimePhase = 0;  // which beat of the poison/regen rhythm it is on
    // Poison's damage multiplier, in the steps of AttackInFlight::multiplier: each Poison beat
    // uses it and then raises it by two, to at most 14. It is never lowered during the battle.
    int poisonMultiplier = 0;
    std::uint8_t morphGauge = 0;           // the Morph meter shown

    // How far its own clock has run: once every 16 time updates while it is alive and present.
    std::uint16_t turnTimer = 0;

    // Getting away: the progress the character has made, and the most one try can add.
    int runProgress = 0;
    std::uint8_t runFactor = 0;

    // --- who and what it is ------------------------------------------------------------------
    std::optional<CharacterPropId> actor;  // a party member: whose battle properties it uses
    std::optional<std::size_t> record;     // a party member: its record in BattleState::party
    // A party member: the record index the battle keeps for it (battle/record_index.h) — the index of the
    // record that holds it, its setup's graphics byte when only a scripted setup seats it, or none. Its
    // equipment refresh and its removal from the party go through the place the index reaches; its other
    // loads go through `record`, or for none the record past the party's records.
    RecordIndex recordIndex;
    // A party member: the sprite it is drawn with. None for a seat no record holds and for an empty seat: the
    // battle gives a member graphics only where a record holds its actor.
    std::optional<CharacterGfxId> graphics;
    std::uint8_t level = 0;
    std::uint16_t hp = 0;
    std::uint16_t maxHp = 0;
    std::uint16_t mp = 0;
    std::uint16_t maxMp = 0;
    std::uint8_t speed = 0;
    std::uint8_t vigor = 0;                // a party member's is twice the character's
    std::uint8_t stamina = 0;
    std::uint8_t magicPower = 0;
    std::uint8_t defense = 0;
    std::uint8_t magicDefense = 0;

    // Evade and magic block as the hit check reads them: 256 less twice the rating, 255 for a
    // rating of 0, and 1 for a rating of 128 or more.
    std::uint8_t evadeFactor = 0;
    std::uint8_t magicBlockFactor = 0;

    StatusSet status;
    // Statuses its equipment keeps on it; a monster's are its second and third innate status bytes, which its
    // slot keeps through a formation change, the next monster's added to them. Silence, Berserk, Confuse, Sap,
    // Regen, Slow, Haste, Shell, Protect, Reflect and Float among them cannot be put on it
    // (refreshStatusImmunity()).
    StatusSet equipmentStatuses;
    StatusSet inflictableStatuses = kAllStatuses;  // the statuses that can be put on it
    bool instantDeathProtected = false;  // immune to instant death (equipment that blocks Dead)
    // The row the battle reads: a back-row attacker deals half and a back-row target takes half from
    // attacks that heed rows. The Row command and R. Polarity, for each target it hits, flip it
    // (battle/battle_layout.h changeRow()).
    bool backRow = false;
    // A party member: the row the picture shows it in, which places it (battle/battle_layout.h). Set
    // to backRow at the start and at each later final-battle stage, and flipped as the Row command's
    // walk and R. Polarity's walk play (walkToTheOtherRow(), walkTheTargetsToTheOtherRow()). R.
    // Polarity's walk goes by whom the attack was aimed at, not whom it hit, so the two rows would part
    // for a party member it missed. Unused for a monster.
    bool backRowShown = false;
    bool human = false;
    bool undead = false;
    BattlerTriggers triggers;
    bool actsAsEnemy = false;             // a party member fighting against the party
    FieldSide side = FieldSide::Center;   // where it stands on the field (battle/battle_layout.h)
    // The middle of its sprite where it stands. The cartridge works it out again on every frame from
    // the battler's place and the offsets an animation adds; an attacker turning to face a target
    // reads it with those offsets at zero, so the port keeps it once, where the layout stands the
    // battler. A monster slot with no monster stands where its formation puts it, with no width.
    BattlerCenter center;
    // A monster slot: the size in tiles of the sprite last loaded into it. Zero until a monster is
    // loaded; a formation change that leaves the slot empty keeps it, and the slot stands that much
    // further across and down (battle/battle_layout.h).
    MonsterSpriteSize spriteSize;
    // A party member: the line it stands on. Changing row moves it along by its back-row angle.
    PartyPlace partyPlace;
    bool aiTakesTurns = false;            // its actions come from an AI script
    bool hasCounterScript = false;        // its AI answers attacks
    // The AI script it follows: a monster's own (by MonsterId), or the one a scripted battle gives
    // a party member.
    std::optional<std::uint16_t> aiScript;
    // The two parts of the script it reads (battle/ai.h), set when its script is readied: the part
    // read on its turn, and the part read when it is attacked — empty when it answers nothing. A new
    // monster in the slot whose script has no counterattack part keeps the one before it.
    std::span<const AiStep> turnScript;
    std::span<const AiStep> counterScript;
    // Where each part stopped at a wait. Neither is reset when a new monster takes the slot.
    AiResume turnResume;
    AiResume counterResume;

    // --- a monster's record -------------------------------------------------------------------
    // Which monster it is; none for a slot holding no monster, whose index word is kNoMonsterIndex
    // (monsterIndexWord()). A formation change resets it and leaves the status.
    std::optional<MonsterId> monster;
    // The monster it fights as: a monster's own, written when it is loaded, and a party member's rage,
    // written by the Rage menu, the random draw and the copy of the last rager's. Its special attack is
    // that monster's, and a special attack it makes is named for it. Empty for a battler no load and no
    // Rage has written. A formation change leaves it, so a slot the change empties keeps the monster
    // that last stood there. The Rage paths read the number's low byte (rageNumber()).
    std::optional<MonsterId> fightsAs;
    MonsterBattleFlags monsterFlags;      // first strike, harder to run from, can't run, the immunities
    // With `human` and `undead`, the monster's nature: a party member raging as a monster takes all
    // five from it until its equipment is next refreshed (loadMonsterTraits(), applyDerivedStats()).
    bool diesAtZeroMp = false;
    bool impCritical = false;
    bool nameHidden = false;              // left out of the list of monsters' names
    // The monster whose line in the list of names it shares: monsters with the same name are
    // counted on one line.
    std::optional<MonsterId> nameGroup;
    ItemId rareSteal = ItemId::EMPTY;
    ItemId commonSteal = ItemId::EMPTY;
    std::uint16_t experience = 0;
    std::uint16_t gold = 0;
    MetamorphInfo metamorph{};
    // The attack it makes with the Special attack: its monster's, its rage's or a caught sketch's,
    // and kNoMonsterSpecialAttack until one of them gives it one.
    MonsterSpecialAttack specialAttack = kNoMonsterSpecialAttack;
    MonsterAttackAnimation specialAttackAnimation{};

    // --- a party member's equipment -----------------------------------------------------------
    Hand weaponHand;
    Hand shieldHand;
    std::array<ItemId, 2> relics{ItemId::EMPTY, ItemId::EMPTY};
    ElementSet elementsAbsorbed;
    ElementSet elementsNullified;
    ElementSet elementsWeak;
    ElementSet elementsHalved;
    BlockGraphicSet physicalBlockGraphics;  // what blocking a physical hit can show
    BlockGraphicSet magicBlockGraphics;     // what blocking a spell can show

    // Its relic effects from all six slots. Raise-magic-damage in the third set is one item that
    // raises magic damage (Earrings, a Hero Ring); in the first set it is two of them, the doubled
    // effect. Equip-2-weapons in the fourth set stays only while a Genji Glove is worn without a
    // weapon in each hand.
    RelicEffect1Set relicEffects1;
    RelicEffect2Set relicEffects2;
    RelicEffect3Set relicEffects3;
    RelicEffect4Set relicEffects4;
    RelicEffect5Set relicEffects5;
    // A Genji Glove: the Item menu lets it hold two weapons. kMayHoldTwoWeaponsFilled until the party member's
    // equipment refresh writes it.
    bool mayHoldTwoWeapons = kMayHoldTwoWeaponsFilled;

    // The equippable-by bits an item must share for this party member to hold it.
    EquipPermissions equipsAs;

    std::array<MenuCommand, 4> commands{};
    SpellList spells;
    int spellCount = 0;                   // spells it can use from its list, not counting lores

    // What a party member's chosen command took up: the item in its hand for Item or Throw, and the
    // dance it dances. A dance left empty is chosen at random when it is used. The monster it rages
    // as is `fightsAs`.
    std::optional<ItemId> itemInHand;
    std::optional<DanceId> dance;

    // --- links to other battlers --------------------------------------------------------------
    std::optional<BattlerSlot> controlledBy;
    std::optional<BattlerSlot> controlling;   // the monster it controls
    // Its Control link is ending: it can no longer control or be controlled, and the link is let go
    // once the action is over. A link that is ending does not stop a new Control from taking hold.
    bool controlEnding = false;
    std::optional<BattlerSlot> charmedBy;
    std::optional<BattlerSlot> charming;      // the battler it has charmed
    std::optional<BattlerSlot> seizing;   // the battler it holds in Seize
    std::optional<BattlerSlot> seizedBy;
    std::optional<BattlerSlot> lastAttacker;  // the last battler to target it
    bool retaliationPending = false;          // it was hit and may counter lastAttacker
    std::optional<BattlerSlot> lastDamagedBy; // whose attack last took HP or MP from it
    std::optional<BattlerSlot> bodyguard;     // Love Token: the battler who takes its hits
    std::optional<BattlerSlot> guarding;      // Love Token: the battler whose hits it takes
    // Targetting: the battler a monster's AI aims its next scripted attack at.
    std::optional<BattlerSlot> targetingTarget;
    // Its AI's own variable, which its script reads and sets; the top bit is kAiVariableHoldingSeize.
    std::uint8_t aiVariable = 0;
    // While it controls a monster, the four rows its menu offers.
    std::array<ControlMenuEntry, 4> controlMenu{};

    // --- what the action being run does to it -------------------------------------------------
    StatusSet statusesToSet;    // put on it when the action's statuses take effect
    StatusSet statusesToClear;  // taken off it then
    // The statuses it will have once they take effect, worked out as they start to while it is
    // waiting to retaliate: before its immunities, and before anything going on or coming off
    // changes the rest. Whether it answers the attack is decided on them.
    StatusSet statusForCounter;
    LastHits lastHit;

    // --- what it has waiting ------------------------------------------------------------------
    std::deque<Action> actions;         // in the order they were chosen
    std::deque<Action> counterActions;  // counterattacks, in the order they were triggered
};

// How many lines the list of monster names has.
inline constexpr std::size_t kMonsterNameLines = 4;

// One line of the monsters' name list: the name shown and how many monsters still fighting share it
// (UpdateMonsterGfxBuf battle_main.asm:15169-15262: a name word, $FFFF for an empty line, and a count word).
struct MonsterNameLine {
    std::optional<MonsterId> name;
    std::uint8_t alive = 0;

    friend constexpr bool operator==(const MonsterNameLine&, const MonsterNameLine&) = default;
};
using MonsterNameLines = std::array<MonsterNameLine, kMonsterNameLines>;

// The names the graphics program has drawn as the console comes on: its buffer (w7eebff) is zero, four lines of name
// 0 with none alive, which no list the battle builds holds, and nothing clears it between battles.
inline constexpr MonsterNameLines kMonsterNamesDrawnAtPowerOn = {
    MonsterNameLine{.name = static_cast<MonsterId>(0), .alive = 0}, MonsterNameLine{.name = static_cast<MonsterId>(0), .alive = 0},
    MonsterNameLine{.name = static_cast<MonsterId>(0), .alive = 0}, MonsterNameLine{.name = static_cast<MonsterId>(0), .alive = 0}};

// The four ways a battle can be laid out.
// Where a newly loaded monster's HP and MP come from: its own record (full), or the slot it is
// loaded into, which keeps the HP and MP of the monster it held before.
enum class MonsterHp : std::uint8_t {
    FromRecord,
    KeptFromSlot,
};

enum class BattleType : std::uint8_t {
    Front,
    Back,
    Pincer,
    Side,
};

// The player's battle settings, as a battle's start reads them from the player's configuration
// (game::Configuration in the party).
struct BattleConfig {
    bool waitMode = true;           // time stops while a command's sub-menu is open
    std::uint8_t speedSetting = 2;  // 0 (fastest) to 7; the config menu offers 0 to 5 and shows them 1-6
    bool gaugeShown = true;
    std::uint8_t magicOrder = 0;    // the spell-order setting, 0 to 7; the config menu offers 0 to 5
    WallpaperId wallpaper = WallpaperId::WALLPAPER_0;  // the windows' wallpaper the player chose

    // How much the speed setting slows the monsters: 255 at the fastest, 24 less for each step.
    constexpr std::uint8_t monsterSpeedFactor() const {
        return static_cast<std::uint8_t>(255 - 24 * speedSetting);
    }
};

// The events that end a battle in a scripted way, set by an attack or by the battle itself.
enum class EndOfBattleEvent : std::uint8_t {
    RanOutOfTime = 1,    // also how Warp and a full sneeze-out end a battle
    GauLeapt,
    BanonFell,
    EndNow,
    RagesLearned,
    FinalBattleNextStage,
};

// Things the last command's execution reports for the counterattack checks. Reset before every
// command.
struct ActionScratch {
    bool countersEnabled = true;                    // something in the action can disable them
    std::optional<BattlerSlot> interceptorGuarding; // the character Interceptor stepped in for
    BattlerSet blackBeltEligible;                   // characters a Black Belt may counter for
    // The targets the action's attacks were last aimed at, as the attack frame remembers them
    // (AttackInFlight::scratch.currentTargets): none for a command that made no attack, such as a spell
    // an Imp could not cast. Mimic remembers them with the command.
    BattlerSet finalTargets;
};

// What the battle remembers for Mimic.
struct MimicMemory {
    CommandAction last;                       // the last command a character used
    std::optional<CommandAction> secondSpell; // its X-Magic second spell, if it was X-Magic
    bool replayJump = false;                  // the last thing was a Jump: Mimic jumps too
    BattlerSet jumpTargets;
};

// How a battle ended without being won or lost.
enum class BattleEndReason : std::uint8_t {
    RanOutOfTime,          // the story's time ran out; also Warp, and every character sneezed away
    GauLeapt,
    EndNow,
    RagesLearned,
    FinalBattleNextStage,  // the final battle moves on to its next stage
    TimerExpired,          // a story countdown reached zero
    EatenByZoneEater,      // Zone Eater swallowed the whole party
};

struct BattleWon {
    friend bool operator==(const BattleWon&, const BattleWon&) = default;
};

// The party fell. `message` is the battle message shown, if any.
struct BattleLost {
    std::optional<std::uint8_t> message;
    friend bool operator==(const BattleLost&, const BattleLost&) = default;
};

struct BattleEnded {
    BattleEndReason reason = BattleEndReason::EndNow;
    std::optional<FormationId> nextFormation;  // the final battle's next stage
    friend bool operator==(const BattleEnded&, const BattleEnded&) = default;
};

using BattleOutcome = std::variant<BattleWon, BattleLost, BattleEnded>;

// The battle messages a battle's end shows.
inline constexpr std::uint8_t kMessageAnnihilated = 41;
inline constexpr std::uint8_t kMessageBanonFell = 54;

// Where the battle loop stopped to wait for a battle script.
enum class ScriptResume : std::uint8_t {
    NextStep,              // nothing left to do but carry on
    FinishAction,          // the rest of a battler's turn
    FinishCounter,         // the rest of a counterattack
    FinishImmediate,       // the rest of an action that interrupted the line
    AfterTheNamesRefresh,  // the rest of the pass, once the monsters' names have been drawn again
};

struct ScriptWait {
    ScriptResume resume = ScriptResume::NextStep;
    std::optional<BattlerSlot> actor;
    std::optional<CommandAction> command;  // the command that ran, for Mimic to remember
};

// The whole of a battle in progress.
// The parts a battle's end plays in, in order (continueBattleEnd() in battle/battle_end.h). Each part
// runs to the battle scripts it asks for and stops there; the next runs once they have played, so the
// frames they take — battle time running — pass between the two.
//   StepBack     a win, and a final stage's end: the acting battler steps back
//   Celebration  a win: the menus close, the fanfare, battle event 1
//   CloseMenus   the Morph supply kept, the Morph meters emptied, the menus closed and disabled, the wait
//   PutAway      the hands put away, the merge, the equipment; then a loss's message, the colosseum's
//                prize, or a win's experience
//   Rewards      a win: each member's rewards, the magic points, the levels and spells, the lores, the
//                dance, the curse
//   Drops        a win: the drops and the gold
//   Over         nothing is left to play
enum class BattleEndPart : std::uint8_t { StepBack, Celebration, CloseMenus, PutAway, Rewards, Drops, Over };

// Which of the two messages a win tells only once it has told: "mastered a new technique" and
// "devised a new blitz". A second technique or blitz learned in the same win is learned untold.
struct AbilityMessagesShown {
    bool swdtech = false;
    bool blitz = false;
};

// What a win has worked out in its earlier parts that its later parts use.
struct WinSoFar {
    std::uint32_t share = 0;        // the experience each ally gets
    std::uint32_t gold = 0;         // the gold, doubled by the first Cat Hood
    std::uint8_t magicPoints = 0;   // the battle's magic points
    bool partyHasMagicite = false;  // the party has found magicite: magic points are earned
    bool catHoodCounted = false;    // a Cat Hood has doubled the gold
    bool magicPointsEarned = false; // someone learned with the magic points, or Terra's supply grew
    bool curseDispelled = false;    // a Cursed Shield's curse was lifted
    AbilityMessagesShown abilityMessages;
};

// A battle's end as far as it has played: the part that runs next, and what the win has worked out.
struct BattleEnding {
    BattleEndPart next = BattleEndPart::StepBack;
    WinSoFar win;
};

struct BattleState {
    std::array<Battler, kBattlerSlots> battlers{};

    // The party the battle was started with. The battle reads and changes it as it goes; at its
    // end the caller takes it back.
    game::Party party;

    Battler& at(BattlerSlot slot) { return battlers[static_cast<std::size_t>(slot.index())]; }
    const Battler& at(BattlerSlot slot) const { return battlers[static_cast<std::size_t>(slot.index())]; }

    // The record party slot `slot`'s loads, rewards and write-back go through: the record in the party that
    // holds its character, or for a slot no record holds, the record past the party's records
    // (PastTheRecords::recordForNoRecord), which an empty slot's hands are made from too.
    game::CharacterRecord& recordOf(BattlerSlot slot) {
        const std::optional<std::size_t>& record = at(slot).record;
        return record ? party.characters[*record] : pastTheRecords.recordForNoRecord;
    }
    const game::CharacterRecord& recordOf(BattlerSlot slot) const {
        const std::optional<std::size_t>& record = at(slot).record;
        return record ? party.characters[*record] : pastTheRecords.recordForNoRecord;
    }

    GameVersion version = GameVersion::US_1_1;
    // The party's z-level on the field as it called the battle, from BattleStart::partyZLevel: a refresh at a
    // loop step through the record below the first reads the status the field's call runs with
    // (recordBelowTheFirstAtALoopStep()).
    std::uint8_t partyZLevel = 0;
    BattleConfig config;
    BattleRng rng;
    // The entries the Chain Saw's kill rolls from (BattleRng::nextFrom()), from
    // BattleStart::chainSawRollEntries: the RNG table's own while the byte the field leaves above
    // the position is 0, the cartridge's bytes past the table otherwise.
    RngEntries chainSawRollEntries = kRngTableEntries;

    // --- the lines --------------------------------------------------------------------------
    BattlerQueue advanceWaitQueue;  // waiting out the pause before acting
    BattlerQueue actionQueue;       // ready to act
    BattlerQueue counterQueue;      // a counterattack to make
    std::deque<Action> immediateActions;  // jump the line: run before anything else
    TopActionSlot topActionSlot;          // which waiting action holds the top place, and its targets
    // The command and attack of the action last made or aimed (actions.h, storedWord()). Four kinds of
    // action are made knowing only their command: an AI's turn, a counterattack script's turn, a
    // stage start's Jump and a morph running out's Revert. Each takes `attackBeingMade` as its attack.
    // A battle starts with both at 0, and so does every later stage of the final battle.
    BattleCommandId commandBeingMade = BattleCommandId::FIGHT;
    std::uint8_t attackBeingMade = 0;
    // The targets of the action being made (actions.h, storedTargets()). Every action made stores them as its
    // targets, so the makers that know none of their own — a battle message, a pose reset, Scan, a story event, a
    // morph running out's Revert, damage over time, the party's escape, and the monsters' byte of a spell no one
    // cast and of status timers running out — store what the battle last aimed with. The start leaves the setup's
    // seated slots over BattleStart::targetsMonstersByteAtEntry for its message, then both bytes at 0.
    TargetsBeingMade targetsBeingMade;

    std::optional<BattlerSlot> actingBattler;     // mid-turn with more actions to take
    std::optional<BattlerSlot> counteringBattler; // mid-counterattack with more to make

    // Quick: the battler taking extra turns, and how many it has left. A count that has just run
    // out reads 0 until the next loop step clears it, and Quick cannot be cast until then.
    std::optional<BattlerSlot> quickTarget;
    std::optional<std::uint8_t> quickTurnsLeft;

    // --- the clocks --------------------------------------------------------------------------
    // The frame count, a byte stepped every frame from BattleStart::frameCount, and its value when battle
    // time last advanced or was held by a sub-menu, which a battle starts at 0. Time advances only when
    // the count is two or more past it, counted in a byte: a count 256 past it waits as one just reached.
    std::uint8_t frameCount = 0;
    std::uint8_t lastTimeUpdateFrame = 0;
    // The play clock's frames: 1 to 60, stepped every frame, a 60 going to 0 before the step; a value
    // above 60 counts on to 255 and round. It starts at BattleStart::playTimeFrames. The Fixed Dice read
    // their third die from it.
    std::uint8_t playClockFrames = 0;
    bool timeStoppedByMenu = false; // a command's sub-menu is open (stops time in wait mode)
    std::uint16_t turnCounter = 0;  // time updates so far
    std::uint16_t battleCounter = 0;  // once every 16 time updates
    std::uint8_t counterPhase = 0;  // which of the 16 timer jobs the next time update runs

    // --- who is where ------------------------------------------------------------------------
    BattlerSet alive;              // the party members and monsters still fighting
    BattlerSet aliveEnemyCharacters;  // party members still fighting, against the party
    int allyCount = 0;             // party members fighting for the party
    int enemyCount = 0;            // monsters and party members fighting against it
    BattlerSet targetableOrPresent;
    BattlerSet joiningAfterAction; // will be on the field once the current action is over
    BattlerSet leavingAfterAction; // will be gone once the current action is over
    BattlerSet countedInBattle = BattlerSet::allCharacters() | BattlerSet::allMonsters();
    BattlerSet monstersStanding;   // monsters still standing on the field
    BattlerSet monstersFallen;     // monsters that have died or fled
    BattlerSet partyLeft;          // characters who have left the battle (escaped, sneezed away)
    BattlerSet partyJustEscaped;   // characters whose escape has just succeeded
    BattlerSet engulfed;           // characters Zone Eater has swallowed
    BattlerSet partyPresentAtStart;
    BattlerSet awayFromTheField;   // jumping, carried off by Palidor, or held in Seize
    BattlerSet statusChanged;      // statuses changed this action: their next command re-aims
    BattlerSet menusToRefresh;
    BattlerSet diedAwaitingCounter;  // died this action and may answer it from their AI
    BattlerSet attackedThisStep;   // were attacked by another battler during this loop step
    BattlerSet counterAiRanThisStep;
    // The monster slots on each side of the field: in a front attack all six on the first, in a back or
    // side attack all six on the second, in a pincer attack each slot by where it stands. Empty slots
    // count too. In a pincer attack, a party attacker's monster targets reach a side when they name
    // any slot on it (battle/targeting.h).
    std::array<BattleSlotMask, 2> pincerSides{};
    std::optional<BattlerSlot> heldByZinger;      // the monster Zinger has taken off the field
    std::optional<BattlerSlot> swallowedByZinger; // the party member that monster swallowed
    BattlerSet flippedByControl;   // controlled monsters and muddled battlers, drawn facing the other way
    BattlerSet aiUntargetable;     // monsters their AI has made impossible to aim at
    BattlerSet invincible;         // monsters their AI has made invincible: damage to them is not taken
    // The elements Forcefield has nullified: an attack whose every element is here does no damage.
    ElementSet elementsNullifiedByForcefield;
    // The battlers facing right. In a side or pincer attack, an attacker hits a target in the
    // back when both face the same way. Set when the battle is laid out and changed as attackers
    // turn to face their targets (battle/battle_layout.h).
    BattlerSet facingRight;
    // Whom the last animation shown was aimed at. A Jump's landing turns the jumper toward these
    // rather than toward its own targets.
    BattlerSet animationTargets;
    std::optional<BattlerSlot> morphedBattler;    // the character in Morph
    // Morph's meter (battle/morph.h): full at 65,535, and run down by morphCounterSpeed on every time
    // update. Its high byte is the meter shown.
    std::uint16_t morphCounter = 0;
    std::uint16_t morphCounterSpeed = 0;

    // Each party slot's equipment-change flag, by slot: while it is not zero, the battle's next step
    // works out what that party member holds again and zeroes it (applyEquipmentChanges()). The
    // battle's Item menu sets it to 1; Imp going on or coming off, and Rage coming off, add one to it as
    // a sixteen-bit number with the next slot's flag above it (statusChangeAsksForEquipmentRefresh());
    // an Ogre Nix breaking adds one to it alone (brokenWeaponAsksForEquipmentRefresh()). The opening
    // zeroes all four; a final-battle stage after the first starts them at kEquipmentChangeFlagFilled.
    std::array<std::uint8_t, kPartySlots> equipmentChangeFlags{};
    // The battle's copy of the windows' wallpaper, the byte above the fourth slot's flag: each stage's
    // start lays it from `config.wallpaper`, after the start's statuses are put on. A status change in
    // the fourth slot whose flag stands at $FF carries one into it.
    std::uint8_t menuWindowDesign = 0;

    std::optional<BattlerSlot> rouletteTarget;    // Roulette's choice, struck by Doom on its beat
    std::optional<BattlerSlot> doomGaze;          // Doom Gaze, whose HP outlasts the battle
    // Party members taken from the party by Possess or blown away by Bababreath: they leave it
    // when the battle ends.
    BattlerSet takenFromTheParty;

    // --- the battle's flags ------------------------------------------------------------------
    bool runActionQueued = false;   // the party-escape action is already waiting
    bool monsterListChanged = false;
    bool preemptive = false;
    bool actorStillActing = false;  // the current battler has more of its turn to take
    bool counterattackRunning = false;
    // The party cannot run (a pincer with monsters on both sides, a party member fighting the party,
    // or a monster that cannot be run from); a monster that cannot be run from also stops Warp and the
    // Smoke Bomb.
    bool cannotRun = false;
    bool escapeBlockedByMonster = false;
    bool backAttack = false;
    bool mimicking = false;         // the next action created is Mimic's: it costs no MP
    bool menusDisabled = false;
    // A battle menu window is open or closing, the graphics program's flag (w7e7bca): set as the window opens, a frame
    // after a menu is asked for, and cleared as its close ends, 13 to 47 frames after the command's record lands or
    // the battle closes the menu. A name update draws nothing while it is set. The battle sets it as it asks for a menu
    // and clears it at a record's intake and as it closes a menu; a host that holds the window — the presentation that
    // draws it, or a recording — writes the flag over.
    bool menuWindowOpen = false;
    bool endTurnAfterAction = false;  // Sonic Dive: the battler's turn ends with this action
    bool battleMayNotEnd = false;   // a hidden monster is about to reappear
    bool partyRunning = false;      // the player is holding the run buttons
    std::uint8_t runDifficulty = 0;
    // How many lines the list of monsters' names holds, at most four: one per name among the
    // monsters still fighting whose name is shown. Worked out with the run difficulty.
    std::uint8_t monsterNamesListed = 0;
    // The monsters' name list as the battle last built it for the graphics program ($200D-$201C, UpdateMonsterGfxBuf
    // battle_main.asm:15169-15262): at the start and at each pass that finds the monster list changed, with the run
    // difficulty (refreshRunDifficulty()). A death changes it only when the next such pass rebuilds it.
    MonsterNameLines monsterNameData{};
    // The list as the graphics program last drew it (its buffer w7eebff): the data when a name update drew it or a
    // record's intake closed a menu, the console's power-on zeros before any. A name update whose data differs from it,
    // with no menu open, draws and spends a frame (UpdateMonsterNames btlgfx_main.asm:321-337); one whose data matches
    // spends none.
    MonsterNameLines monsterNamesDrawn = kMonsterNamesDrawnAtPowerOn;
    // Whether the last command left the battlers away from the field (awayFromTheField) out of
    // reach: true unless it made an attack aimed at its own attacker. A monster's script aims by it.
    bool awayFromTheFieldUnreachable = true;
    bool colosseum = false;
    std::optional<ItemId> colosseumWager;  // the item the player bet: given up win or lose
    std::optional<ItemId> colosseumPrize;  // what winning the match earns
    std::optional<MonsterId> colosseumOpponent;
    BattleType battleType = BattleType::Front;
    FormationId formation{};               // the formation being fought
    // The monster slots a monster was loaded into, bit k for monster slot k. A start loads into an empty
    // byte; a formation change moves what the byte held up six places first, so after a change bits 6 and
    // 7 are the first two slots of the formation before. The monsters-dead test of a monster's script reads
    // it whole (ai_conditions.cpp).
    std::uint8_t monsterSlotsLoaded = 0;
    // Where the monsters being loaded take their HP and MP from: their records at a start, and at a
    // formation change whatever the change asked for, which stays until the next one.
    MonsterHp monsterHp = MonsterHp::FromRecord;
    // The formation the battle began with. In the final battle it stays the first stage's.
    FormationId startingFormation{};
    // The battle's background: the field's at the start, changed by a dance alone, and kept as the stage before left
    // it at a later final-battle stage. The dance that matches the battlefield reads it; what is drawn is
    // backgroundShown.
    BattleBackgroundId background{};
    // The scripted setup in force (data/char_ai.h): the formation's own when its setup is turned on, or Gau coming
    // back from the Veldt (CharAiId::GAU_VELDT), as the start seats the party (setupInForce(),
    // battle/party_setup.h); none when no setup is in force. The start and each final-battle stage's start write it,
    // and a formation change writes the new formation's. The monsters it leaves in reach are read from it; how the
    // party is shown is worked out from it at the start and at each stage (the scene below).
    std::optional<CharAiId> scriptedSetup;
    // The scene: how the presentation shows the party. Worked out as the battle starts, and again as each later
    // final-battle stage starts, from the setup in force and the slots a record holds (showTheParty(),
    // battle/party_setup.h), and kept as it is through a formation change.
    //
    // The party slots shown as in the party, and the slot shown as an enemy. The HUD's party lines read them
    // (hudLineOrder(), battle/presentation.h), as the entry and victory animations, a member's facing, the
    // targeting and the menu cursor do. They differ from Battler::present and Battler::actsAsEnemy, which the
    // setup gives every seat it fills: a seat no record holds is shown in the party and not as an enemy, and a
    // record holding Kefka's last form is shown out of the party.
    BattlerSet slotsShownInTheParty = BattlerSet::allCharacters();
    std::optional<BattlerSlot> slotShownAsAnEnemy;
    // The place the setup's cast stands each party slot on, whatever its row (layOutParty(),
    // battle/battle_layout.h), or none where no cast entry with a place went to the slot.
    std::array<std::optional<PartyPlace>, kPartySlots> castPlaces{};
    // Whether the HUD hides the party's lines (hudLineOrder()): the flag for its names of the setup in force, or of
    // the formation's own setup byte when none is in force.
    bool partyLinesHidden = false;
    // The background the battle is shown on, the presentation's own: a copy of the battle's at the opening and the
    // stage before's stepped by one at a later final-battle stage, with the setup's over it when the setup names
    // one; a dance moves it to the dance's background unless the run a dance reads keeps the one shown
    // (danceKeepsBackground(), data/battle_gfx_tables.h), past the named backgrounds too. The previews draw it, and
    // the party stands on the Magitek train's lines when it is the train.
    BattleBackgroundId backgroundShown{};
    // The byte after the background, the field's battle flags and the seven bytes after them, from
    // BattleStart, as the battle has written them so far: the start clears the flags' Gau bit where Gau cannot
    // turn up now, Gau turning up clears it, and a spell order of 6 or 7 writes spell numbers over all nine
    // (battle/spell_lists.h). The flags are read where the battle reads them: Leap, experience, Gau, the
    // victory fanfare.
    std::uint8_t byteAfterTheBackground = 0;
    FieldBattleFlags fieldFlags;
    std::array<std::uint8_t, kBytesAfterTheFieldFlags> bytesAfterTheFieldFlags{};
    // The cells of the field's direct page the battle has written (battle/field_direct_page.h).
    FieldDirectPageWrites fieldDirectPage;
    // The field's equipment effects, from BattleStart::fieldEquipmentEffects, with the field effects of every
    // piece each equipment refresh sums OR'd in (applyDerivedStats(), battle/party_setup.h): nothing in the
    // battle clears or reads them. A seat the field did not sum adds its own — a cast member out of the party,
    // Gau coming back from the Veldt, the items the record place of a seat no record holds names.
    FieldEffectSet fieldEquipmentEffects;
    bool finalBattleChain = false;
    // In the final battle, where the background scrolls to as a stage after the first arrives.
    std::optional<std::uint8_t> finalBattleScroll;
    std::optional<EndOfBattleEvent> endOfBattleEvent;
    // The level the last attack was made at (AttackInFlight::attackerLevel), kept until an action
    // makes another; a condemned count that starts is worked out from it. 20 as the battle starts. A
    // party member's equipment refresh writes it too: after an equipment change it is the hit rate of
    // what the last member refreshed holds in the shield hand, a second weapon's, the empty hand's 200,
    // or 0 (docs/Bugs.md).
    std::uint8_t lastAttackLevel = 20;
    // The attacker's stat the last attack was made with (AttackInFlight::attackerStat), kept as the level
    // is: an attack whose setup sets no stat of its own — Possess's — is made with it.
    std::uint8_t lastAttackStat = 0;
    // Whether the last record loaded was a physical hit's, which the counterattack check tests (Retort,
    // Interceptor and a Black Belt answer a physical hit only). An action that makes an attack sets it, and
    // so does a command being aimed as it is queued (ActionExecutor::aim()); an action that makes no attack
    // keeps it. The original holds it in a byte an equipment refresh also writes: the start sets it, then
    // each party member's refresh, there and after an equipment change, leaves it as whether that member's
    // stamina is odd.
    bool lastAttackPhysical = false;

    // The battle switches, as the battle started with them; monster AI changes them as it goes,
    // and the battle hands them back when it ends.
    game::BattleSwitches switches;
    // The variables the monsters' scripts share for this battle alone. 0 as the battle starts.
    std::array<std::uint8_t, kAiBattleVariables> battleVariables{};

    // Facts about the party and the story the battle's end depends on.
    bool gauRecruited = false;      // Gau is one of the characters the party can field now
    bool gauObtained = false;       // Gau has joined the party at least once
    bool shadowStays = false;       // Shadow will not walk off after this battle
    bool shadowAvailable = false;
    // A story countdown ran out: the field's switch game::kTimerExpiredSwitch, which the battle starts with
    // and its end check reads; the host sets it on the frame a countdown runs out.
    bool eventTimerExpired = false;

    // Facts about the story that shape the party's commands.
    bool magicOnly = false;         // only magic works here (Fanatics' Tower)
    bool morphAvailable = false;    // Terra can Morph
    bool permanentMorph = false;    // Terra stays morphed for the whole battle
    bool morphLastsTwiceAsLong = false;  // Morph's meter runs down at half the speed

    // The party's items and what it knows.
    BattleInventory inventory;
    // The items the party has come away with, waiting to be merged into `inventory`
    // (battle/items_obtained.h).
    ItemsObtained itemsObtained;
    RelicEffect2Set partyRelicEffects2;   // every party member's second relic effects together
    BattlerSet espersSummoned;            // party members who have summoned their esper this battle
    int swdtechsKnown = 0;
    int blitzesKnown = 0;
    int loresKnown = 0;
    std::array<std::optional<DanceId>, 8> dancesKnown{};  // by DanceId; empty where not known
    std::vector<MonsterId> ragesKnown;                    // in MonsterId order
    // The dance last chosen from the menu, which a dancer with none of its own dances: Wind Song until the
    // menu chooses one, and none once a record carries a dance of none, which the battle menu does not
    // write.
    std::optional<DanceId> lastDance = DanceId::WIND_SONG;
    // The background a dance of none switches the battlefield to on heads, from
    // BattleStart::noDanceBackground.
    BattleBackgroundId noDanceBackground{};
    // What lies past the party's records (battle/past_the_records.h), from BattleStart::pastTheRecords, as the
    // battle has read and written it so far.
    PastTheRecords pastTheRecords;
    // The actor the frame's work last left below the first record this tick, or empty when it left the frame
    // interrupt's byte standing: the look refresh's sheet load the presentation hands in
    // (BattleInput::actorLeftBelowTheRecords), then whatever the battle's own work writes over it as it runs — a
    // command taken in, a run roll, a damage-over-time action queued, a menu opened (battle/past_the_records.h).
    std::optional<std::uint8_t> actorLeftBelowTheRecords;
    // Each party member's statuses as the battle last told its presentation them: copied from the members'
    // statuses after every action's checks and as a jumper leaves the ground (copyStatusesForThePresentation(),
    // battle/battle_core.h). A status that changes at any other moment shows here from the next copy on. The
    // party's looks read these (battle/party_looks.h).
    std::array<StatusSet, kPartySlots> statusesForThePresentation{};
    // The character properties the battle reads for every actor byte, from BattleStart::characterProperties.
    std::span<const CharacterBaseStats, kActorBytes> characterProperties = compiledCharacterProperties();
    // The esper properties the battle reads for every esper number, from BattleStart::esperProperties.
    std::span<const EsperProperties, kEsperNumbers> esperProperties = compiledEsperProperties();
    // The command properties the battle reads for every command byte, from BattleStart::commandProperties.
    std::span<const BattleCommandProperties, kCommandBytes> commandProperties = compiledBattleCommandProperties();
    // The spell-order run the battle reads for each setting, from BattleStart::magicOrderRun.
    MagicOrderRun magicOrderRun = compiledMagicOrderRun();
    // The random pick's run its two tests read for every command byte, from BattleStart::randomPickRun.
    RandomPickRun randomPickRun = compiledRandomPickRun();
    // The experience run the level check reads at a win, from BattleStart::levelUpExpRun.
    LevelUpExpRun levelUpExpRun = compiledLevelUpExpRun();
    // The item table's run the win's drop reads for every fallen slot, from BattleStart::monsterItemsRun.
    MonsterItemsRun monsterItemsRun = compiledMonsterItemsRun();
    // The run a dance reads for the background shown, from BattleStart::danceKeptRun.
    DanceKeptRun danceKeptRun = compiledDanceKeptRun();

    // What the battle's actions have used up or learned so far.
    BattlerSet desperationUsed;                           // party members who have used theirs
    std::bitset<game::kLores> loresLearned;               // lores Strago saw this battle, Condemned first
    std::optional<BattlerSlot> lastRager;                 // the party member who last used Rage
    std::uint16_t golemHp = 0;                            // the Golem's HP left; 0 with no Golem
    // A Launcher's or Super Ball's hits still to come, made by resolveReflectedAttack()
    // (battle/attack.h). The count belongs to the battle, not the command: one left standing when a
    // hit finds no one to aim at stays, and while it does every attack stops after its attacker
    // effect, before its hit check.
    std::optional<int> extraHits;
    // Party members who come away from the action holding Battler::itemInHand: once the action is
    // over, the item joins the items obtained.
    BattlerSet holdingItem;

    // The commands the player has finished choosing, waiting for the battle to take them in
    // (battle/player_intake.h).
    std::deque<PlayerAction> chosenActions;

    // The jump past a table the battle's step reached (battle/past_a_table.h): a level-up's esper bonus or a command
    // past its table. Empty in a battle that jumps past nothing. The step that records one does nothing more, and
    // the battle is run on from the step's start by the cartridge's own battle program (battle/battle_sim.h).
    std::optional<JumpPastATable> handedToTheCartridge;

    // In the final battle, the record indices of the party members waiting to take a fallen
    // fighter's place, in the order the player chose them.
    std::deque<std::size_t> finalBattleReserve;

    // What the battle's end changed: Gau has just turned up, Shadow has walked off, Gau has leapt.
    bool gauJoining = false;
    bool shadowLeftParty = false;
    bool gauLeftParty = false;   // Gau leapt: he leaves the party once the battle is handed back
    bool noVictoryFanfare = false;

    std::optional<BattleOutcome> outcome;
    // How far the battle's end has played, from the first call of continueBattleEnd()
    // (battle/battle_end.h) on; empty before the battle has an outcome.
    std::optional<BattleEnding> ending;

    ActionScratch scratch;
    MimicMemory mimic;

    // Requests for the presentation, in order. The host drains them every frame.
    std::vector<BattleRequest> requests;

    // Set while the battle loop waits for a battle script to finish.
    std::optional<ScriptWait> waitingForScript;
};

}  // namespace ostinato::battle
