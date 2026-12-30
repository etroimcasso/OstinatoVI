#include "battle/battle_start.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <utility>
#include <variant>

#include "battle/actions.h"
#include "battle/battle_core.h"
#include "battle/battle_inventory.h"
#include "battle/battle_layout.h"
#include "battle/party_setup.h"
#include "data/battle_tables.h"
#include "data/char_ai.h"
#include "data/formations.h"
#include "data/monster_items.h"
#include "data/monster_properties.h"
#include "data/monster_special_anim.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/text_class.h"

namespace ostinato::battle {

namespace {

// The colosseum's formations are the last two.
constexpr FormationId kFirstColosseumFormation = FormationId::UNUSED_574;

// Doom Gaze's formation: his HP carries over from one meeting to the next.
constexpr FormationId kDoomGazeFormation = FormationId::DOOM_GAZE;

constexpr int kConditionalBattles = 8;

// Monster names are compared eight bytes at a time, eight bytes into the name table per monster.
constexpr std::size_t kComparedNameBytes = 8;

// The battle-type rates are the fifth row of the four-way rate table.
constexpr std::size_t kBattleTypeRates = 4;

// The preemptive-strike chance, out of 256: 32 in a front attack and 56 in a side attack, doubled
// by a Gale Hairpin. The battle type is doubled for the table the battle type's effect is chosen
// from, and the chance is that doubled number times four, with 32 set.
constexpr int kPreemptiveBase = 32;
constexpr int kPreemptivePerBattleType = 8;

// A monster's stamina: 16, plus one for each 512 of its maximum HP, up to 40.
constexpr int kMonsterStaminaBase = 16;
constexpr int kMonsterStaminaMax = 40;
constexpr int kHpPerStaminaPoint = 512;

// A monster's vigor: 56 to 63.
constexpr int kMonsterVigorBase = 56;
constexpr int kMonsterVigorSpread = 8;

// How far apart the starting gauges are spread: 8 steps per place in the random order, and 16 more
// for every slot left empty.
constexpr int kGaugeStepsPerPlace = 8;
constexpr int kGaugeStepsPerEmptySlot = 16;

// The battle messages the opening shows.
constexpr std::uint8_t kMessagePreemptive = 34;
constexpr std::uint8_t kMessageBackAttack = 35;
constexpr std::uint8_t kMessageSideAttack = 36;
constexpr std::uint8_t kMessagePincerAttack = 37;

constexpr std::uint8_t kStatMax = 255;

// The statuses a won final-battle stage takes off the fighters going on to the next.
const StatusSet kClearedBetweenStages = StatusSet::of(StatusId::DANCE, StatusId::RAGE, StatusId::CHANT);

// The lasting statuses a party member's record keeps from the fourth status byte.
const StatusSet kRecordedFromFourthByte = StatusSet::of(StatusId::INTERCEPTOR, StatusId::FLOAT);

// The first status byte, all of which the record keeps.
const StatusSet kFirstStatusByte =
    StatusSet::of(StatusId::BLIND, StatusId::ZOMBIE, StatusId::POISON, StatusId::MAGITEK, StatusId::INVISIBLE,
                  StatusId::IMP, StatusId::PETRIFY, StatusId::DEAD);

template <typename Visit>
void forEachSlotLastFirst(Visit visit) {
    for (int index = kBattlerSlots - 1; index >= 0; --index) {
        visit(BattlerSlot::fromIndex(index));
    }
}

StatusSet unionOf(StatusSet a, const StatusSet& b) {
    for (std::size_t i = 0; i < a.bytes.size(); ++i) {
        a.bytes[i] = static_cast<std::uint8_t>(a.bytes[i] | b.bytes[i]);
    }
    return a;
}

StatusSet intersectionOf(StatusSet a, const StatusSet& b) {
    for (std::size_t i = 0; i < a.bytes.size(); ++i) {
        a.bytes[i] = static_cast<std::uint8_t>(a.bytes[i] & b.bytes[i]);
    }
    return a;
}

ElementSet unionOf(ElementSet a, ElementSet b) { return ElementSet{static_cast<std::uint8_t>(a.bits | b.bits)}; }

}  // namespace

// --- the formation -------------------------------------------------------------------------------

FormationId chooseFormation(BattleState& state, FormationRef asked) {
    for (int row = kConditionalBattles - 1; row >= 0; --row) {
        if (!state.switches.isSet(game::kConditionalBattleSwitches + row)) {
            continue;
        }
        const ConditionalBattle& conditional = getConditionalBattle(static_cast<std::size_t>(row));
        if (conditional.trigger.raw == asked.raw) {
            asked = conditional.replacement;
        }
    }
    FormationId formation = asked.formationId();
    if (asked.randomizePlus3()) {
        formation = static_cast<FormationId>(static_cast<int>(formation) + (state.rng.next() & 3));
    }
    return formation;
}

namespace {

PartyLineup lineupFor(const BattleState& state, const BattleStart& start, const FormationAux& aux,
                      FinalBattleStage stage) {
    PartyLineup lineup;
    if (state.finalBattleChain) {
        lineup.fighters = stage;
    } else if (state.startingFormation >= kFirstColosseumFormation) {
        lineup.fighters = ColosseumFighter{.fighter = start.colosseum.value_or(ColosseumMatch{}).fighter};
    } else {
        lineup.fighters = CurrentParty{};
    }
    if (aux.characterAiEnabled()) {
        lineup.scriptedSetup = static_cast<CharAiId>(aux.characterAiIndex());
    }
    return lineup;
}

// --- the monsters --------------------------------------------------------------------------------

// The eight bytes of the name table a monster's name is compared by.
std::span<const std::uint8_t> nameKey(const TextCorpus& text, MonsterId monster) {
    const std::span<const std::uint8_t> names = text.rawBytes(TextClass::MONSTER_NAME);
    const std::size_t at = static_cast<std::size_t>(monster) * kComparedNameBytes;
    if (at + kComparedNameBytes > names.size()) {
        return {};
    }
    return names.subspan(at, kComparedNameBytes);
}

// The monster whose line in the list of names the monster in `slot` shares: the monster in the
// highest slot loaded so far — itself included — whose name compares equal.
MonsterId nameGroupFor(const BattleState& state, BattlerSlot slot, const TextCorpus& text) {
    const MonsterId own = *state.at(slot).monster;
    const std::span<const std::uint8_t> key = nameKey(text, own);
    if (key.empty()) {
        return own;
    }
    for (int position = kMonsterSlots - 1; position >= 0; --position) {
        const Battler& other = state.at(BattlerSlot::monster(position));
        if (!other.monster) {
            continue;
        }
        const std::span<const std::uint8_t> otherKey = nameKey(text, *other.monster);
        if (std::equal(key.begin(), key.end(), otherKey.begin(), otherKey.end())) {
            return *other.monster;
        }
    }
    return own;
}

// The monster's nature, the byte its record keeps beside its metamorph: dying at zero MP, its name
// hidden, human, the Imp critical and undead. A Rage takes all of it, over what the party member's
// equipment gave (human always, undead with a Relic Ring), until the equipment is next refreshed.
void loadMonsterNature(Battler& battler, const MonsterProperties& record) {
    battler.diesAtZeroMp = record.traitFlags.has(MonsterTraitFlag::DIES_AT_ZERO_MP);
    battler.nameHidden = record.traitFlags.has(MonsterTraitFlag::DONT_DISPLAY_NAME);
    battler.human = record.traitFlags.has(MonsterTraitFlag::HUMAN);
    battler.impCritical = record.traitFlags.has(MonsterTraitFlag::IMP_CRITICAL);
    battler.undead = record.traitFlags.has(MonsterTraitFlag::UNDEAD);
}

// A monster with first strike, on the field when the battle opens, acts before anyone: its gauge
// is full, its advance wait as good as done, and the battle menus stay shut until a battler has
// finished its turn.
void checkFirstStrike(BattleState& state, BattlerSlot slot) {
    Battler& battler = state.at(slot);
    if (!battler.monsterFlags.has(MonsterBattleFlag::FIRST_STRIKE) || !battler.present) {
        return;
    }
    battler.atbStopped = true;
    battler.gauge.setMeter(0);
    battler.advanceWaitCounter = static_cast<std::uint16_t>(0xFF00 | (battler.advanceWaitCounter & 0x00FF));
    joinAdvanceWaitLine(state, slot);
    state.menusDisabled = true;
}

}  // namespace

StatusSet loadMonsterTraits(Battler& battler, MonsterId id) {
    const MonsterProperties& record = getMonsterProperties(id);
    battler.specialAttack = record.specialAttack;
    battler.elementsWeak = unionOf(battler.elementsWeak, record.weakElements);
    for (std::size_t i = 0; i < record.blockedStatuses.bytes.size(); ++i) {
        battler.inflictableStatuses.bytes[i] =
            static_cast<std::uint8_t>(battler.inflictableStatuses.bytes[i] & ~record.blockedStatuses.bytes[i]);
    }

    // The record's third status byte opens with the monster's flying flag, which is Float; the
    // fourth byte's first bit is the True Knight cover effect, and only Reraise and Float of it are
    // statuses a monster starts with.
    const StatusSet& innate = record.innateStatuses;
    const bool flies = (innate.bytes[2] & 0x01) != 0;
    StatusSet starts{{innate.bytes[0], innate.bytes[1], static_cast<std::uint8_t>(innate.bytes[2] & 0xFE), 0}};
    if (flies || innate.has(StatusId::FLOAT)) starts.set(StatusId::FLOAT);
    if (innate.has(StatusId::RERAISE)) starts.set(StatusId::RERAISE);
    if ((innate.bytes[3] & 0x01) != 0) {
        battler.relicEffects4.set(RelicEffect4::PROTECT_WEAK_ALLIES);
    }

    // The second and third status bytes stay on it, as equipment keeps statuses on a party member;
    // the flying flag there is Float.
    StatusSet held{{0, innate.bytes[1], static_cast<std::uint8_t>(innate.bytes[2] & 0xFE), 0}};
    if (flies) held.set(StatusId::FLOAT);
    battler.equipmentStatuses = unionOf(battler.equipmentStatuses, held);

    battler.elementsAbsorbed = unionOf(battler.elementsAbsorbed, record.absorbElements);
    battler.elementsNullified = unionOf(battler.elementsNullified, record.nullifyElements);
    battler.metamorph = record.metamorph;
    loadMonsterNature(battler, record);
    return starts;
}

void loadMonster(BattleState& state, ActionExecutor& executor, BattlerSlot slot, MonsterId id,
                 const TextCorpus& text, MonsterHp hp) {
    Battler& battler = state.at(slot);
    const MonsterProperties& record = getMonsterProperties(id);
    battler.monster = id;
    battler.fightsAs = id;
    battler.aiScript = static_cast<std::uint16_t>(id);
    executor.initAi(state, slot);
    const MonsterItems& items = getMonsterItems(id);
    battler.rareSteal = items.rareSteal;
    battler.commonSteal = items.commonSteal;
    battler.nameGroup = nameGroupFor(state, slot, text);

    battler.defense = record.defense;
    battler.magicDefense = record.magicDefense;
    battler.experience = record.experience;
    battler.gold = record.gold;
    if (hp == MonsterHp::FromRecord) {
        battler.mp = battler.maxMp = record.mp;
        battler.hp = battler.maxHp = record.hp;
        if (state.startingFormation == kDoomGazeFormation) {
            state.doomGaze = slot;
            if (const std::uint16_t remembered = state.switches.doomGazeHp(); remembered != 0) {
                battler.hp = remembered;
            }
        }
    }
    battler.stamina = static_cast<std::uint8_t>(
        std::min(kMonsterStaminaMax, kMonsterStaminaBase + battler.maxHp / kHpPerStaminaPoint));
    battler.weaponHand.battlePower = record.attackPower;
    battler.weaponHand.item = record.attackGraphic;
    battler.evadeFactor = hitCheckFactor(record.evade);
    battler.magicBlockFactor = hitCheckFactor(record.magicBlock);
    battler.weaponHand.hitRate = record.hitRate;
    battler.level = record.level;
    battler.speed = record.speed;
    battler.magicPower = static_cast<std::uint8_t>(std::min<int>(kStatMax, record.magicPower + record.magicPower / 2));

    const std::uint8_t special = record.innateStatuses.bytes[3];
    battler.triggers.monsterRunic = battler.triggers.monsterRunic || (special & 0x02) != 0;
    battler.triggers.piranha = battler.triggers.piranha || (special & 0x80) != 0;
    battler.monsterFlags = record.battleFlags;
    battler.statusesToSet = loadMonsterTraits(battler, id);
    battler.specialAttackAnimation = monsterSpecialAnim(id);
    checkFirstStrike(state, slot);
    battler.vigor = static_cast<std::uint8_t>(kMonsterVigorBase + (state.rng.next() & (kMonsterVigorSpread - 1)));
    applyDeathAndPoisonImmunity(battler);
}

namespace {

// Loads the formation's monsters into their slots, from the last slot to the first, each with the HP and
// MP `state.monsterHp` names, and marks each slot loaded in `state.monsterSlotsLoaded`.
void loadMonsters(BattleState& state, ActionExecutor& executor, const TextCorpus& text) {
    const Formation& formation = getFormation(state.formation);
    for (int position = kMonsterSlots - 1; position >= 0; --position) {
        state.at(BattlerSlot::monster(position)).present = formation.isPresent(static_cast<std::size_t>(position));
    }
    for (int position = kMonsterSlots - 1; position >= 0; --position) {
        const auto at = static_cast<std::size_t>(position);
        std::optional<MonsterId> monster;
        if (state.colosseum) {
            // A colosseum match puts its opponent in every slot whose monster number is below 256.
            if ((formation.monsterIdHigh & (1u << at)) == 0 && state.colosseumOpponent) {
                monster = state.colosseumOpponent;
            }
        } else if (!formation.slotEmpty(at)) {
            monster = formation.monsterId(at);
        }
        if (monster) {
            loadMonster(state, executor, BattlerSlot::monster(position), *monster, text, state.monsterHp);
            state.monsterSlotsLoaded = static_cast<std::uint8_t>(state.monsterSlotsLoaded | (1u << at));
        }
    }
}

// --- the battle type -----------------------------------------------------------------------------

// The battle types are bits $10 front, $20 back, $40 pincer, $80 side of the formation's mask.
constexpr std::uint8_t kFront = 0x10;
constexpr std::uint8_t kBack = 0x20;
constexpr std::uint8_t kPincer = 0x40;
constexpr std::uint8_t kSide = 0x80;
constexpr int kAlliesForSideAttack = 3;

std::uint8_t onlyIfAnyLeft(std::uint8_t possible, std::uint8_t keep) {
    return (possible & keep) != 0 ? static_cast<std::uint8_t>(possible & keep) : possible;
}

}  // namespace

// One of the possible battle types, weighted by the battle-type rates: side, pincer, back and
// front in that order of the table's row.
BattleType chooseBattleType(BattleState& state, std::uint8_t possible) {
    if (state.partyRelicEffects2.has(RelicEffect2::PREVENT_BACK_PINCER)) {
        possible = onlyIfAnyLeft(possible, kFront | kBack | kSide);
        possible = onlyIfAnyLeft(possible, kFront | kPincer | kSide);
    }
    if (state.allyCount < kAlliesForSideAttack) {
        possible = onlyIfAnyLeft(possible, kFront | kBack | kPincer);
    }
    constexpr std::array<std::uint8_t, 4> kByWeight{kSide, kPincer, kBack, kFront};
    constexpr std::array<BattleType, 4> kTypeByWeight{BattleType::Side, BattleType::Pincer, BattleType::Back,
                                                      BattleType::Front};
    std::array<bool, 4> offered{};
    for (std::size_t i = 0; i < kByWeight.size(); ++i) {
        offered[i] = (possible & kByWeight[i]) != 0;
    }
    const std::optional<std::size_t> picked =
        pickWeighted(state.rng, kRandomBitRates[kBattleTypeRates].weights, offered);
    return picked ? kTypeByWeight[*picked] : BattleType::Front;
}

void applyBattleType(BattleState& state, const FormationAux& aux) {
    if (state.battleType != BattleType::Front) {
        state.fieldFlags.clearGauMayAppear();
    }
    switch (state.battleType) {
        case BattleType::Front:
        case BattleType::Side: {
            if (state.menusDisabled || aux.preemptiveDisabled()) {
                break;
            }
            int chance = kPreemptiveBase | (static_cast<int>(state.battleType) * kPreemptivePerBattleType);
            if (state.partyRelicEffects2.has(RelicEffect2::RAISE_PREEMPTIVE_RATE)) {
                chance *= 2;
            }
            if (state.rng.next() < chance) {
                state.preemptive = true;
            }
            break;
        }
        case BattleType::Pincer:
            for (int position = 0; position < kPartySlots; ++position) {
                state.at(BattlerSlot::character(position)).backRow = false;
            }
            state.backAttack = true;
            break;
        case BattleType::Back:
            for (int position = 0; position < kPartySlots; ++position) {
                Battler& battler = state.at(BattlerSlot::character(position));
                battler.backRow = !battler.backRow;
            }
            state.backAttack = true;
            break;
    }
    // The picture shows each party member in the row the battle type left it in.
    for (int position = 0; position < kPartySlots; ++position) {
        Battler& battler = state.at(BattlerSlot::character(position));
        battler.backRowShown = battler.backRow;
    }
}

// --- the gauges ----------------------------------------------------------------------------------

// Where each battler's gauge starts. The ten slots are given the places 0-9 in a random order; a
// slot's place spreads it from the others. A gauge already set (a first strike) keeps its value,
// and a final-battle stage after the first leaves every gauge to fill from nearly full.
void fillStartingGauges(BattleState& state) {
    int emptySlots = 0;
    for (const Battler& battler : state.battlers) {
        if (!battler.present) {
            ++emptySlots;
        }
    }
    BattlerSet placesLeft = BattlerSet::allCharacters() | BattlerSet::allMonsters();
    forEachSlotLastFirst([&](BattlerSlot slot) {
        const BattlerSlot drawn = *state.rng.pickFrom(placesLeft);
        placesLeft.remove(drawn);
        const int spread = drawn.index() * kGaugeStepsPerPlace;

        Battler& battler = state.at(slot);
        if (battler.gauge.meter() != 0xFF || state.finalBattleScroll) {
            return;
        }
        const bool enemySide = slot.isMonster() || battler.actsAsEnemy;
        int start = 0;
        auto random = [&] {
            int value = battler.speed + state.rng.below(battler.speed);
            value = std::min<int>(kStatMax, value);
            if (value < kStatMax) value = std::min<int>(kStatMax, value + spread);
            if (value < kStatMax) value = std::min<int>(kStatMax, value + emptySlots * kGaugeStepsPerEmptySlot);
            return value;
        };
        if (enemySide) {
            start = state.preemptive || state.battleType == BattleType::Side ? 1 : random();
        } else {
            if (state.preemptive || state.battleType == BattleType::Side) {
                return;  // left nearly full: the party acts first
            }
            start = state.battleType == BattleType::Front ? random() : spread;
        }
        battler.gauge.setMeter(static_cast<std::uint8_t>(start == kStatMax ? kStatMax : start + 1));
    });
}

void changeFormation(BattleState& state, ActionExecutor& executor, FormationId formation, MonsterHp hp,
                     const TextCorpus& text, const MonsterSprites& sprites) {
    state.formation = chooseFormation(state, FormationRef::of(formation));
    // The new formation's own bytes are copied again (Cmd_20 :13217, LoadBattleProp :7973-7977): its setup, or none,
    // replaces the one in force, Gau's coming back included.
    const FormationAux& aux = getFormationAux(state.formation);
    state.scriptedSetup = aux.characterAiEnabled() ? std::optional<CharAiId>(static_cast<CharAiId>(aux.characterAiIndex()))
                                                   : std::nullopt;
    // Every monster slot starts over: off the field and out of every stance (both bytes of flags
    // cleared), nothing pending but the start's recalculations, no monster in it yet.
    for (int position = kMonsterSlots - 1; position >= 0; --position) {
        Battler& battler = state.at(BattlerSlot::monster(position));
        battler.present = false;
        battler.takesMenuInput = false;
        battler.inBattleMenu = false;
        battler.atbStopped = false;
        battler.heldByStatus = false;
        battler.actionQueued = false;
        battler.heldByControl = false;
        battler.menuMayOpen = false;
        battler.requeuePending = false;
        battler.emptyGaugeAfterAction = false;
        battler.backRow = false;
        battler.dotActionPending = false;
        battler.instantDeathProtected = false;
        battler.defending = false;
        battler.skipAdvanceWait = false;
        battler.triggers = {};
        battler.monster.reset();
        battler.pendingUpdates = PendingUpdates{.enabledMagic = true,
                                                .startCondemned = true,
                                                .stopCondemned = true,
                                                .commandList = true,
                                                .speed = true};
        battler.nearFatalSpellAvailable = true;
        battler.airAnchored = false;
        battler.mayActAfterJump = true;
    }
    state.monsterHp = hp;
    // The slots loaded so far move up six places; the new formation's are marked below them.
    state.monsterSlotsLoaded = static_cast<std::uint8_t>(state.monsterSlotsLoaded << 6);
    loadMonsters(state, executor, text);
    executor.applyStatusChanges(state);
    checkTheFallen(state, executor);
    settleAfterAction(state, executor);
    refreshAliveSets(state);
    forEachSlotLastFirst([&](BattlerSlot slot) { refreshStatusImmunity(state, slot); });
    state.battleType = chooseBattleType(state, getFormationAux(state.formation).possibleBattleTypes());
    // Showing the change marks the new formation's monsters still fighting as the ones standing.
    state.monstersStanding = state.alive.monstersOnly();
    layOutMonsters(state, sprites);
}

namespace {

// --- the opening ---------------------------------------------------------------------------------

std::optional<std::uint8_t> openingMessage(const BattleState& state, const FormationAux& aux) {
    if (aux.preemptiveDisabled()) {
        return std::nullopt;
    }
    switch (state.battleType) {
        case BattleType::Back:
            return kMessageBackAttack;
        case BattleType::Pincer:
            return kMessagePincerAttack;
        case BattleType::Side:
            return state.preemptive ? kMessagePreemptive : kMessageSideAttack;
        case BattleType::Front:
            break;
    }
    return state.preemptive ? std::optional<std::uint8_t>(kMessagePreemptive) : std::nullopt;
}

// What a final-battle stage carries into the next: the statuses and timers that last the whole
// final battle, Mimic's memory, who is in the air, who has summoned, who has used their desperation
// attack, and who is morphed with how much of the meter is left.
struct StageCarry {
    std::array<StatusSet, kBattlerSlots> status{};
    std::array<std::uint8_t, kBattlerSlots> reflectTimer{};
    std::array<std::uint8_t, kBattlerSlots> freezeTimer{};
    MimicMemory mimic;
    BattlerSet awayFromTheField;
    BattlerSet espersSummoned;
    BattlerSet desperationUsed;
    std::optional<BattlerSlot> morphedBattler;
    std::uint16_t morphCounter = 0;
    std::uint16_t morphCounterSpeed = 0;
    FormationId startingFormation{};
    std::deque<std::size_t> finalBattleReserve;
    std::uint8_t scroll = 0;
    FinalBattleStage standing;
    // The party keeps the way it faces and the last animation's targets; only the monsters are
    // placed anew.
    BattlerSet partyFacingRight;
    BattlerSet animationTargets;
    // A stage's start empties none of the items obtained and leaves both counts where they stood.
    ItemsObtained itemsObtained;
    // Each monster slot keeps the size of the sprite last loaded into it: the next stage loads its own
    // monsters' sizes and clears none.
    std::array<MonsterSpriteSize, kMonsterSlots> monsterSpriteSizes{};
    // The cells of the field's direct page the stages so far have written.
    FieldDirectPageWrites fieldDirectPage;
    // The battle's background as the stage before left it, which only a dance writes, and the background shown
    // there, which the next stage steps to its own.
    BattleBackgroundId background{};
    BattleBackgroundId backgroundShown{};
    // The monsters' byte of the targets being made as the stage before left it at its last wait: nothing on the
    // way to the next stage's start writes it, and the pose resets the start's checks make store it.
    std::uint8_t targetsMonstersByte = 0;
    // The top action slot's targets as the stage before left them: the stage's start finds them in the slot, no
    // fill of its own touching it, until its first action's store.
    BattlerSet topSlotTargets;
    // The monsters' names as the graphics program last drew them: its buffer is written by a redraw alone.
    MonsterNameLines monsterNamesDrawn = kMonsterNamesDrawnAtPowerOn;
};

// The background a later final-battle stage shows before its scene's setup: the stage before's stepped by one, the
// byte wrapping to 0 past 255 (_c19275 btlgfx_main.asm:22044). Each tier's background is the one after the tier
// before's, FINAL_BATTLE_1 to FINAL_BATTLE_4.
BattleBackgroundId backgroundAfter(BattleBackgroundId shown) {
    return static_cast<BattleBackgroundId>(static_cast<std::uint8_t>(static_cast<std::uint8_t>(shown) + 1));
}

// The settings a battle runs by, read from the player's configuration at every start, a final battle's
// later stages included (InitBattle :6108-6123, :14101; the graphics program's wallpaper :2193-2195).
BattleConfig battleSettings(const game::Configuration& config) {
    return BattleConfig{.waitMode = config.battleMode == game::BattleMode::Wait,
                        .speedSetting = config.battleSpeed,
                        .gaugeShown = config.gaugeShown,
                        .magicOrder = config.spellOrder,
                        .wallpaper = config.battleWallpaper()};
}

BattleState assembleBattle(const BattleStart& start, game::Party party, game::BattleSwitches switches,
                           const TextCorpus& text, const MonsterSprites& sprites, ActionExecutor& executor,
                           const StageCarry* carry) {
    BattleState state;
    state.version = start.version;
    state.partyZLevel = start.partyZLevel;
    state.party = std::move(party);
    state.config = battleSettings(state.party.config);
    state.switches = switches;
    // The end check reads the field's own switch (its timer flags, $1DD1 bit 5), which the start leaves as
    // it is: a battle entered with a countdown already run out ends at its first check.
    state.eventTimerExpired = switches.isSet(game::kTimerExpiredSwitch);
    // A later final-battle stage keeps the battle's background the stage before left: the start leaves it, and only
    // a dance writes it (Cmd_13 battle_main.asm:3711-3725).
    state.background = carry != nullptr ? carry->background : start.background;
    state.byteAfterTheBackground = start.byteAfterTheBackground;
    state.fieldFlags = start.fieldFlags;
    state.bytesAfterTheFieldFlags = start.bytesAfterTheFieldFlags;
    state.fieldEquipmentEffects = start.fieldEquipmentEffects;
    state.gauRecruited = start.gauRecruited;
    state.shadowAvailable = start.shadowAvailable;
    state.monstersStanding = BattlerSet::allMonsters();
    if (start.colosseum) {
        state.colosseumWager = start.colosseum->wager;
        state.colosseumPrize = start.colosseum->prize;
        state.colosseumOpponent = start.colosseum->opponent;
    }

    if (carry != nullptr) {
        state.finalBattleChain = true;
        state.finalBattleScroll = carry->scroll;
        for (std::size_t i = 0; i < state.battlers.size(); ++i) {
            state.battlers[i].status = carry->status[i];
            state.battlers[i].reflectTimer = carry->reflectTimer[i];
            state.battlers[i].freezeTimer = carry->freezeTimer[i];
        }
        state.mimic = carry->mimic;
        state.awayFromTheField = carry->awayFromTheField;
        state.espersSummoned = carry->espersSummoned;
        state.desperationUsed = carry->desperationUsed;
        state.morphedBattler = carry->morphedBattler;
        state.morphCounter = carry->morphCounter;
        state.morphCounterSpeed = carry->morphCounterSpeed;
        state.finalBattleReserve = carry->finalBattleReserve;
        state.itemsObtained = carry->itemsObtained;
        state.fieldDirectPage = carry->fieldDirectPage;
        for (int position = 0; position < kMonsterSlots; ++position) {
            state.at(BattlerSlot::monster(position)).spriteSize =
                carry->monsterSpriteSizes[static_cast<std::size_t>(position)];
        }
        // The start's fill leaves every equipment-change flag at $FF, and nothing at a stage after the
        // first clears them: a status the stage's start puts on adds to $FF.
        state.equipmentChangeFlags.fill(kEquipmentChangeFlagFilled);
    } else {
        state.finalBattleChain = start.formation.raw == FormationRef::of(kFinalBattleFormations[0]).raw;
        state.finalBattleReserve.assign(start.finalBattleOrder.begin(), start.finalBattleOrder.end());
        // Mimic's memory starts as a Fight with attack 0 at no one, with no second spell and no Jump.
        state.mimic = MimicMemory{};
        state.itemsObtained = itemsObtainedAtBattleStart(start.itemsObtainedTail);
    }

    state.rng = BattleRng(static_cast<std::uint8_t>(start.playTimeFrames * 4));
    state.chainSawRollEntries = start.chainSawRollEntries;
    state.noDanceBackground = start.noDanceBackground;
    state.pastTheRecords = start.pastTheRecords;
    state.characterProperties = start.characterProperties;
    state.esperProperties = start.esperProperties;
    state.commandProperties = start.commandProperties;
    state.magicOrderRun = start.magicOrderRun;
    state.randomPickRun = start.randomPickRun;
    state.levelUpExpRun = start.levelUpExpRun;
    state.monsterItemsRun = start.monsterItemsRun;
    state.danceKeptRun = start.danceKeptRun;
    state.playClockFrames = start.playTimeFrames;
    state.frameCount = start.frameCount;
    state.formation = chooseFormation(state, start.formation);
    state.startingFormation = carry != nullptr ? carry->startingFormation : state.formation;
    const FormationAux& aux = getFormationAux(state.formation);

    // The top action slot holds what the cell held before the battle until the first action's store writes over
    // it: the bytes the field left at a battle's start, the stage before's targets at a later stage's.
    state.topActionSlot.targets = carry != nullptr ? carry->topSlotTargets : start.topSlotTargetsAtEntry;
    state.monsterNamesDrawn = carry != nullptr ? carry->monsterNamesDrawn : start.monsterNamesDrawn;
    const PartyLineup lineup = lineupFor(state, start, aux, carry != nullptr ? carry->standing : FinalBattleStage{});
    const BattlerSet fromSetup = placeParty(state, lineup);
    // The targets being made as the party is seated: the slots the setup seats (InitParty :7720-7830) as the
    // party's byte over the monsters' byte as the start found it — the byte the field left at the first stage, the
    // stage before's leaving at a later one, since nothing from a stage's last wait to here writes it. The opening
    // message stores both, and so does a pose reset the start's checks make (RemoveAllActions :1599-1600).
    state.targetsBeingMade =
        TargetsBeingMade{.characters = fromSetup.characters.bits,
                         .monsters = carry != nullptr ? carry->targetsMonstersByte : start.targetsMonstersByteAtEntry};
    // The setup in force as the party is seated: the formation's, or Gau's coming back, which InitParty writes
    // over the formation's bytes (LoadBattleProp :7973-7977, InitParty :7786-7792) before the battle type can
    // keep Gau away.
    state.scriptedSetup = setupInForce(state, lineup);
    // How the presentation shows the party is worked out at every stage's start, from the stage's setup and the
    // members it seats: the graphics program's scene setup runs at the opening and again at every later
    // final-battle stage (btlgfx_main.asm _c10fe0 :2201, from _c10076 :157). The background it shows under the
    // setup's is the battle's at the opening (InitBattleGfx :2247-2248) and the stage before's stepped by one at a
    // later stage.
    state.backgroundShown = carry != nullptr ? backgroundAfter(carry->backgroundShown) : start.background;
    showTheParty(state);
    // A party member a scripted battle gives a script has it readied as soon as it is seated, before
    // any monster is loaded.
    for (int position = 0; position < kPartySlots; ++position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        if (state.at(slot).aiScript) {
            executor.initAi(state, slot);
        }
    }

    state.switches.clear(game::kClearedAtBattleStartSwitch);
    state.switches.clear(game::kPartyDefeatedSwitch);
    state.switches.clear(game::kRanOutOfTimeSwitch);
    state.switches.clear(game::kEatenByZoneEaterSwitch);
    state.magicOnly = state.switches.isSet(game::kMagicOnlySwitch);
    state.permanentMorph = state.switches.isSet(game::kPermanentMorphSwitch);
    state.morphLastsTwiceAsLong = state.switches.isSet(game::kMorphLastsTwiceAsLongSwitch);
    state.morphAvailable = state.switches.isSet(game::kMorphAvailableSwitch);
    state.gauObtained = state.switches.isSet(game::kGauObtainedSwitch);
    state.shadowStays = state.switches.isSet(game::kShadowStaysSwitch);

    forEachSlotLastFirst([&](BattlerSlot slot) {
        Battler& battler = state.at(slot);
        // Every battler starts the battle waiting to answer a last attacker it does not have: its
        // first hit marks the attacker only on a coin flip, and its statuses for a counterattack are
        // kept from the first pass of the statuses on.
        battler.retaliationPending = true;
        battler.damageOverTimePhase = state.rng.next();
        battler.pendingUpdates = PendingUpdates{.enabledMagic = true,
                                                .startCondemned = true,
                                                .stopCondemned = true,
                                                .commandList = true,
                                                .speed = true,
                                                .morph = state.morphedBattler == slot};
    });
    // A member whose record index is none is refreshed through the record below the first, which the field's
    // call of the battle and the battle's own start leave there; the cartridge's call sites are read only then.
    RecordBelowTheFirst belowTheFirst;
    for (int position = 0; position < kPartySlots; ++position) {
        const Battler& member = state.at(BattlerSlot::character(position));
        if (member.actor && member.recordIndex == RecordIndex::none()) {
            belowTheFirst = recordBelowTheFirstAtTheStart(start.actorBelowTheRecords, start.partyZLevel, start.version);
            break;
        }
    }
    loadParty(state, fromSetup, state.party.playTimeAtLastSave, belowTheFirst);
    loadBattleInventory(state);
    loadKnownSkills(state);
    loadMonsters(state, executor, text);

    executor.applyStatusChanges(state);
    checkTheFallen(state, executor);
    state.lastAttackLevel = 20;
    settleAfterAction(state, executor);
    refreshAliveSets(state);
    state.battleType = chooseBattleType(state, aux.possibleBattleTypes());
    forEachSlotLastFirst([&](BattlerSlot slot) { refreshStatusImmunity(state, slot); });
    applyBattleType(state, aux);
    fillStartingGauges(state);
    if (const auto message = openingMessage(state, aux)) {
        addImmediateAction(state, BattleMessageAction{.message = *message});
    }
    // Then the start clears the targets being made (InitBattle :6164-6165), which a stage start's Jump stores.
    state.targetsBeingMade = TargetsBeingMade{};
    // LEGACY VERBATIM (docs/Bugs.md): the run check comes before the battle is laid out, so it
    // reads every monster as standing on both sides of a pincer.
    state.pincerSides = {BattlerSet::allMonsters().monsters, BattlerSet::allMonsters().monsters};
    refreshRunDifficulty(state);

    // A fighter still in the air from the last stage comes down as the stage opens.
    for (int position = kPartySlots - 1; position >= 0; --position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        if (!state.awayFromTheField.has(slot)) {
            continue;
        }
        Battler& battler = state.at(slot);
        battler.atbStopped = true;
        battler.actionQueued = true;
        battler.gauge.setMeter(0);
        state.actionQueue.push(slot);
        // The Jump is made knowing only its command: its attack is the one this start last made, a
        // near-fatal member's relic spell in the settle above, or 0 (InitBattle :6175-6176).
        addAction(state, slot,
                  CommandAction{.command = BattleCommandId::JUMP,
                                .attack = static_cast<AttackId>(state.attackBeingMade)});
    }

    layOutMonsters(state, sprites);
    layOutParty(state);
    if (carry != nullptr) {
        state.facingRight = state.facingRight.monstersOnly() | carry->partyFacingRight;
        state.animationTargets = carry->animationTargets;
    }

    // The opening and a final-battle stage's start both lay out the formation's monsters present as the
    // monsters standing, keep out of the AI's reach every monster the scripted setup in force leaves out,
    // and take the windows' wallpaper from the configuration, over anything a status change carried into
    // it.
    state.menuWindowDesign = static_cast<std::uint8_t>(state.config.wallpaper);
    const Formation& formation = getFormation(state.formation);
    BattlerSet present;
    for (int position = 0; position < kMonsterSlots; ++position) {
        if (formation.isPresent(static_cast<std::size_t>(position))) {
            present.add(BattlerSlot::monster(position));
        }
    }
    state.monstersStanding = present;
    if (state.scriptedSetup) {
        state.aiUntargetable = BattlerSet::allMonsters().without(
            BattlerSet{BattleSlotMask(), charAiSetup(*state.scriptedSetup).validMonsterTargets});
    }

    if (state.finalBattleScroll) {
        state.requests.push_back(RunBattleScript{
            .commands = {FormationChanges::from(*state.finalBattleScroll, state.alive.monstersOnly())}});
        state.waitingForScript = ScriptWait{.resume = ScriptResume::NextStep};
    } else {
        state.requests.push_back(OpenBattleScene{});
        // The opening asks for no party member's equipment to be worked out again, whatever a status
        // put on at the start asked for.
        state.equipmentChangeFlags.fill(0);
        // The opening's sheet rounds step the frame counter once a party slot before any frame runs (InitCharGfx
        // btlgfx_main.asm:8489-8499, from the opening at :2322), after the random numbers were seeded above.
        state.frameCount = static_cast<std::uint8_t>(state.frameCount + kPartySlots);
    }
    return state;
}

}  // namespace

BattleState startBattle(const BattleStart& start, game::Party party, game::BattleSwitches switches,
                        const TextCorpus& text, const MonsterSprites& sprites, ActionExecutor& executor) {
    return assembleBattle(start, std::move(party), switches, text, sprites, executor, nullptr);
}

BattleResult writeBack(const BattleState& state) {
    BattleResult result{.outcome = state.outcome.value_or(BattleOutcome{BattleWon{}}),
                        .party = state.party,
                        .switches = state.switches,
                        .itemsObtainedTail = itemsObtainedTail(state.itemsObtained),
                        .pastTheRecords = state.pastTheRecords,
                        .byteAfterTheBackground = state.byteAfterTheBackground,
                        .fieldFlags = state.fieldFlags,
                        .bytesAfterTheFieldFlags = state.bytesAfterTheFieldFlags,
                        .fieldDirectPage = state.fieldDirectPage,
                        .fieldEquipmentEffects = state.fieldEquipmentEffects};
    game::Party& party = result.party;

    for (int position = kPartySlots - 1; position >= 0; --position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        const Battler& battler = state.at(slot);
        if (!battler.actor) {
            continue;
        }
        const bool ghost = *battler.actor == CharacterPropId::GHOST_1 || *battler.actor == CharacterPropId::GHOST_2;
        // Taken out of the party, the byte the member's record index reaches is cleared: a record's whole party
        // byte, its party, slot and row (RemoveChar :11879-11885).
        if ((ghost && battler.status.hasAny(kFallen)) || state.takenFromTheParty.has(slot)) {
            removeFromTheParty(party, battler.recordIndex);
        }
        // The status, HP and MP go back through the member's record offset (:12107-12119): the record past
        // the records for a member no record holds.
        game::CharacterRecord& record =
            battler.record ? party.characters[*battler.record] : result.pastTheRecords.recordForNoRecord;
        record.status = unionOf(intersectionOf(battler.status, kFirstStatusByte),
                                intersectionOf(battler.status, kRecordedFromFourthByte));
        record.hp = battler.hp;
        if (battler.maxMp != 0) {
            record.mp = battler.mp;
        }
    }

    for (std::size_t slot = 0; slot < party.inventory.size(); ++slot) {
        const BattleItem& item = state.inventory.items[slot];
        party.inventory[slot] =
            game::InventorySlot{.item = item.item,
                                .quantity = item.item == ItemId::EMPTY ? std::uint8_t{0} : item.quantity};
    }

    // The wager is given up whatever the result, unless the match ran out of time.
    const auto* ended = std::get_if<BattleEnded>(&result.outcome);
    const bool ranOutOfTime = ended != nullptr && ended->reason == BattleEndReason::RanOutOfTime;
    if (state.colosseum && state.colosseumWager && *state.colosseumWager != ItemId::EMPTY && !ranOutOfTime) {
        // Last slot first, one off each slot holding the wager. LEGACY VERBATIM (docs/Bugs.md): a slot
        // emptied leaves the search looking for an empty slot, so a later slot holding the wager keeps it.
        ItemId lookingFor = *state.colosseumWager;
        for (std::size_t slot = party.inventory.size(); slot-- > 0;) {
            game::InventorySlot& held = party.inventory[slot];
            if (held.item != lookingFor) {
                continue;
            }
            if (--held.quantity == 0 || held.quantity >= 0x80) {
                held = game::InventorySlot{};
                lookingFor = ItemId::EMPTY;
            }
        }
    }

    if (state.doomGaze) {
        result.switches.setDoomGazeHp(state.at(*state.doomGaze).hp);
    }

    if (std::holds_alternative<BattleLost>(result.outcome)) {
        result.switches.set(game::kPartyDefeatedSwitch);
    }
    if (ended != nullptr) {
        switch (ended->reason) {
            case BattleEndReason::RanOutOfTime:
                result.switches.set(game::kRanOutOfTimeSwitch);
                break;
            case BattleEndReason::TimerExpired:
                result.switches.set(game::kTimerExpiredSwitch);
                break;
            case BattleEndReason::EatenByZoneEater:
                result.switches.set(game::kEatenByZoneEaterSwitch);
                break;
            default:
                break;
        }
    }

    result.gauLeftParty = state.gauLeftParty;
    result.shadowLeftParty = state.shadowLeftParty;

    // A formation with a monster below 256 joins the ones Gau can find on the Veldt, unless the
    // formation is past the first 512 or is kept off the Veldt.
    const FormationAux& aux = getFormationAux(state.formation);
    if (!aux.veldtDisabled()) {
        for (int position = kMonsterSlots - 1; position >= 0; --position) {
            const auto& monster = state.at(BattlerSlot::monster(position)).monster;
            if (!monster || static_cast<int>(*monster) >= 256) {
                continue;
            }
            if (static_cast<int>(state.startingFormation) < 512) {
                result.veldtFormation = state.startingFormation;
            }
            break;
        }
    }
    return result;
}

BattleState startNextFinalBattleStage(const BattleState& finished, const BattleResult& handedBack,
                                      const BattleStart& start, const TextCorpus& text,
                                      const MonsterSprites& sprites, ActionExecutor& executor) {
    const auto* ended = std::get_if<BattleEnded>(&*finished.outcome);
    const FormationId next = *ended->nextFormation;

    StageCarry carry;
    carry.mimic = finished.mimic;
    carry.awayFromTheField = finished.awayFromTheField;
    carry.espersSummoned = finished.espersSummoned;
    carry.desperationUsed = finished.desperationUsed;
    carry.morphedBattler = finished.morphedBattler;
    carry.morphCounter = finished.morphCounter;
    carry.morphCounterSpeed = finished.morphCounterSpeed;
    carry.startingFormation = finished.startingFormation;
    carry.finalBattleReserve = finished.finalBattleReserve;
    carry.partyFacingRight = finished.facingRight.charactersOnly();
    carry.animationTargets = finished.animationTargets;
    carry.itemsObtained = finished.itemsObtained;
    carry.background = finished.background;
    carry.backgroundShown = finished.backgroundShown;
    carry.targetsMonstersByte = finished.targetsBeingMade.monsters;
    carry.topSlotTargets = finished.topActionSlot.targets;
    carry.monsterNamesDrawn = finished.monsterNamesDrawn;
    for (int position = 0; position < kMonsterSlots; ++position) {
        carry.monsterSpriteSizes[static_cast<std::size_t>(position)] =
            finished.at(BattlerSlot::monster(position)).spriteSize;
    }
    for (std::size_t stage = 0; stage + 1 < kFinalBattleFormations.size(); ++stage) {
        if (kFinalBattleFormations[stage + 1] == next) {
            carry.scroll = kFinalBattleScroll[2 * stage].scroll;
        }
    }

    for (int index = kBattlerSlots - 1; index >= 0; --index) {
        const BattlerSlot slot = BattlerSlot::fromIndex(index);
        const Battler& battler = finished.at(slot);
        const auto i = static_cast<std::size_t>(index);
        carry.reflectTimer[i] = battler.reflectTimer;
        carry.freezeTimer[i] = battler.freezeTimer;
        if (slot.isCharacter() && battler.present && !battler.status.hasAny(kFallen) && !battler.airAnchored) {
            carry.status[i] = battler.status.without(kClearedBetweenStages);
            carry.standing.standing[slot.position()] = battler.actor;
            continue;
        }
        // A member who leaves is taken out of the three sets (BattleEnd_06 :12227-12231).
        if (slot.isCharacter()) {
            carry.awayFromTheField.remove(slot);
            carry.espersSummoned.remove(slot);
            carry.desperationUsed.remove(slot);
        }
        carry.status[i] = StatusSet{};
    }

    // RestartBattle runs InitBattle again (:63-64): the next stage's random numbers start from the play
    // clock's frames as the stage's end left them (:6088-6090), and the frame counter counts on. The
    // byte the Chain Saw's roll reads above the position is nothing the battle writes, so its entries
    // go on.
    BattleStart nextStage = start;
    nextStage.formation = FormationRef::of(next);
    nextStage.playTimeFrames = finished.playClockFrames;
    nextStage.frameCount = finished.frameCount;
    nextStage.chainSawRollEntries = finished.chainSawRollEntries;
    nextStage.pastTheRecords = handedBack.pastTheRecords;
    // The field's cells are as the stage before left them: the next stage's spell lists are laid over them.
    nextStage.byteAfterTheBackground = handedBack.byteAfterTheBackground;
    nextStage.fieldFlags = handedBack.fieldFlags;
    nextStage.bytesAfterTheFieldFlags = handedBack.bytesAfterTheFieldFlags;
    nextStage.fieldEquipmentEffects = handedBack.fieldEquipmentEffects;
    carry.fieldDirectPage = handedBack.fieldDirectPage;
    return assembleBattle(nextStage, handedBack.party, handedBack.switches, text, sprites, executor, &carry);
}

}  // namespace ostinato::battle
