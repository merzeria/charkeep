# Pathfinder 2e: which books are allowed

A design note for Character Keeper's Pathfinder mode. Status: proposal, nothing
built yet.

## The problem

In 5e almost everything comes from a handful of books, and the app gets by
with one switch (2014 or 2024 rules). Pathfinder 2e rules come from many
books:

- **Core:** Player Core 1 and 2, GM Core and Monster Core.
- **Lost Omens books:** these add ancestries, archetypes, feats and items.
- **Adventure paths:** each player's guide adds options of its own.
- **Two versions of many things:** the original books (Core Rulebook,
  Advanced Player's Guide, Bestiary) and the Remaster books that replace
  them print changed versions of the same feats and spells.

On top of the books there is **rarity**. Common options are open to anyone.
Uncommon and rare ones need the GM's OK, or *access*, which a character's
own choices can grant (an ancestry, a class or an archetype).

Every table decides this differently, and a player in two groups may play
by two sets of books, so each character has its own.

## Decisions already made

- **Remaster rules only** (Player Core and GM Core, under the ORC licence).
- **Characters come from Pathbuilder 2e's JSON export.**
- **Table play first:** the builder and the level-up wizard come later.
- **Pathfinder characters are marked inside `build`** (`build.system: "pf2e"`).
  The bar plugin blanks any other `rules` value, so the mark can't go there.

## The proposal

### 1. Every entry names its book

Every catalog entry (feats, spells, items, ancestries, heritages,
backgrounds, archetypes) carries:

- `source`: the id of a book in the books table
- `rarity`: `common`, `uncommon`, `rare` or `unique`
- `remaster`: comes from the books table, not repeated on each entry

The books table in `pf2e.json` describes each book once:

```json
"books": [
  { "id": "player-core", "name": "Player Core", "short": "PC1",
    "kind": "core", "remaster": true, "replaces": ["core-rulebook"] },
  { "id": "monster-core", "name": "Monster Core", "short": "MC",
    "kind": "core", "remaster": true, "replaces": ["bestiary"] },
  { "id": "lost-omens-ancestry-guide", "name": "Lost Omens Ancestry Guide",
    "short": "LOAG", "kind": "lost-omens", "remaster": false, "replaces": [] }
]
```

`kind` is `core`, `lost-omens`, `adventure` or `other`. `replaces` names the
older books a Remaster book takes over from, which is how duplicates are
resolved (see 4).

### 2. Each character has its books

Decided 2026-12-19: the books are set per character, not for the whole
app. The choice comes as presets, so nobody has to tick forty boxes:

| Preset | Books |
|---|---|
| **Core** | Player Core 1 and 2, GM Core, Monster Core |
| **Core and Lost Omens** | Core, plus every `lost-omens` book |
| **Everything from Paizo** | Every book in the table |
| **Our own list** | Books ticked one by one, starting from a preset |

On top of any preset, the character's **adventure path** can be added,
because a campaign opens options of its own (see "Adventure paths" below).

It is stored in the character's `build`, as a preset name plus changes to
it, not as a list of every book:

```json
"build": {
  "system": "pf2e",
  "books": { "preset": "core", "add": ["lost-omens-tian-xia-character-guide"], "remove": [] },
  "rarity": "gm"
}
```

A new character starts with the books the last new character had, so a group
sets them once and then just goes on.

That way a new book in a later `pf2e.json` lands in "Everything from Paizo"
without anyone having to tick it.

### 3. Rarity is its own setting, also per character

- **Common only**
- **Uncommon and rare with the GM's OK** (the default)
- **Everything**

Access counts. An uncommon option that a character's own choices open, such
as an uncommon ancestry's feats, counts as allowed. So does anything a
character imported from Pathbuilder already has, since Pathbuilder applies
its own rarity setting. Only options that are actually in doubt get a label.

### 4. Remaster wins, but older books stay

- **Both versions exist:** when a name is in a Remaster book and in a book
  it `replaces`, only the Remaster version is offered.
- **Never reprinted:** older books with no Remaster version, like many Lost
  Omens books and most adventure paths, stay usable. They are labelled
  "pre-Remaster" and follow the book choice like anything else. Leaving
  them out would make "Remaster only" rule out half the line.
- **An imported character with an older version:** a character from
  Pathbuilder that has the older version of something keeps it, labelled
  "legacy". The app does not swap it for the new one by itself, because
  the numbers may differ.

### 5. Filter, don't block

- **Choosing** (the builder, a level-up, adding a feat, spell or item): only
  what the books and rarity allow is offered. A "Show everything" switch
  lists the rest, each entry with its book and rarity.
- **Imported characters are never changed.** An option from outside the
  character's books gets a small note beside it: "Not in this character's
  books · Secrets of Magic". The character plays as before, and the GM sees
  the note.
- **The note only points it out.** It doesn't open its book up: a later
  level-up still offers only the character's books. If that book should
  count, it is added to the character's books.
- **Every entry shows its book** as a short label (PC1, LOAG), so anyone
  can check it at the table.

### 6. The setting travels with the character

Because the books are in the character's `build`, they go wherever the
character goes, with nothing new to keep or carry:

- **The bar plugin** passes `build` through as it is (up to 32 KB), as it
  already does for `build.system`.
- **Phone sync** merges each character field by field (`phonesync.merge`),
  so `build.books` is merged like everything else in a character.
- **A shared `.charkeep` file** carries the character's books along with
  the character.

(A setting for the whole app was looked at and set aside. It would have
needed a separate `table.json` that sync learns to carry, because the bar
plugin rewrites `characters.json` as `{ version: 1, characters: [...] }`
and would drop anything else in it.)

## Where the lists come from

Whatever supplies the catalog has to name each entry's book and rarity.

- **Foundry VTT's pf2e system data:** JSON files under the ORC and OGL
  licences. Every entry has its book, its rarity and whether it is from
  the Remaster. This is the likeliest source for the catalog and for the
  books table.
- **Pathbuilder's export:** it names a character's choices. It may not name
  the books they come from (not checked), so each choice's book is looked
  up in the catalog by name.

## Adventure paths

Each adventure path is one entry in the books table (`kind: "adventure"`).
Its player's guide is a free, spoiler-free introduction. The feats,
archetypes, items and spells a campaign adds to the game are printed in the
path's own volumes, so the entry covers both: allowing an adventure path
allows everything for players printed in it.

The second edition's adventure paths so far, from PathfinderWiki's list
(read 2026-12-19). Levels are given where the list states them. Entries
from 2026 onward come from a summary of the page and are not checked
further.

| Adventure path | Released | Levels | Remaster |
|---|---|---|---|
| Age of Ashes | Aug 2019 | 1–20 | no |
| Extinction Curse | Jan 2020 | 1–20 | no |
| Agents of Edgewatch | Jul 2020 | 1–20 | no |
| Abomination Vaults | Jan 2021 | | no |
| Fists of the Ruby Phoenix | Jul 2021 | | no |
| Strength of Thousands | Aug 2021 | 1–20 | no |
| Quest for the Frozen Flame | Jan 2022 | | no |
| Outlaws of Alkenstar | Apr 2022 | | no |
| Blood Lords | Jul 2022 | 1–20 | no |
| Gatewalkers | Jan 2023 | | no |
| Stolen Fate | Apr 2023 | | no |
| Sky King's Tomb | Aug 2023 | | partly: some of the Remaster's changes |
| Season of Ghosts | Oct 2023 | | no |
| Seven Dooms for Sandpoint | Mar 2024 | 4–11 | no (one volume) |
| Wardens of Wildwood | Apr 2024 | | yes: the first under the ORC licence |
| Curtain Call | Aug 2024 | | yes |
| Triumph of the Tusk | Oct 2024 | | yes |
| Spore War | Jan 2025 | | yes |
| Shades of Blood | Apr 2025 | | yes |
| Myth-Speaker | Jul 2025 | | yes |
| Revenge of the Runelords | Oct 2025 | | yes |
| Hellbreakers | Mar 2026 | 1–10 | yes |
| Hell's Destiny | Jul 2026 | 10–20 | yes |
| Bastion of Blasphemies | Jul 2026 | 5–13 | yes |
| Vaultlines | Nov 2026 | 11–20 | yes |
| Waking Tigers (announced) | Mar 2027 | 1–11 | yes |

The six-volume paths (Age of Ashes, Extinction Curse, Agents of Edgewatch,
Strength of Thousands and Blood Lords) run levels 1–20, as the wiki says
every six-volume path does.

Remaster status after Wardens of Wildwood is inferred from the date. The
Remaster books came out in late 2023, and the older adventure paths have
not been reprinted, so they count as pre-Remaster books (see 4). They stay
usable and are labelled.

This table will go stale: a new adventure path comes out every few months.
The lasting list is the one in the catalog's data (see "Where the lists
come from"), which names the book of every option. This table is the
starting point, and the check that the catalog has them all.

## Decided

- **Per character** (2026-12-19): each character has its own books and
  rarity setting.
- **The note only points it out** (proposed, 2026-12-19): an option from
  outside a character's books is marked, never removed, and doesn't open
  its book to later choices.
- **Adventure paths are in the books table** (2026-12-19), one entry each,
  covering the path's volumes and its player's guide.
