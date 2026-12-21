# Character Keeper

![Character Keeper showing a fighter's page: the page menu at the top, a level-up waiting, and her hit points with short and long rests](docs/character.png)

Make D&D 5e characters, keep what they carry, and level them up one step at a time, with everything written to a PDF sheet. At the table it keeps hit points, conditions, rests, spells and resources, runs the party's fights in initiative order, and writes down what happened, session by session. It prints a fresh sheet, a card to show the table who the character is, and spell cards to cut out.

It runs on Linux (built and tested on Arch) and on Windows, and works from the keyboard or the mouse, as you like. It follows the desktop's colours, light or dark mode and language: Omarchy's theme or Ryoku's wallpaper colours when it finds them, and otherwise the system's own. On Omarchy it can share its characters with the [Omasheet panel](https://github.com/merzeria/omasheet-plugin) in the bar, which adds a dice tray; either can keep hit points and XP at the table. On a Sailfish OS phone, [Character Keeper for Sailfish OS](https://github.com/merzeria/charkeep-sailfish) takes the characters to the table and syncs them back.

## Getting started

With no characters yet, Character Keeper opens on a welcome page with three ways in: **add a character from their PDF sheet** (from D&D Beyond or the official fillable sheet), **build a new one** step by step, or **try it with a sample party**. The sample party lives in a folder of its own, away from your characters; a line at the top of the window says so, and *Leave the sample* goes back to your own and clears the sample away.

## Mouse or keyboard

![The settings: keyboard or mouse, and a list of every action with its key, each one changeable](docs/settings.png)

Everything can be done either way. The menu at the top left (☰) goes to every page (the character, equipment, bonuses and traits, features, spells, the party and the session log), and has New character, Add from PDF, Settings, the shortcuts and Quit. A right-click on a row in a list shows what can be done with it: cast a spell or prepare it, remove an item or change its magic bonus, attune, hide a feature, take someone out of the fight.

**Settings** (in the menu, or **Ctrl+,**) has the choice of **Keyboard** or **Mouse**. In mouse mode the buttons say only what they do, without their keys, the hints under the lists that name keys are left out, and each row has a **⋯** button for its menu; the keys still work. Below that, every key can be changed: choose the action (a click, or Enter) and press the new key, or Esc to keep it. A key another action already has on the same page is refused, saying which; *Reset* puts one back, *Reset all keys* the lot. The arrows, Enter, Esc, Space, Delete, 1–9 and copy and paste stay as they are. The settings are kept in `charkeep.ini` in the app's settings folder.

## A new character

![The first step of a new character: name, rules and levelling, beside the list of classes](docs/builder.png)

N makes one without D&D Beyond, by the 2014 or the 2024 rules, chosen per character:

- **Name and class**, with the rules and milestone or XP levelling, and a link to rpgbot.net's guide to the class. Besides the books' classes (the Artificer in both rules), the 2014 rules have two from [dnd5e.wikidot.com](https://dnd5e.wikidot.com): Critical Role's **Blood Hunter** and Unearthed Arcana's **Mystic**, with their order chosen at level 3 and level 1, and their Blood Maledict uses or psi points to track.
- **Species** and **background**: the rules' own, or any of the hundreds the wikis and [Open5e](https://open5e.com) list, searched with **/**: the [D&D 5e Wiki](https://dnd-5e.fandom.com)'s for the 2014 books, [dnd2024.wikidot.com](https://dnd2024.wikidot.com)'s for 2024 (by setting), and Open5e's openly licensed ones (the SRDs, Tome of Heroes and more). Each is read from where it's listed when picked. Another can be typed by name and looked up on the D&D 5e Wiki with Enter: a Giff or a Haunted One comes with its speed, size, traits, training, skills and belongings. One the wiki doesn't have can still be your own. The 2014 species give their increases, the 2024 backgrounds theirs (+2 and +1, or +1 to all three), and each its skills, tools and origin feat.
- **Ability scores**: the standard array, point buy (27 points), 4d6 drop the lowest (rolled from the system's random source, up to three times, each roll replacing the one before for good), or **your own rolls**, typed in from physical dice (3 to 18). ← → (or ‹ ›) move a score.
- **Skills** from the class's list, beside those the background and species give.
- **Starting equipment**: the class's kit (the 2024 Player's Handbook's) or its gold, and the background's belongings (for the SRD's backgrounds) or its gold.
- **Spells**, for classes that cast at level 1.
- **Review**, then it's made, ready to print with S.

A character can start above level 1 (+ and − on the first step). It's made at level 1 and then levelled up one level at a time, each level with the level-up's own steps, so any level can go to another class: a Fighter 3 / Wizard 2 is a Fighter, then two Fighter levels and two Wizard ones. Cancelling leaves the rest of the levels waiting on the character's page.

## What they carry

![A fighter's weapons, armor and gear, with Armor Class and carried weight beside them](docs/equipment.png)

E opens the character's equipment, and A adds to it from the SRD's weapons, armor, gear and magic items, about 2,000 more magic items from the D&D 5e Wiki, dnd2024.wikidot.com and Open5e, with their rarity and source (type two letters to see them), or anything typed by name, a homebrew weapon with its own damage included. A magic item from those knows whether it needs attunement, and simple bonuses on its page (+1 to AC and saving throws, a spell attack bonus, Constitution 19) count once it's attuned.

- **Weapons** show their attack bonus and damage as the character uses them: Finesse takes the better of Strength and Dexterity, proficiency follows the class and species (P overrides it), +1 to +3 weapons, Archery and Dueling, Mastery in the 2024 rules, and an Unarmed Strike with a monk's die.
- **Armor Class** from the armor worn, its Dexterity limit, a shield, Unarmored Defense, Defense, magic items such as a Ring of Protection, and anything else as a bonus, with each part listed. Warnings come for armor the character isn't trained in, too little Strength, and Stealth disadvantage.
- **Gear and coins**, counted and weighed against what the character can carry.
- **Fighting style**: the ones the class chooses from in its rules (Archery, Defense, Great Weapon Fighting, the Paladin's Blessed Warrior and the rest), as many as it has at its level, from 1 for a Fighter, 2 for a Paladin or Ranger, and the Champion's second. Archery, Defense, Dueling, Thrown Weapon Fighting and Unarmed Fighting count in the attacks and Armor Class, and the rest are noted on the weapons they apply to. A style the character's sheet names (D&D Beyond lists it under Feats) counts without choosing it here, and the character builder asks a new Fighter for one.
- **Magic items** with attunement, up to three; attuned items that set a score or add to saves count.

W, or *Write to the sheet*, writes the attacks, Armor Class, coins, gear and attuned items to the sheet, and what was added under *Bonuses and traits*: a skill or save proficiency (or expertise) ticks its box and raises the number to what proficiency makes it, never lowering one; tools, languages, weapons and armor join the sheet's proficiencies; and feats and traits not yet on the sheet go in its features, under "Added in Character Keeper", Tough adding its hit points as it does. Writing again changes nothing more. Every weapon gets a row: those carried, and any the sheet itself lists, so a weapon written on the sheet by hand or by D&D Beyond is kept.

**Weapon mastery (2024 rules).** The masteries a sheet names are read from it: D&D Beyond lists them under Weapon Mastery as "Shotgun (Push)", and a weapon written as "Rapier (Vex)" counts too. Under Equipment a mastered weapon shows its mastery (hover for what it does), one mastered but not carried is listed under *Mastered, not carried*, without an attack until its menu carries it, and a carried weapon's menu masters it or not. The mastery is written first in the weapon's notes on the sheet. The modern and futuristic firearms have the 2024 Dungeon Master's Guide's names and masteries (Automatic Rifle, Semiautomatic Pistol, Shotgun and the rest). A level-up that brings more masteries (a fighter's fourth at level 4) asks which weapons; they're kept with the character and written to the sheet.

**Guns and ammunition.** A weapon with Reload shows how many shots are loaded, as the bar plugin counts them; the plugin spends one per attack (ten for burst fire), reloads, and keeps a Gunslinger's misfired gun out of use until it's repaired. A Giff's Firearms Mastery is read from the sheet or the species, and their firearms show *Loading ignored* (Reload still holds). Counting the ammunition itself is a switch under Equipment, off by default since many tables skip it; when it's on, the bullets, arrows or bolts carried are listed there and the plugin spends them.

## Bonuses and traits

B opens what the rules can't know about a character, for homebrew, a species from another book (Giff, say), or a feat Character Keeper has no numbers for:

- **Bonuses** to hit point maximum, Armor Class, initiative, speed, saving throws, Passive Perception, attack and damage rolls, and spell save DC and attack. ← → changes the highlighted one, Del sets it back to none.
- **Feats**, picked from a list or typed. Those with numbers count: Tough adds its hit points for every level, Alert, Mobile and Speedy, Observant, Resilient (Wisdom), Medium Armor Master, and the armor and weapon training feats.
- **Proficiencies**: skills, expertise, saving throws, armor, weapons, tools and languages.
- **Traits**, as text, which go on the printable sheet with the character's features.

For a character with a sheet, the sheet's own hit points, saves, skills and speed stay the sheet's; the bonuses count in its attacks and Armor Class.

## At the table

![A wizard's spells in mouse mode: cantrips and first-level spells, Fire Bolt opened with what it does, and a ⋯ button on each](docs/spells.png)

- **Features** (F): every feature on the character's sheet with what it does, as the table needs to read it out: the class's, the subclass's (a Gunslinger's trick shots, Gunsmith), the species' and the feats', with how often each can be used. Read from the sheet each time it changes, so a new D&D Beyond export shows straight away; `/` searches names and descriptions. **A** adds a feature of the character's own, with what it does and how often (it's one of the traits on **B**'s page too), **Enter** changes it and **Delete** removes it. **Delete** on one of the sheet's hides it instead, leaving the sheet as it is; **V** shows the hidden ones again. A character made in Character Keeper lists the builder's features and their own.
- **Spells** (M): the character's spells by level, from their sheet (a D&D Beyond export's spell pages, with casting time, range, duration, save and notes) or from the character builder, with the slots for each level on top. Highlighting a spell looks up what it does on the wiki for the character's rules, once. **Enter** casts it: with one slot it can use, that slot is spent; with a choice (a higher slot to upcast, a warlock's pact slot, or a ritual that needs none) a short list asks, and 1–9 pick. Clicking a slot uses it or gives it back. A long rest brings every slot back, a short rest a warlock's. Clerics, druids, wizards, paladins and artificers mark the spells prepared today with **P** (the sheet's marks to begin with; always-prepared spells stay prepared), and **V** lists only those. **A** adds a spell from the class's list, or by name; **Delete** removes one added here. The sheet itself isn't changed.
- **Death saves**: at 0 hit points the hit point card counts successes and failures. **D** rolls one (10 or more succeeds, a 1 is two failures, a 20 brings the character back with 1 hit point); damage while down is a failure, healing ends them, and a click on a circle marks one by hand.
- **Conditions** (K): Poisoned, Prone, Grappled and the rest, on or off, with what each does in the character's rules, and the level of exhaustion. A long rest takes a level of exhaustion away.
- **With the bar plugin**: the app and the [Omasheet bar plugin](https://github.com/merzeria/omasheet-plugin) share one character list, and each follows the other's changes as they're saved. The app also saves its numbers beside each character (attacks with what's carried, Armor Class, saves and skills), and the plugin's Sheet tab rolls with them. Middle clicking the plugin's d20 opens the app on the character it shows; with the app already open, its window switches to that character and comes forward rather than opening a second one.
- **Add from PDF** (I) takes a character from their sheet: the official fillable 5e sheet or a D&D Beyond export. The sheet is copied into `Documents/CharKeep`, and the copy is the one Character Keeper writes to; the original stays as it was.
- **Hit points** (H): `7` is damage, which temporary hit points soak first, `+5` heals, `t5` gives temporary hit points, `=30` sets them and `max 40` the maximum. They're written to the sheet a moment after the last change.
- **Resources**: what the class spends and gets back by resting, such as Second Wind, Action Surge, Rage, Channel Divinity, Ki and Bardic Inspiration, with as many uses as the character's level and rules give. 1 to 9 use one. *Add your own* adds anything else: one the app knows, such as a Gunslinger's Grit, needs only its name, and any other takes a number of uses.
- **Rests**: R is a short rest. Spend hit dice, typing what you rolled at the table or letting the app roll, and Constitution is added to each. L is a long rest: hit points, resources, and all the hit dice back in the 2024 rules, or half of them in the 2014 ones.
- **XP** (X): `300` adds, `-50` takes away and `=6500` sets; for milestone levelling, `4` or `+1` sets the level. Once a level is reached, the level-up waits on the character's page.

## The party and the fight

![A fight in round 1: the party and four bandits in initiative order, with hit points and Armor Class, one bandit down](docs/party.png)

**P** shows everyone in the character list at once: portrait, hit points, Armor Class, passive Perception, conditions, and death saves for anyone down. It's also an initiative tracker for running a fight:

- **A** adds monsters. Search [Open5e](https://open5e.com)'s monsters for the 2014 or 2024 rules (a Goblin Warrior comes with AC 15, 10 hit points and +2 initiative), or type any name and its numbers by hand. Several at once are numbered (Goblin 1, Goblin 2), and their hit points can be rolled from their dice instead of taking the average.
- **Enter** types the highlighted one's initiative, then moves on to the next without one, so the players can call out their rolls in turn. **R** rolls the rest: d20 plus each one's bonus.
- **Space** starts the fight and moves to the next turn, **Shift+Space** goes back one. The round goes up at the top of the order, and monsters at 0 hit points are passed over.
- **H** takes damage or healing for whoever is highlighted (`7`, `+5`, `t5`, as on the overview), **K** their conditions, and **Delete** takes them out of the fight.
- **Beside the list** (below it in a narrow window) is whoever is highlighted, as a DM wants them. A character shows their saving throws, passive Perception, Insight and Investigation, spell save DC, languages and best skills. A monster from Open5e shows its whole stat block: speed, senses, saves, skills, resistances and immunities, traits, and its actions, bonus actions, reactions and legendary actions, with a button to roll each attack and its damage. The stat block is fetched once and kept for offline use.
- **D** is a group roll: a save, a skill check or an ability check for the party, the monsters or everyone, with advantage or disadvantage, against a DC if you give one. Each one's roll is listed, with who passed. A monster typed in by hand has no stat block, so it rolls at +0 and is marked so.
- **Z** types what the highlighted one is concentrating on. When they take damage, the page reminds you of the Constitution save and its DC (10, or half the damage); when they drop to 0, their concentration ends.
- A character's hit points and conditions are their own, so the overview, their sheet and the bar plugin follow what happens in the fight. Monsters keep theirs in the fight, which is saved in `~/Documents/CharKeep/encounter.json` and is still there when the app opens again. **End the fight** sends the monsters away and clears initiative.

**U**, on any page (or *Rules* in the ☰ menu), opens a short rules reference: the conditions, exhaustion, cover, typical DCs, concentration, travel pace, light, grappling, falling and resting, and the weapon masteries, in the 2014 or 2024 wording. Typing filters it, so `grap` finds grappling and the Grappled condition.

## Pictures

**V** (or a click on the round portrait beside the name) shows the character's pictures: a full picture from head to toe, to show the table, and a portrait whose round crop appears in the character list, beside the name and on the bar plugin's cards. Choose a picture or drop one on its place; drag the circle to move the crop and scroll to size it. JPEG, PNG and WebP work, and copies are kept in `~/Documents/CharKeep/pictures/`, so the originals stay where they are. D&D Beyond's PDF leaves its picture out, so save it from the site and add it here.

The **Prompt** tab makes a prompt to paste into any image generator, from what the app knows: species, class and subclass, how the sheet describes them (age, height, skin, eyes, hair), and the armour and weapons they carry now, so new gear shows up by itself. Write what has changed beside it (a lost arm, a scar, a new cloak) and a style of your own if you like; both are kept with the character, and **Copy** puts the portrait's or the full picture's prompt on the clipboard.

## A character card

**Ctrl+P** (or *Printable card* under **V**) makes a one-page PDF to show the table who the character is: their full picture (or portrait), name, species, class, subclass and background, then Armor Class, hit points, initiative, speed, passive Perception and proficiency, the six abilities, their attacks, how the sheet describes their looks, and their features by where they come from. It's black on white so it prints well, on A4, or on Letter where that's the paper. It's saved in `~/Documents/CharKeep/` as `<Name> card.pdf`, never over an existing file, and opens to print from the note that says it's ready.

## The session log

![A session titled The night barges: notes, damage, a spell cast, a fight, a condition, a short rest and XP, each with its time](docs/log.png)

**J** opens the session log: what happened at the table, newest session first. Damage and healing, temporary hit points, XP and levels, conditions and exhaustion, rests, spells cast with a slot, resources used, and each fight's end (who you fought, how many rounds, how many fell) are written down as they happen, with the time. What the bar plugin changes goes in too: the app writes it when it next reads the list, so several changes made while it was closed show as one. **A** writes a note of your own ("Met the smuggler Varo at the docks"). A session is a run of play with no break of eight hours, or one begun with *New session*; **Enter** gives the highlighted one a title. *Everyone* or one character filters it, *Copy session* puts it on the clipboard as text for the group chat, and **Delete** removes a line, with **Ctrl+Z** to put it back. It's kept in `session-log.json` beside the character list.

## Spell cards

On the spells (**M**), **Ctrl+P** or *Spell cards* makes a card for each spell listed, playing-card size (63.5 by 88.9 mm), nine to a page, to cut out and keep at the table. Each has the spell's name and level, its school, casting time, range, components and duration, and what it does, looked up on the wiki all at once; a reaction's trigger and the material a spell needs lead the text. A spell too long for one card goes on over the next. The cards follow what's listed, so **V** (only the prepared) or a search prints just those. They're saved as `<Name> spell cards.pdf` beside the sheets, never over an existing file.

## A printable sheet

S makes a fresh copy of the official fillable sheet (downloaded once from Wizards of the Coast and checked) filled with the character: scores, saves and skills ticked, attacks, equipment, features, proficiencies, spells and slots. It goes in `~/Documents/CharKeep/`, never over an existing file, and becomes the sheet of a character who had none. A D&D Beyond export can be copied onto it too, to print on the plain sheet.

## Levelling up

![A wizard's level-up at its first step: which class gains the level, with what multiclassing into each of the others needs](docs/levelup.png)

A level-up goes through:

- **Class**: the one the character has, or another, which is multiclassing. A new class starts at level 1 with its hit die and the proficiencies multiclassing brings; the 13 its abilities need is a warning, not a lock. The class's own level decides its features, Ability Score Improvements, subclass and spells; the total decides the proficiency bonus and XP.
- **Skill**: a new Bard, Ranger or Rogue brings one skill: any for a bard, one of the class's own for the others. It's ticked on the sheet, with the proficiency bonus added to the skill and its passive score.
- **Hit points**: the average, or one roll (from the system's random source) that stands once it's made.
- **Ability or feat**, at an Ability Score Improvement: +2 to one score or +1 to two, or a feat from the wiki's list (the 2024 rules' General feats, Epic Boons from level 19), with the +1 most 2024 feats bring. A raised score carries through to everything that uses it: the modifier, saves, skills, passives, initiative, spell save DC and attack, the attack and damage of weapons that use it, and hit points for Constitution.
- **Subclass**, when its level comes, or once for a character whose subclass Character Keeper doesn't know yet. Pick from the wikis' list, look one up by name, or paste a link to its page on dnd5e.wikidot.com, dnd2024.wikidot.com, dandwiki.com or dnd-5e.fandom.com (such as `https://dnd-5e.fandom.com/wiki/Fighter#Rune_Knight`). Its features arrive at their levels from then on.
- **Spells**, for casters (Eldritch Knights and Arcane Tricksters too): the class's list, up to the highest level the new slots reach, with the class table's counts as a guide.
- **Review**: everything that changes, before anything is written.

Writing a level updates the class and level, proficiency bonus and everything proficient, maximum hit points and hit dice, spell slots, the chosen spells (on the official sheet's lines for their level, or in a D&D Beyond export's spell table), and adds the new features with links to their pages. The previous file is kept beside the sheet as `<name>.pdf.bak`. Anything Character Keeper can't decide for the player, such as Armor Class after a Dexterity increase, is listed when it's done.

A character with several classes shows them as "Fighter 3 / Wizard 2", read that way from a D&D Beyond sheet and written that way on it. Hit dice are counted per die, spent largest first; spell slots follow the multiclass spellcaster table, with a warlock's pact slots apart; resources and fighting styles come from each class at its own level. The Spells page shows a casting line for each class, finds spells to add in every class's list (each marked with its classes), and asks only the spells of a class that prepares (Cleric, Druid, Wizard, Paladin, Artificer) to be prepared; a Sorcerer's or Bard's are always ready.

It works with the official fillable 5e sheet and with D&D Beyond's PDF exports. Characters without a sheet level up in the character list only. G opens rpgbot.net's guide to the character's class, for what to pick.

## Sharing a character

**Ctrl+E**, or *Share this character* in the ☰ menu, saves the character as one file, `<Name>.charkeep`, beside the others: everything about them, with their pictures and sheet. Send it to whoever should have them, such as the DM or a friend's computer. A double-click on the file adds it to their Character Keeper (on Windows once Character Keeper has been opened there once), as does *Add from PDF*, and the character is added beside any of the same name, with nothing written over. A shared file is taken with care: only what a character has is read from it, and pictures and sheets must be what they say they are.

## On your phone

[Character Keeper for Sailfish OS](https://github.com/merzeria/charkeep-sailfish) is the phone version, version 2.0.0 or later: hit points, rolls, spells, rests, the party's fights, level-ups and the rest, at the table. **Sync with phone** in the ☰ menu brings the two together over your home network: Character Keeper shows this computer's address and a 6-digit code to type on the phone, and both end up with the same characters, sheets and pictures. Where both changed the same thing, what changes at the table (hit points, slots, resources, conditions, coins and gear) comes from the phone, and the rest from the computer. Character Keeper listens only while that window is open, for ten minutes at most, and backs up the list first. If the phone can't reach the computer, let port 52790 in through the firewall from your home network.

A single character can also go to the phone as a shared `.charkeep` file.

## Backups and where characters are kept

Character Keeper backs up the characters, their pictures and sheets, the session log and the fight each time it opens, every two hours while it's open, and before a level-up, whenever something changed since the last backup. The newest 20 are kept in a `backups` folder beside the characters. **Settings → Restore…** puts one back: everything as it was then, after backing up what's there now so that can be had again. *Back up now* makes one there and then.

Characters live in `Documents/CharKeep` unless **Settings → Change…** chooses another folder, such as one OneDrive or Dropbox keeps, which backs them up and has them on other computers too. Everything is copied there, backups included, and the old folder is left as it was; a folder that already has characters (from another computer) is used as it is, with nothing copied over it. Character Keeper then starts again on the new folder. The Omarchy bar plugin keeps reading `Documents/CharKeep`.

## Shortcuts

These are the keys as they come; Settings changes them, and the buttons and **?** follow.

| Key | Action |
| --- | --- |
| Space | Level up, then go on to the next step |
| Esc | Go back a step, or leave a search field |
| ↑ ↓ | Choose a character, or move through a list |
| Enter | Pick what's highlighted in a list |
| ← → | Lower or raise the highlighted value |
| A / R | Average or rolled hit points; on the Equipment and Bonuses pages A adds, in the builder R rolls |
| F | Switch between ability scores and a feat |
| / | Search the list |
| N | Make a new character |
| + / − | In the builder, the starting level |
| I | Add a character from their PDF sheet |
| H | Hit points: `7` damage, `+5` heal, `t5` temporary, `=30` set, `max 40` |
| X | Give XP (`300`, `-50`, `=6500`), or set a milestone level (`4`, `+1`) |
| L | Long rest: hit points, hit dice and resources back |
| R | Short rest: spend hit dice (↑ ↓), type your roll or let the app roll, and resources come back |
| 1–9 | Use one of a resource, such as Second Wind |
| D | At 0 hit points: roll a death save |
| K | Conditions and exhaustion |
| E | Equipment, and back |
| B | Bonuses, feats, proficiencies and traits |
| Del | Remove the highlighted item |
| P | Proficient with the highlighted weapon, or not |
| T | Attune to the highlighted magic item, or end it |
| Shift ← → | Change coins by 10 |
| W | Write equipment to the sheet |
| S | Make a fresh printable sheet |
| G | Open rpgbot.net's guide to the class |
| O | Open the character's sheet |
| ? | Show or hide the shortcuts |
| C | Hide or show the character list, for a narrow window (remembered) |
| F | The character's features, and what they do; / searches them |
| V | On the features: show or leave out the hidden ones |
| M | The character's spells, with their slots |
| V | The character's pictures, and a prompt for making one (on the overview) |
| P | The party, and the fight in initiative order |
| J | The session log: what happened, session by session |
| A, Enter, Delete, Ctrl+Z | In the log: write a note, title a session, remove a line, put it back |
| Ctrl+P | Make a printable card of the character, or on the spells, a card for each spell |
| Ctrl+E | Share the character as one file, with their pictures and sheet, for someone else's Character Keeper |
| Space, Shift+Space | In a fight: the next turn, or back one |
| A, R | In the party: add monsters, or roll the initiative still missing |
| Enter, H, K | In the party: type the highlighted one's initiative, hit points or conditions |
| D, Z | In the party: a save or check for everyone, or what the highlighted one is concentrating on |
| U | The rules: conditions, exhaustion, cover, DCs, concentration, travel and more |
| Enter, P | On the spells: cast the highlighted one, or prepare it |
| Q | Quit (asks first in the middle of a level-up or a new character) |
| Ctrl+, | Settings: keyboard or mouse, and the keys |

## Where things come from

- Characters: `~/Documents/CharKeep/characters.json`, beside the sheets the app makes, and shared with the [Omasheet bar plugin](https://github.com/merzeria/omasheet-plugin); either can change it and the other follows. `CHARKEEP_STORE=<file> charkeep` uses another list, to try things on made-up characters. To move to another computer, copy the whole `CharKeep` folder: sheets inside it stay linked wherever it ends up, while sheets elsewhere keep their full path.
- Class tables, subclasses, feats and spells: [dnd5e.wikidot.com](https://dnd5e.wikidot.com) for the 2014 rules and [dnd2024.wikidot.com](https://dnd2024.wikidot.com) for 2024, and a subclass's features from a page there or on [dandwiki.com](https://www.dandwiki.com) (homebrew). Only names, levels and table values are used, with links to the pages, and they're kept for 30 days in `~/.cache/charkeep`.
- Species, backgrounds, magic items and the 2014 books' subclasses beyond those: [the D&D 5e Wiki on Fandom](https://dnd-5e.fandom.com), read through its MediaWiki API and kept for 30 days in `~/.cache/charkeep`. Only names, numbers and short facts are used, with a link to the page.
- More species, backgrounds and magic items: the index pages of [dnd2024.wikidot.com](https://dnd2024.wikidot.com) for the 2024 books, and [Open5e](https://open5e.com)'s API (`api.open5e.com`) for the SRDs and openly licensed books. The lists are fetched the first time they're searched, and an entry when it's picked; both are kept for 30 days like the rest.
- Weapons, armor, gear, magic items, feats, species, backgrounds and kits: `src/rules.json`, from the System Reference Document 5.1 and 5.2 by Wizards of the Coast, under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
- The blank sheet: [the official fillable 5e character sheet](https://media.wizards.com/2016/dnd/downloads/5E_CharacterSheet_Fillable.pdf), cached in `~/.cache/charkeep`.
- Class guides: [rpgbot.net](https://rpgbot.net), opened in the browser. It has none for the Blood Hunter or the Mystic, so they have no link.
- Reading and writing sheets needs Python 3 and pypdf (see [Building](#building) for the package on each distribution); `src/sheet.py`, compiled into the app, does it.

`charkeep <id>` opens with that character selected; the bar plugin's level-up box has a button for it.

## On Windows

Character Keeper also runs on Windows. Download `CharKeep-windows-x64.zip` from the [latest release](https://github.com/merzeria/charkeep/releases/latest), unpack it anywhere (a USB stick works), and run `CharKeep.exe`. It needs no installer, and has Python and pypdf inside.

Characters are kept in `Documents\CharKeep`, as on Linux, or in a folder of your choosing, such as OneDrive's (see [Backups](#backups-and-where-characters-are-kept)). *Add from PDF*, under the character list or in the ☰ menu, adds a character from their PDF sheet. For using it with the mouse, choose *Mouse* in Settings (see [Mouse or keyboard](#mouse-or-keyboard)). The app follows the Windows display language, light or dark mode, and accent colour, and uses the [Inter](https://rsms.me/inter/) font, which is bundled under the SIL Open Font License.

Windows may warn about an app from an unknown publisher the first time, since the build isn't signed: choose *More info*, then *Run anyway*.

When a newer version is out, a line at the top of the window says so, with a link to download it. Character Keeper asks GitHub once a day which version is newest; nothing about you or your characters is sent, nothing is installed by itself, and Settings can turn it off.

## On Linux, with Flatpak

Download `CharKeep-x86_64.flatpak` from the [latest release](https://github.com/merzeria/charkeep/releases/latest) and open it, which offers it in GNOME Software or KDE Discover, or install it from a terminal:

```bash
flatpak install --user CharKeep-x86_64.flatpak
```

It brings its own Python and pypdf, and fetches the KDE runtime it runs on from [Flathub](https://flathub.org/setup), which needs to be set up once. It keeps the characters in `Documents/CharKeep`, follows Omarchy's or Ryoku's colours or the system's own, and looks things up on the internet as the other builds do. A new version is a new download for now.

Inside the Flatpak the characters stay in `Documents`, the window's corners follow the system rather than Hyprland's rounding, and the Omasheet bar plugin can't open the app; the Arch package below has none of these limits.

## On Arch, Ryoku and Omarchy

Download `charkeep-<version>-x86_64.pkg.tar.zst` from the [latest release](https://github.com/merzeria/charkeep/releases/latest) and install it with pacman, which brings Qt, Python and pypdf along:

```bash
sudo pacman -U charkeep-*-x86_64.pkg.tar.zst
```

Or build the package yourself from `packaging/aur/PKGBUILD`:

```bash
git clone https://github.com/merzeria/charkeep.git && cd charkeep/packaging/aur
makepkg -si
```

## Building

It needs Qt 6.6 or newer (Qt Quick Controls, SVG and, on Wayland, the Wayland platform plugin), CMake, a C++17 compiler, and Python 3 with pypdf.

| Distribution | Packages |
| --- | --- |
| Arch, Ryoku, Omarchy | `sudo pacman -S base-devel cmake qt6-base qt6-declarative qt6-svg qt6-wayland python-pypdf` |
| Debian 13, Ubuntu 25.04 and newer | `sudo apt install build-essential cmake qt6-base-dev qt6-declarative-dev qt6-svg-dev qt6-wayland qml6-module-qtquick-controls qml6-module-qtquick-layouts qml6-module-qtquick-templates qml6-module-qtquick-window python3-pypdf` |
| Fedora | `sudo dnf install gcc-c++ cmake qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg-devel qt6-qtwayland python3-pypdf` |

Without a package for pypdf, `pip install pypdf` does as well.

```bash
git clone https://github.com/merzeria/charkeep.git && cd charkeep
bin/build
bin/test
cmake --install build --prefix ~/.local   # adds it to the app launcher
```

The Debian and Fedora lines are untested; if one is short a package, the build or the first start names it.

The Windows zip is built by `.github/workflows/windows.yml` on every push, and attached to the release when a `v*` tag is pushed.

`bin/screenshots` remakes the pictures in `docs/` from the made-up characters in `docs/sample-characters.json`, with their session log and a fight going on (`docs/sample-session-log.json` and `docs/sample-encounter.json`).

`bin/test` runs the app's tests offscreen, including a level-up, a new character, equipment, the party, the session log and the settings driven through the window with the keyboard and the mouse, and `tests/test_sheet.py` for the sheet and wiki handling.
