#include "battle/spell_lists.h"

#include <algorithm>
#include <cassert>

#include "battle/battle_state.h"
#include "battle/field_battle_flags.h"
#include "battle/field_direct_page.h"
#include "data/attack_properties.h"
#include "data/battle_tables.h"

namespace ostinato::battle {

namespace {

// The spell list is laid out in rows of three: a row with none of its spells known anywhere in
// the party is left out.
constexpr std::size_t kSpellsPerRow = 3;

// Imp is the one spell an Imp can cast.
constexpr AttackId kImpSpell = AttackId::IMP;

// The three bands of spells, by attack id, each placed by its own spell-order offset.
constexpr AttackId kFirstEffectSpell = AttackId::SCAN;
constexpr AttackId kFirstWhiteSpell = AttackId::CURE;

// A spell's place is one byte: 256 places, the list's fifty-four first.
constexpr std::size_t kSpellPlaces = 256;

constexpr int kStepMineHalfHoursPerHour = 2;
constexpr std::uint8_t kHalfHourMinutes = 30;

// A spell's place: its number plus the spell-order run's byte for its band (black, effect, white) at the
// setting, kept to a byte. A setting of 6 or 7 reads the bytes after its band's six.
std::uint8_t orderedPlace(AttackId spell, std::uint8_t setting, MagicOrderRun run) {
    assert(setting < kMagicOrderSettings && "the spell-order setting is three bits");
    const std::size_t band = spell < kFirstEffectSpell ? 0 : spell < kFirstWhiteSpell ? 1 : 2;
    return static_cast<std::uint8_t>(static_cast<std::uint8_t>(spell) + run[band * kBlackMagicOrder.size() + setting]);
}

// The places past the list's fifty-four, and the cells of the field's they are. The places are laid out in
// work RAM after the list, one byte each: place 67 is the byte after the battle background, 68 the field's
// battle flags, 69-75 the seven bytes after them, and from place 96 on the field's direct page, saved there
// while the battle runs (place 96 is the page's cell 0).
constexpr std::size_t kByteAfterTheBackgroundPlace = 67;
constexpr std::size_t kFieldFlagsPlace = 68;
constexpr std::size_t kBytesAfterTheFieldFlagsPlace = 69;
constexpr std::size_t kFieldDirectPagePlace = 96;

constexpr bool inRun(std::size_t place, std::size_t first, std::size_t count) {
    return place >= first && place < first + count;
}

[[maybe_unused]] constexpr bool inPageRun(std::size_t place, std::uint8_t firstCell, std::uint8_t lastCell) {
    return place >= kFieldDirectPagePlace + firstCell && place <= kFieldDirectPagePlace + lastCell;
}

// Write `spell`'s number at `place`, a place past the list, into the field's cell it is.
void writePastTheList(BattleState& state, std::size_t place, AttackId spell) {
    const auto number = static_cast<std::uint8_t>(spell);
    if (place == kByteAfterTheBackgroundPlace) {
        state.byteAfterTheBackground = number;
    } else if (place == kFieldFlagsPlace) {
        state.fieldFlags = FieldBattleFlags{.bits = number};
    } else if (inRun(place, kBytesAfterTheFieldFlagsPlace, kBytesAfterTheFieldFlags)) {
        state.bytesAfterTheFieldFlags[place - kBytesAfterTheFieldFlagsPlace] = number;
    } else {
        // The order run's bytes place no spell anywhere else past the list (docs/contracts/battle_core.md).
        assert((inPageRun(place, kScratchpadRunFirst, kScratchpadRunLast) ||
                inPageRun(place, kMapRunFirst, kMapRunLast)) &&
               "no spell order places a spell here");
        if (place >= kFieldDirectPagePlace) {
            state.fieldDirectPage.cells[place - kFieldDirectPagePlace] = number;
        }
    }
}

SpellListEntry entryFor(AttackId spell) {
    const AttackProperties& properties = getAttackProperties(spell);
    return SpellListEntry{.spell = spell, .targeting = properties.targeting, .mpCost = properties.mpCost};
}

// What a spell costs a party member: a Gold Hairpin halves it, rounding up; an Economizer makes it 1.
std::uint8_t mpCostWith(std::uint8_t cost, RelicEffect3Set relics) {
    if (relics.has(RelicEffect3::MP_COST_50_PERCENT)) {
        cost = static_cast<std::uint8_t>((cost + 1) / 2);
    }
    if (relics.has(RelicEffect3::MP_COST_1)) {
        cost = 1;
    }
    return cost;
}

enum class SpellsKept : std::uint8_t {
    All,        // Gogo
    OwnSpells,  // the first twelve characters
    None,       // everyone else
};

}  // namespace

const SpellListEntry* SpellList::find(AttackId spell) const {
    for (const auto& entry : magic) {
        if (entry && entry->spell == spell) return &*entry;
    }
    for (const auto& entry : lores) {
        if (entry && entry->spell == spell) return &*entry;
    }
    return nullptr;
}

void buildSpellLists(BattleState& state, game::PlayTime savedPlayTime) {
    // Every spell some party member has learned.
    std::array<bool, game::kLearnableSpells> known{};
    for (int position = 0; position < kPartySlots; ++position) {
        const auto& actor = state.at(BattlerSlot::character(position)).actor;
        if (!actor || static_cast<std::size_t>(*actor) >= game::kSpellLearners) {
            continue;
        }
        const game::SpellProgress& learned = state.party.spells[static_cast<std::size_t>(*actor)];
        for (std::size_t spell = 0; spell < known.size(); ++spell) {
            known[spell] = known[spell] || learned.knows(static_cast<AttackId>(spell));
        }
    }

    // Every known spell is placed by the spell-order setting, the last spell first, and where two spells take
    // one place the earlier spell holds it. The list is the first fifty-four places, closed up a row at a
    // time. A spell placed past them is not in the list, and its number is written into the field's cell the
    // place is: under a setting of 6 or 7 most spells are placed past the list.
    std::array<std::optional<AttackId>, kSpellPlaces> placed{};
    for (std::size_t index = known.size(); index-- > 0;) {
        if (known[index]) {
            const auto spell = static_cast<AttackId>(index);
            placed[orderedPlace(spell, state.config.magicOrder, state.magicOrderRun)] = spell;
        }
    }
    for (std::size_t place = game::kLearnableSpells; place < placed.size(); ++place) {
        if (placed[place]) {
            writePastTheList(state, place, *placed[place]);
        }
    }
    std::array<std::optional<AttackId>, game::kLearnableSpells> ordered{};
    std::copy_n(placed.begin(), ordered.size(), ordered.begin());
    std::array<std::optional<AttackId>, game::kLearnableSpells> magic{};
    std::size_t next = 0;
    for (std::size_t row = 0; row < ordered.size(); row += kSpellsPerRow) {
        const auto first = ordered.begin() + static_cast<std::ptrdiff_t>(row);
        const auto last = first + kSpellsPerRow;
        if (std::any_of(first, last, [](const auto& spell) { return spell.has_value(); })) {
            std::copy(first, last, magic.begin() + static_cast<std::ptrdiff_t>(next));
            next += kSpellsPerRow;
        }
    }

    // Lores have fixed places after the spells.
    std::array<std::optional<SpellListEntry>, game::kLores> lores{};
    state.loresKnown = 0;
    for (std::size_t lore = 0; lore < lores.size(); ++lore) {
        if (!state.party.loresKnown.test(lore)) {
            continue;
        }
        ++state.loresKnown;
        const auto spell = static_cast<AttackId>(static_cast<std::size_t>(AttackId::CONDEMNED) + lore);
        lores[lore] = entryFor(spell);
        if (spell == AttackId::STEP_MINE) {
            const bool pastTheHalfHour = savedPlayTime.minutes >= kHalfHourMinutes;
            lores[lore]->mpCost =
                static_cast<std::uint8_t>(savedPlayTime.hours * kStepMineHalfHoursPerHour + (pastTheHalfHour ? 1 : 0));
        }
    }

    for (int position = 0; position < kPartySlots; ++position) {
        SpellList& list = state.at(BattlerSlot::character(position)).spells;
        list = SpellList{};
        for (std::size_t place = 0; place < magic.size(); ++place) {
            if (magic[place]) {
                list.magic[place] = entryFor(*magic[place]);
            }
        }
        list.lores = lores;
    }
}

void loadSpellList(BattleState& state, BattlerSlot slot) {
    Battler& battler = state.at(slot);
    SpellList& list = battler.spells;
    const game::CharacterRecord& record = state.recordOf(slot);
    const RelicEffect3Set relics = battler.relicEffects3;

    // An equipped esper's number gives the attack its summon makes; with no esper the list keeps none.
    list.esper = record.esper.isEquipped() ? std::optional(record.esper.summonedAs()) : std::nullopt;
    if (list.esper) {
        const SpellListEntry summon = entryFor(static_cast<AttackId>(*list.esper));
        list.summon = SpellListEntry{.spell = summon.spell,
                                     .targeting = summon.targeting,
                                     .mpCost = mpCostWith(summon.mpCost, relics)};
    }

    const CharacterPropId actor = *battler.actor;
    const SpellsKept kept = actor == CharacterPropId::GOGO ? SpellsKept::All
                            : static_cast<std::size_t>(actor) < game::kSpellLearners ? SpellsKept::OwnSpells
                                                                                       : SpellsKept::None;

    battler.spellCount = 0;
    for (auto& entry : list.magic) {
        if (!entry) {
            continue;
        }
        const bool keep = kept == SpellsKept::All ||
                          (kept == SpellsKept::OwnSpells &&
                           state.party.spells[static_cast<std::size_t>(actor)].knows(entry->spell));
        if (!keep) {
            entry.reset();
            continue;
        }
        ++battler.spellCount;
        entry->mpCost = mpCostWith(entry->mpCost, relics);
    }
    for (auto& entry : list.lores) {
        if (!entry) {
            continue;
        }
        if (kept == SpellsKept::None) {
            entry.reset();
            continue;
        }
        entry->mpCost = mpCostWith(entry->mpCost, relics);
    }
}

void refreshCastableSpells(BattleState& state, BattlerSlot slot) {
    if (slot.isMonster()) {
        return;
    }
    Battler& battler = state.at(slot);
    // A spell is castable when it costs less than this: one more than the battler's MP, at most 255.
    const int limit = std::min<int>(battler.mp + 1, 255);
    const bool imp = battler.status.has(StatusId::IMP);
    const auto castable = [&](const SpellListEntry& entry, bool isSpell) {
        if (imp && !(isSpell && entry.spell == kImpSpell)) {
            return false;
        }
        return entry.mpCost < limit;
    };

    SpellList& list = battler.spells;
    list.summon.castable = list.esper && !state.espersSummoned.has(slot) && castable(list.summon, false);
    for (auto& entry : list.magic) {
        if (entry) entry->castable = castable(*entry, true);
    }
    for (auto& entry : list.lores) {
        if (entry) entry->castable = castable(*entry, false);
    }
}

}  // namespace ostinato::battle
