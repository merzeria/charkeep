"""Tests for src/sheet.py's wiki parsing and level-up arithmetic. They use
small HTML samples in the shape of each wiki and fields made in memory, so
they need no network. The saving tests make a small fillable PDF of their own."""

import contextlib
import io
import json
import errno
import os
import sys
import tempfile
import unittest
from unittest import mock

# Importing sheet.py would leave a __pycache__ in the source tree.
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src"))
import sheet  # noqa: E402

WIKIDOT_SUBCLASS = """<div class="page-title page-header"><span>Fighter: Gunslinger (HB)</span></div>
<div id="page-content"><p>Source: D&amp;D Beyond</p>
<h3><span>Firearm Proficiency</span></h3><p>Starting when you choose this archetype at 3rd level, you gain...</p>
<h3><span>Firearm Properties</span></h3><p>Reload. The weapon can be fired a number of times.</p>
<h3><span>Quickdraw</span></h3><p>When you reach 7th level, you add your proficiency bonus...</p>
</div><div id="page-info">page revision</div><h3>Menu at 5th level</h3>"""

WIKIDOT_2024 = """<div id="page-content"><h3>Level 3: Combat Superiority</h3><p>Your experience...</p>
<h3>Level 10: Improved Combat Superiority</h3><p>Your Superiority Die becomes a d12.</p></div>"""

DANDWIKI = """<title>Gunslinger (5e Subclass) - D&amp;D Wiki</title>
<div id="mw-content-text"><h3>Gunslinger</h3><p>For a renegade few, battle sounds different.</p>
<dl><dt>Grit</dt><dd>At 3rd level, as a bonus action you can gain advantage...</dd>
<dt>Dead Shot</dt><dd>Also at 7th level, when you score a critical hit...</dd></dl>
</div><div class="printfooter">Retrieved</div><h3>Navigation at 2nd level</h3>"""

CLASS_PAGE = """<a href="http://dnd5e.wikidot.com/fighter:battle-master">Battle Master</a>
<a href="http://dnd5e.wikidot.com/fighter:brute-ua">Brute</a>
<a href="/fighter:main">Fighter</a><a href="/fighter:battle-master">Battle Master</a>
<a href="/wizard:evoker">Evoker</a>"""

FEATS_2024 = """<h1><span>Origin Feats</span></h1><table><tr><td><a href="/feat:alert">Alert</a></td></tr></table>
<h1><span>General Feats</span></h1><table><tr><td><a href="/feat:actor">Actor</a></td></tr></table>
<a href="/feat:alert">Alert</a>"""

SPELLS = """<table class="wiki-content-table"><tr><th>Spell Name</th><th>School</th><th>Casting Time</th>
<th>Range</th><th>Duration</th><th>Components</th></tr>
<tr><td><a href="/spell:fire-bolt">Fire Bolt</a></td><td>Evocation</td><td>1 Action</td><td>120 Feet</td>
<td>Instantaneous</td><td>V, S</td></tr></table>
<table class="wiki-content-table"><tr><th>Name</th><th>School</th><th>Spell lists</th><th>Casting Time</th>
<th>Range</th><th>Components</th><th>Duration</th></tr>
<tr><td>Shield</td><td>Abjuration</td><td>Sorcerer, Wizard</td><td>Reaction</td><td>Self</td><td>V, S</td>
<td>1 round</td></tr></table>"""


def fields(**values):
    """Text fields in a row, far enough apart that none reads as another's
    proficiency marker."""
    return {name: sheet.Field(name, value, 0, [i * 100, 0, i * 100 + 50, 10], "/Tx")
            for i, (name, value) in enumerate(values.items())}


def plan(prof_from=2, prof_to=2, level_to=4):
    return {"profFrom": prof_from, "profTo": prof_to, "to": level_to}


# The D&D 5e Wiki's pages arrive as wikitext in an API reply.
def fandom_reply(title, text, categories=()):
    import json
    return json.dumps({"parse": {"title": title, "wikitext": {"*": text},
                                 "categories": [{"*": c} for c in categories]}})


FANDOM_SPECIES = """From [[Astral Adventurer's Guide]], page 12.
== Traits ==
'''''Ability Score Increase.''''' When determining your character's ability scores, increase one score by 2 and increase a different score by 1.
'''''Size.''''' You are Medium.
'''''Speed.''''' Your walking speed is 30 feet, and you have a swimming speed equal to your walking speed.
'''''Firearms Mastery.''''' You have proficiency with all firearms and ignore the loading property.
'''''Hippo Build.''''' You count as one size larger when determining your carrying capacity.
=== Hill Giff ===
'''''Ability Score Increase.''''' Your Wisdom score increases by 1.
'''''Toughness.''''' Your hit point maximum increases by 1, and it increases by 1 every time you gain a level.
= Unearthed Arcana =
'''''Damage Dealer.''''' Not this one.
"""

FANDOM_BACKGROUND = """== Overview ==
* '''Skill Proficiencies:''' [[Arcana]], History
* '''Languages:''' Two of your choice
* '''Equipment:''' A bottle of black ink, a quill, a small knife, a letter from a dead colleague posing a question you have not yet been able to answer, a set of common clothes, and a pouch containing 10 gp
"""

FANDOM_CLASS = """== Martial Archetype ==
* [[#Champion|Champion]] (Player's Handbook, page 72)
* [[#Rune Knight|Rune Knight]] (Tasha's Cauldron of Everything, page 44)
== Champion ==
=== Improved Critical ===
Beginning when you choose this archetype at 3rd level, your weapon attacks score a critical hit on a roll of 19 or 20.
=== Survivor ===
At 18th level, you attain the pinnacle of resilience in battle.
== Rune Knight ==
=== Rune Carver ===
At 3rd level, you can use magic runes.
== Extra Attack ==
Beginning at 5th level, you can attack twice.
"""


class Wiki(unittest.TestCase):
    def test_features_from_wikidot(self):
        found = sheet.parse_features(WIKIDOT_SUBCLASS)
        self.assertEqual(found["title"], "Fighter: Gunslinger (HB)")
        self.assertEqual([(f["level"], f["name"]) for f in found["features"]],
                         [(3, "Firearm Proficiency"), (7, "Quickdraw")])

    def test_features_named_by_level(self):
        found = sheet.parse_features(WIKIDOT_2024)
        self.assertEqual([(f["level"], f["name"]) for f in found["features"]],
                         [(3, "Combat Superiority"), (10, "Improved Combat Superiority")])

    def test_features_from_dandwiki(self):
        found = sheet.parse_features(DANDWIKI)
        self.assertEqual([(f["level"], f["name"]) for f in found["features"]], [(3, "Grit"), (7, "Dead Shot")])
        self.assertEqual(sheet.subclass_name(found["title"], "Fighter"), "Gunslinger")
        self.assertEqual(sheet.subclass_name("Fighter: Gunslinger (HB)", "Fighter"), "Gunslinger")

    def test_subclass_links(self):
        found = sheet.parse_subclass_links(CLASS_PAGE, "dnd5e.wikidot.com", "fighter")
        self.assertEqual([(f["name"], f["ua"]) for f in found], [("Battle Master", False), ("Brute", True)])
        self.assertEqual(found[0]["url"], "https://dnd5e.wikidot.com/fighter:battle-master")

    def test_feats(self):
        found = sheet.parse_feats(FEATS_2024)
        self.assertEqual([(f["name"], f["category"]) for f in found], [("Alert", "Origin Feats"), ("Actor", "General Feats")])

    def test_spells(self):
        found = sheet.parse_spells(SPELLS)
        self.assertEqual([(s["name"], s["level"], s["time"], s["duration"]) for s in found],
                         [("Fire Bolt", 0, "1 Action", "Instantaneous"), ("Shield", 1, "Reaction", "1 round")])

    def test_only_wiki_links(self):
        self.assertEqual(sheet.source_url("dnd5e.wikidot.com/fighter:gunslinger"),
                         "https://dnd5e.wikidot.com/fighter:gunslinger")
        self.assertEqual(sheet.source_url("http://dandwiki.com/wiki/Gunslinger_(5e_Subclass)"),
                         "https://www.dandwiki.com/wiki/Gunslinger_(5e_Subclass)")
        for bad in ["https://example.com/x", "https://dnd5e.wikidot.com/../etc", "https://dnd5e.wikidot.com/x?y=1",
                    "https://dnd5e.wikidot.com.evil.com/x", "file:///etc/passwd", ""]:
            self.assertIsNone(sheet.source_url(bad), bad)


class Choices(unittest.TestCase):
    def test_checked_and_cut(self):
        choices = sheet.parse_choices('{"asi": {"dex": 2, "xyz": 1}, "feat": {"name": "Tough\\u0000", "url": "https://evil.com/"},'
                                      ' "spells": [{"name": "Shield", "level": 99}]}')
        self.assertEqual(choices["asi"], {"dex": 2})
        self.assertEqual(choices["feat"], {"name": "Tough", "url": ""})
        self.assertEqual(choices["spells"][0]["level"], 9)

    def test_too_many_points(self):
        with self.assertRaises(ValueError):
            sheet.parse_choices('{"asi": {"dex": 2, "con": 1}}')


class Abilities(unittest.TestCase):
    def test_dexterity_carries_through(self):
        f = fields(**{"DEX": "18", "DEXmod ": "+4", "STR": "12", "ST Dexterity": "+4", "Stealth": "+4",
                      "Init": "+4", "Wpn Name": "Rapier", "Wpn1 AtkBonus": "+6", "Wpn1 Damage": "1d8+4 Piercing",
                      "Wpn Name 2": "Club", "Wpn2 AtkBonus": "+3", "Wpn2 Damage": "1d4+1"})
        values = {}
        notes = sheet.ability_values(f, plan(), {"dex": 2}, values)
        self.assertEqual(values["DEX"], "20")
        self.assertEqual(values["DEXmod "], "+5")
        self.assertEqual(values["ST Dexterity"], "+5")
        self.assertEqual(values["Stealth"], "+5")
        self.assertEqual(values["Init"], "+5")
        self.assertEqual(values["Wpn1 AtkBonus"], "+7")
        self.assertEqual(values["Wpn1 Damage"], "1d8+5 Piercing")
        self.assertNotIn("Wpn2 AtkBonus", values)
        self.assertIn("ac", notes)

    def test_odd_score_changes_no_modifier(self):
        f = fields(INT="16", INTmod="+3", Arcana="+5")
        values = {}
        sheet.ability_values(f, plan(), {"int": 1}, values)
        self.assertEqual(values, {"INT": "17", "INTmod": "+3"})

    def test_capped_at_twenty(self):
        f = fields(STR="19", STRmod="+4")
        values = {}
        sheet.ability_values(f, plan(), {"str": 2}, values)
        self.assertEqual(values["STR"], "20")

    def test_constitution_counts_every_level(self):
        f = fields(CON="15", CONmod="+2", MaxHP="36")
        values = {"MaxHP": "46"}
        sheet.ability_values(f, plan(level_to=4), {"con": 1}, values)
        self.assertEqual(values["MaxHP"], "50")

    def test_same_modifier_is_the_players_call(self):
        f = fields(STR="14", DEX="14", **{"Wpn Name": "Dagger", "Wpn1 AtkBonus": "+4"})
        values = {}
        notes = sheet.ability_values(f, plan(), {"dex": 2}, values)
        self.assertNotIn("Wpn1 AtkBonus", values)
        self.assertIn("weapon:Dagger", notes)

    def test_spellcasting_follows_its_ability(self):
        f = fields(WIS="15", spellCastingAbility0="WIS", spellSaveDC0="12", spellAtkBonus0="+4")
        values = {}
        sheet.ability_values(f, plan(), {"wis": 1}, values)
        self.assertEqual(values["spellSaveDC0"], "13")
        self.assertEqual(values["spellAtkBonus0"], "+5")


class Spells(unittest.TestCase):
    def test_beyond_table_no_room_for_a_heading(self):
        # Six rows hold the four there and two new spells, but not the new
        # 1st-level heading as well, so nothing is written.
        names = ["=== CANTRIPS ===", "Light", "=== 2nd LEVEL ===", "Hold Person", "", ""]
        f = fields(**{"SpellName%d" % i: n for i, n in enumerate(names)})
        values = {}
        notes = sheet.spell_values(f, [{"name": "Shield", "level": 1}, {"name": "Mage Hand", "level": 0}], values, "Wizard")
        self.assertEqual(notes, ["spells-full"])
        self.assertEqual(values, {})

    def test_beyond_table_full(self):
        f = fields(**{"SpellName0": "=== CANTRIPS ===", "SpellName1": "Light"})
        self.assertEqual(sheet.spell_values(f, [{"name": "Shield", "level": 1}], {}, "Wizard"), ["spells-full"])

    def test_beyond_table_fills(self):
        names = ["=== CANTRIPS ===", "Light", "=== 2nd LEVEL ===", "Hold Person", "", "", "", ""]
        f = fields(**{"SpellName%d" % i: n for i, n in enumerate(names)})
        values = {}
        sheet.spell_values(f, [{"name": "Shield", "level": 1}, {"name": "Mage Hand", "level": 0}], values, "Wizard")
        rows = [values.get("SpellName%d" % i, names[i]) for i in range(len(names))]
        self.assertEqual(rows, ["=== CANTRIPS ===", "Light", "Mage Hand", "=== 1st LEVEL ===", "Shield",
                                "=== 2nd LEVEL ===", "Hold Person", ""])

    def test_known_spell_skipped(self):
        names = ["=== CANTRIPS ===", "Light", ""]
        f = fields(**{"SpellName%d" % i: n for i, n in enumerate(names)})
        values = {}
        sheet.spell_values(f, [{"name": "light", "level": 0}], values, "Wizard")
        self.assertEqual(values, {})


def sheet_fields(*names):
    """Named fields; the damage boxes wide unless they say otherwise."""
    return {name: sheet.Field(name, "", 0, [0, i * 20, 120, i * 20 + 10], "/Tx") for i, name in enumerate(names)}


class Equipment(unittest.TestCase):
    DATA = {"ac": 17, "coins": {"gp": 41, "cp": 3},
            "attacks": [{"name": "Pistol", "bonus": "+6", "damage": "1d10+4 piercing", "notes": "Loading"},
                        {"name": "Dagger", "bonus": "+6", "damage": "1d4+4 piercing"},
                        {"name": "Unarmed Strike", "bonus": "+4", "damage": "3 bludgeoning"}],
            "items": [{"name": "Rations (1 day)", "qty": 5, "weight": 2}, {"name": "Rope", "qty": 1, "weight": 10}],
            "attuned": ["Cloak of Protection"], "weightCarried": 20, "capacity": 270, "pushDragLift": 540}

    def test_beyond_sheet(self):
        f = sheet_fields("Wpn Name", "Wpn1 AtkBonus", "Wpn1 Damage", "Wpn Notes 1", "Wpn Name 2", "Wpn2 AtkBonus  ",
                         "Wpn2 Damage  ", "AC", "GP", "CP", "Eq Name0", "Eq Qty0", "Eq Weight0", "Eq Name1",
                         "Eq Qty1", "Eq Weight1", "Attuned Name1", "Attuned Name2", "Weight Carried", "Encumbered")
        values = {}
        notes = sheet.equipment_values(f, self.DATA, values)
        self.assertEqual(values["Wpn Name"], "Pistol")
        self.assertEqual(values["Wpn Notes 1"], "Loading")
        self.assertEqual(values["Wpn2 Damage  "], "1d4+4 piercing")
        self.assertEqual(values["AC"], "17")
        self.assertEqual((values["GP"], values["CP"]), ("41", "3"))
        self.assertEqual((values["Eq Name0"], values["Eq Qty0"], values["Eq Weight0"]), ("Rations (1 day)", "5", "10 lb."))
        self.assertEqual((values["Attuned Name1"], values["Attuned Name2"]), ("Cloak of Protection", ""))
        self.assertEqual(values["Encumbered"], "270 lb.")
        # The unarmed strike had no row, and no box to go in.
        self.assertEqual(notes, ["attacks-full"])

    def test_official_sheet(self):
        f = sheet_fields("Wpn Name", "Wpn1 AtkBonus", "Wpn1 Damage", "AttacksSpellcasting", "Equipment")
        f["Wpn1 Damage"].rect = [0, 0, 60, 10]
        values = {}
        notes = sheet.equipment_values(f, self.DATA, values)
        # A narrow damage box gets short damage types; what doesn't fit a row
        # goes in the attacks box, and gear is a list.
        self.assertEqual(values["Wpn1 Damage"], "1d10+4 P")
        self.assertIn("Dagger  +6  1d4+4 piercing", values["AttacksSpellcasting"])
        self.assertEqual(values["Equipment"], "Rations (1 day) ×5\nRope")
        self.assertEqual(notes, [])

    def test_values_are_checked(self):
        with self.assertRaises(ValueError):
            sheet.parse_values("[1, 2]")
        with self.assertRaises(ValueError):
            sheet.parse_values("{" + " " * (300 * 1024) + "}")
        values = {}
        sheet.equipment_values(sheet_fields("Wpn Name", "AC", "GP"),
                               {"attacks": [{"name": {"x": 1}}, "junk"], "ac": "17; rm", "coins": {"gp": -5}}, values)
        self.assertEqual(values, {"Wpn Name": "", "GP": "0"})

    def test_long_lines_wrap(self):
        text = sheet.wrap_text("* Second Wind • As a Bonus Action you regain hit points.\n\n  | 2 / Long Rest", 80, 7)
        self.assertTrue(all(len(line) <= 21 for line in text.split("\n")))
        self.assertIn("  | 2 / Long Rest", text)


class Mastery(unittest.TestCase):
    def test_reads_masteries_as_dndbeyond_writes_them(self):
        text = ("* Weapon Mastery \u2022 PHB-2024 91 \n\n   | Automatic Rifle (Slow) \u2022  \nSlow. If you hit...\n\n"
                "   | Semiautomatic Pistol (Vex) \u2022  \nVex. If you hit...\n\n"
                "   | Slow (Automatic Rifle): Special \n\n   | Vex (Semiautomatic Pistol): Special \n\n"
                "   | Topple (Maul): Special \n\n* Tough \u2022 PHB-2024 202 \n")
        found = sheet.masteries_of(fields(FeaturesTraits4=text, **{"Wpn Name": "Rapier (Vex)", "Wpn Name 2": "Club"}))
        self.assertEqual([(m["weapon"], m["mastery"]) for m in found],
                         [("Automatic Rifle", "Slow"), ("Semiautomatic Pistol", "Vex"), ("Maul", "Topple"), ("Rapier", "Vex")])

    def test_ignores_brackets_that_are_no_mastery(self):
        text = "   | Increase two scores (+2 / +1) \u2022  \n   | Hand Crossbow (Light) \u2022 \n"
        self.assertEqual(sheet.masteries_of(fields(FeaturesTraits4=text)), [])

    def test_weapon_rows_lose_the_mastery_from_their_name(self):
        f = fields(**{"Wpn Name": "Rapier (Vex)", "Wpn1 AtkBonus": "+5", "Wpn1 Damage": "1d8+3 Piercing",
                      "Wpn Notes 1": "Finesse"})
        stats = sheet.stats_of(f)
        self.assertEqual(stats["weapons"][0]["name"], "Rapier")
        self.assertEqual(stats["weapons"][0]["mastery"], "Vex")
        self.assertEqual(stats["weapons"][0]["notes"], "Finesse")
        self.assertEqual(stats["masteries"], [{"weapon": "Rapier", "mastery": "Vex"}])

    def test_a_level_up_writes_new_masteries_that_read_back(self):
        plan = {"from": 3, "to": 4, "levels": [], "className": "Fighter", "rules": "2024", "slots": None, "url": ""}
        block = sheet.feature_block(plan, {"masteries": [{"weapon": "Shotgun", "mastery": "push"},
                                                         {"weapon": "Bad\nName", "mastery": "Nonsense"}]})
        self.assertIn("| Shotgun (Push) \u2022", block)
        self.assertNotIn("Nonsense", block)
        choices = sheet.parse_choices('{"masteries": [{"weapon": "Shotgun", "mastery": "push"}, {"weapon": "X", "mastery": "?"}]}')
        self.assertEqual(choices["masteries"], [{"weapon": "Shotgun", "mastery": "Push"}])
        found = sheet.masteries_of(fields(FeaturesTraits4=block))
        self.assertEqual(found, [{"weapon": "Shotgun", "mastery": "Push"}])


def ddb_fields(**extra):
    """A few D&D Beyond fields: Dexterity 16, Stealth and its marker, a
    Perception passive, a Dexterity save, and the text boxes."""
    f = {}

    def put(name, value, x, y, kind="/Tx"):
        f[name] = sheet.Field(name, value, 0, [x, y, x + 30, y + 8], kind)
    put("DEX", "16", 10, 700)
    put("DEXmod", "+3", 10, 680)
    put("WIS", "12", 10, 600)
    put("WISmod", "+1", 10, 580)
    put("StealthProf", "", 100, 500)
    put("Stealth", "+3", 120, 500)
    put("PerceptionProf", "", 100, 480)
    put("Perception", "+1", 120, 480)
    put("Passive1", "11", 300, 300)
    put("ST Dexterity", "+3", 120, 450)
    put("DexProf", "", 100, 450)
    put("MaxHP", "28", 400, 700)
    put("CurrentHP", "20", 400, 680)
    put("ProficienciesLang", "=== ARMOR === \nLight Armor \n\n=== TOOLS === \nCarpenter's Tools \n\n=== LANGUAGES === \nCommon", 300, 100)
    put("FeaturesTraits1", "* Second Wind \u2022 PHB-2024 91 \n* Tough \u2022 PHB-2024 202", 500, 100)
    put("FeaturesTraits2", "", 500, 50)
    for k, v in extra.items():
        put(k, v, 700, 100)
    return f


class Added(unittest.TestCase):
    ADDED = {"prof": 2, "level": 3, "skills": ["perception"], "expertise": ["stealth"], "saves": ["dex"],
             "profs": [{"type": "tool", "name": "Thieves' Tools"}, {"type": "language", "name": "Dwarvish"},
                       {"type": "language", "name": "common"}, {"type": "weapon", "name": "Firearms"}],
             "feats": [{"name": "Tough", "hpPerLevel": 2}, {"name": "Alert", "hpPerLevel": 0},
                       {"name": "Durable", "hpPerLevel": 1}],
             "traits": [{"name": "Lucky Coin", "text": "Once a day, reroll a 1."}]}

    def test_writes_what_the_app_added(self):
        f = ddb_fields()
        values = {}
        notes = sheet.added_values(f, self.ADDED, values)
        self.assertEqual(notes, [])
        self.assertEqual(values["Stealth"], "+7")          # Dexterity +3, expertise 2 x 2
        self.assertEqual(values["StealthProf"], "E")
        self.assertEqual(values["Perception"], "+3")
        self.assertEqual(values["PerceptionProf"], "P")
        self.assertEqual(values["Passive1"], "13")         # follows Perception
        self.assertEqual(values["ST Dexterity"], "+5")
        profs = values["ProficienciesLang"]
        self.assertIn("=== TOOLS === \nCarpenter's Tools, Thieves' Tools", profs)
        self.assertIn("=== LANGUAGES === \nCommon, Dwarvish", profs)
        self.assertNotIn("common,", profs.lower().replace("common, dwarvish", ""))
        self.assertIn("Weapons: Firearms", profs)
        features = values["FeaturesTraits1"]
        self.assertIn("* Feat: Alert", features)
        self.assertIn("* Feat: Durable", features)
        self.assertEqual(features.count("Tough"), 1)       # already on the sheet
        self.assertIn("* Lucky Coin\nOnce a day", features)
        # Durable is new here: +1 per level for 3 levels. Tough was there.
        self.assertEqual(values["MaxHP"], "31")
        self.assertEqual(values["CurrentHP"], "23")

    def test_writing_twice_changes_nothing(self):
        f = ddb_fields()
        values = {}
        sheet.added_values(f, self.ADDED, values)
        after = {name: sheet.Field(name, values.get(name, field.value), field.page, field.rect, field.kind)
                 for name, field in f.items()}
        again = {}
        sheet.added_values(after, self.ADDED, again)
        self.assertEqual(again, {})

    def test_adds_to_a_wrapped_list(self):
        f = ddb_fields()
        f["ProficienciesLang"] = sheet.Field("ProficienciesLang", "=== TOOLS ===\nCarpenter's Tools, Tinker's\nTools\n\n=== LANGUAGES ===\nCommon",
                                             0, [300, 100, 330, 108], "/Tx")
        values = {}
        sheet.added_values(f, {"prof": 2, "level": 3, "profs": [{"type": "tool", "name": "Smith's Tools"},
                                                                {"type": "language", "name": "Giant"}]}, values)
        self.assertEqual(values["ProficienciesLang"],
                         "=== TOOLS ===\nCarpenter's Tools, Tinker's\nTools, Smith's Tools\n\n=== LANGUAGES ===\nCommon, Giant")

    def test_never_lowers_a_number(self):
        f = ddb_fields()
        f["Stealth"] = sheet.Field("Stealth", "+9", 0, [120, 500, 150, 508], "/Tx")
        values = {}
        sheet.added_values(f, {"prof": 2, "level": 3, "skills": ["stealth"]}, values)
        self.assertNotIn("Stealth", values)
        self.assertEqual(values["StealthProf"], "P")


class StatBlock(unittest.TestCase):
    RAW = {"key": "srd_test-drake", "name": "Test Drake", "armor_class": 17, "hit_points": 52, "hit_dice": "8d10+8",
           "initiative_bonus": 1, "type": {"name": "Dragon"}, "size": {"name": "Large"}, "challenge_rating": 0.5,
           "speed": {"walk": 30, "fly": 60, "unit": "feet"}, "speed_all": {"walk": 30, "climb": 15, "fly": 60},
           "ability_scores": {"strength": 18, "dexterity": 12, "constitution": 13, "intelligence": 6,
                              "wisdom": 10, "charisma": 8},
           "saving_throws": {"dexterity": 3}, "skill_bonuses": {"perception": 4, "<b>": 9},
           "darkvision_range": 60, "passive_perception": 14,
           "resistances_and_immunities": {"damage_immunities_display": "fire"},
           "traits": [{"name": "Hot Blood", "desc": "<script>x</script> Burns."}],
           "actions": [
               {"name": "Bite", "action_type": "ACTION", "order_in_statblock": 1,
                "desc": "Melee Attack Roll: +6, reach 5 ft. 9 (1d10 + 4) Piercing damage.", "attacks": []},
               {"name": "Multiattack", "action_type": "ACTION", "order_in_statblock": 0, "desc": "Two bites."},
               {"name": "Tail Swipe", "action_type": "LEGENDARY_ACTION", "order_in_statblock": 0, "legendary_action_cost": 2,
                "desc": "Each creature within 10 ft. must succeed on a DC 14 Dexterity saving throw or take 7 (2d6) bludgeoning damage."},
               {"name": "Fire Breath", "action_type": "ACTION", "order_in_statblock": 2,
                "usage_limits": {"type": "RECHARGE_ON_ROLL", "param": 5},
                "desc": "DC 12 Dexterity saving throw: 21 (6d6) Fire damage, or half as much on a success."}]}

    def test_reads_what_the_table_needs(self):
        b = sheet.parse_statblock(self.RAW)
        self.assertEqual((b["ac"], b["hp"], b["cr"], b["size"]), (17, 52, "1/2", "Large"))
        self.assertEqual(b["speed"], "30 ft., fly 60 ft.")      # not the derived climb
        self.assertEqual(b["saves"]["dex"], 3)                  # proficient
        self.assertEqual(b["saves"]["str"], 4)                  # the modifier otherwise
        self.assertEqual(b["skills"], {"perception": 4})
        self.assertEqual(b["senses"], "Darkvision 60 ft.")
        self.assertEqual(b["immune"], "fire")
        self.assertEqual([a["name"] for a in b["actions"]], ["Multiattack", "Bite", "Fire Breath", "Tail Swipe"])
        bite, breath, tail = b["actions"][1], b["actions"][2], b["actions"][3]
        self.assertEqual((bite["hit"], bite["damage"], bite["damageType"]), (6, "1d10+4", "piercing"))
        self.assertEqual((breath["save"], breath["usage"], breath["damage"]), ({"dc": 12, "ability": "dex"}, "Recharge 5\u20136", "6d6"))
        self.assertNotIn("hit", breath)
        self.assertEqual((tail["kind"], tail["usage"]), ("legendary", "Costs 2 Actions"))
        self.assertEqual(b["traits"][0]["text"], "<script>x</script> Burns.")   # shown as plain text

    def test_refuses_what_is_no_creature(self):
        self.assertIsNone(sheet.parse_statblock({"key": "../x", "name": "X", "armor_class": 10, "hit_points": 5}))
        self.assertEqual(sheet.creature("../../etc"), (None, "not-found"))


class Loading(unittest.TestCase):
    def test_giff_ignore_loading_but_not_reload(self):
        text = ("* Firearms Mastery \u2022 SAiS 12\nYou have proficiency with all firearms and ignore the loading "
                "property for firearms. In addition, attacking at long range...")
        self.assertTrue(sheet.ignores_loading(fields(FeaturesTraits3=text)))
        self.assertTrue(sheet.ignores_loading(fields(FeaturesTraits3="You ignore the loading property of any firearm.")))
        self.assertFalse(sheet.ignores_loading(fields(FeaturesTraits3="Reload (15 shots). Loading.")))
        self.assertFalse(sheet.ignores_loading(fields(**{"Wpn Notes 1": "ignore the loading property for firearms"})))


class Carrying(unittest.TestCase):
    def test_hippo_build_counts_as_larger(self):
        text = "* Hippo Build \u2022 SAiS\nYou have Advantage on Strength checks and count as one size larger when determining your carrying capacity."
        self.assertTrue(sheet.carries_larger(fields(FeaturesTraits3=text)))
        self.assertTrue(sheet.carries_larger(fields(FeaturesTraits1="* Powerful Build")))
        self.assertFalse(sheet.carries_larger(fields(FeaturesTraits1="* Second Wind", Backstory="Hippo Build")))


class FreshSheet(unittest.TestCase):
    def test_text_carried_from_beyond(self):
        source = sheet_fields("PersonalityTraits ", "AGE", "FeaturesTraits1", "FeaturesTraits2", "SpellName0",
                              "SpellName1", "SpellName2", "SpellName3")
        source["PersonalityTraits "].value = "Loud"
        source["AGE"].value = "44"
        source["FeaturesTraits1"].value = "Second Wind"
        source["FeaturesTraits2"].value = "Action Surge"
        # PDF pages count up from the bottom: the first box is the higher one.
        source["FeaturesTraits1"].rect = [0, 700, 120, 710]
        source["SpellName0"].value = "=== CANTRIPS ==="
        source["SpellName1"].value = "Fire Bolt"
        source["SpellName2"].value = "=== 1st LEVEL ==="
        source["SpellName3"].value = "Shield"
        blank = sheet_fields("PersonalityTraits", "Age", "Features and Traits")
        values = {}
        spells = sheet.carried_values(source, blank, {}, values)
        self.assertEqual(values["PersonalityTraits"], "Loud")
        self.assertEqual(values["Age"], "44")
        self.assertEqual(values["Features and Traits"], "Second Wind\n\nAction Surge")
        self.assertEqual([(s["name"], s["level"]) for s in spells], [("Fire Bolt", 0), ("Shield", 1)])

    def test_scores_and_ticks(self):
        f = sheet_fields("STR", "STRmod", "ST Strength", "Athletics", "ProfBonus")
        f["ST Strength"].rect = [40, 200, 60, 210]
        f["Box"] = sheet.Field("Check Box 11", "", 0, [30, 200, 36, 209], "/Btn")
        f = {v.name: v for v in f.values()}
        values = {}
        sheet.character_values(f, {"prof": 2, "abilities": {"str": {"score": 16, "mod": 3}},
                                   "saves": {"str": {"value": 5, "prof": 1}},
                                   "skills": {"athletics": {"value": 5, "prof": 1}}}, values)
        self.assertEqual((values["STR"], values["STRmod"], values["ProfBonus"]), ("16", "+3", "+2"))
        self.assertEqual(values["ST Strength"], "+5")
        self.assertEqual(values["Check Box 11"], "/Yes")
        self.assertEqual(values["Athletics"], "+5")


class Fandom(unittest.TestCase):
    def test_species(self):
        species = sheet.parse_species(sheet.fandom_page(fandom_reply("Giff (Race)", FANDOM_SPECIES)))
        self.assertEqual(species["name"], "Giff")
        self.assertEqual(species["traits"], ["Firearms Mastery", "Hippo Build"])
        self.assertTrue(species["flexible"])
        self.assertNotIn("bonus", species)  # the Hill Giff's +1 Wisdom is another version
        self.assertNotIn("hpPerLevel", species)
        self.assertEqual(species["speed"], 30)
        self.assertEqual(species["speeds"], ["swimming 30"])
        self.assertEqual(species["weapons"], ["firearms"])
        self.assertTrue(species["carryLarger"])
        self.assertEqual(species["url"], "https://dnd-5e.fandom.com/wiki/Giff_(Race)")

    def test_background(self):
        bg = sheet.parse_background(sheet.fandom_page(fandom_reply("Sage (Background)", FANDOM_BACKGROUND)))
        self.assertEqual(bg["name"], "Sage")
        self.assertEqual(bg["skills"], ["arcana", "history"])
        self.assertEqual(bg["kitGold"], 10)
        self.assertEqual(bg["kit"][:3], ["Black ink", "Quill", "Small knife"])
        self.assertTrue(bg["kit"][3].endswith("…") and len(bg["kit"][3]) <= 61)
        self.assertEqual(bg["kit"][-1], "Common clothes")
        self.assertEqual(bg["languages"], "Two of your choice")

    def test_subclasses(self):
        data = sheet.parse_class_page(fandom_reply("Fighter", FANDOM_CLASS))
        self.assertEqual([s["name"] for s in data["subclasses"]], ["Champion", "Rune Knight"])
        self.assertEqual(data["subclasses"][0]["features"],
                         [{"level": 3, "name": "Improved Critical"}, {"level": 18, "name": "Survivor"}])

    def test_magic_items(self):
        self.assertEqual(sheet.magic_effect("you gain a +1 bonus to AC and saving throws while you wear it."),
                         {"ac": 1, "saves": 1})
        self.assertEqual(sheet.magic_effect("Your Constitution score is 19 while you wear this amulet."),
                         {"score": {"con": 19}})
        self.assertEqual(sheet.magic_effect("you gain a +2 bonus to spell attack rolls and to the saving throw DCs of your warlock spells"),
                         {"spellAttack": 2, "spellDc": 2})
        self.assertEqual(sheet.magic_effect("It glows."), {})
        item = sheet.parse_magic_item(fandom_reply("Cloak of Protection",
                                                   "''Wondrous item, uncommon (requires attunement)''\n\nYou gain a +1 bonus to AC and saving throws.",
                                                   ["Magic_Items", "Uncommon", "Attunement"]))
        self.assertTrue(item["attunement"])
        self.assertEqual(item["rarity"], "Uncommon")
        self.assertEqual(item["effect"], {"ac": 1, "saves": 1})

    def test_links(self):
        self.assertEqual(sheet.source_url("https://dnd-5e.fandom.com/wiki/Fighter#Rune_Knight"),
                         "https://dnd-5e.fandom.com/wiki/Fighter#Rune_Knight")
        self.assertIsNone(sheet.source_url("https://dnd-5e.fandom.com/wiki/../../etc"))
        self.assertIsNone(sheet.source_url("https://evil.example/wiki/Fighter"))
        self.assertIn("page=Giff+%28Race%29", sheet.fandom_api(action="parse", page="Giff (Race)"))


def fillable_pdf(path, names):
    """A one-page PDF with an empty text field for each name."""
    from pypdf import PdfWriter
    from pypdf.generic import ArrayObject, DictionaryObject, FloatObject, NameObject, TextStringObject

    writer = PdfWriter()
    page = writer.add_blank_page(612, 792)
    refs = ArrayObject()
    for i, name in enumerate(names):
        top = 720 - 30 * i
        field = DictionaryObject({
            NameObject("/Type"): NameObject("/Annot"),
            NameObject("/Subtype"): NameObject("/Widget"),
            NameObject("/FT"): NameObject("/Tx"),
            NameObject("/T"): TextStringObject(name),
            NameObject("/V"): TextStringObject(""),
            NameObject("/Rect"): ArrayObject([FloatObject(50), FloatObject(top - 20), FloatObject(250), FloatObject(top)]),
        })
        refs.append(writer._add_object(field))
    page[NameObject("/Annots")] = refs
    helvetica = DictionaryObject({NameObject("/Type"): NameObject("/Font"), NameObject("/Subtype"): NameObject("/Type1"),
                                  NameObject("/BaseFont"): NameObject("/Helvetica")})
    writer._root_object[NameObject("/AcroForm")] = DictionaryObject({
        NameObject("/Fields"): ArrayObject(refs),
        NameObject("/DA"): TextStringObject("/Helv 0 Tf 0 g"),
        NameObject("/DR"): DictionaryObject({NameObject("/Font"): DictionaryObject({NameObject("/Helv"): helvetica})}),
    })
    with open(path, "wb") as handle:
        writer.write(handle)


class Saving(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.dir.name, "Wren.pdf")
        fillable_pdf(self.path, ["CharacterName", "ClassLevel", "XP", "HPCurrent", "HPTemp"])
        with open(self.path, "rb") as handle:
            self.original = handle.read()

    def tearDown(self):
        self.dir.cleanup()

    def write(self):
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            sheet.cmd_write(self.path, 900, 3, "Wizard", hp_current=17, hp_temp=4)
        return json.loads(printed.getvalue().strip().splitlines()[-1])

    def leftovers(self):
        return [name for name in os.listdir(self.dir.name) if name.startswith(".charkeep-")]

    def test_writes_and_keeps_the_original_as_backup(self):
        reply = self.write()
        self.assertTrue(reply["ok"], reply)
        self.assertEqual(reply["written"]["HPCurrent"], "17")
        with open(self.path + ".bak", "rb") as handle:
            self.assertEqual(handle.read(), self.original)
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            sheet.cmd_stats(self.path)
        stats = json.loads(printed.getvalue())["stats"]
        self.assertEqual((stats["currentHp"], stats["tempHp"]), (17, 4))
        self.assertEqual(self.leftovers(), [])

    def test_backup_never_follows_a_symlink(self):
        victim = os.path.join(self.dir.name, "elsewhere.txt")
        with open(victim, "w") as handle:
            handle.write("keep me")
        try:
            os.symlink(victim, self.path + ".bak")
        except OSError:
            # Windows allows symlinks only in Developer Mode or as an admin.
            self.skipTest("no symlinks here")
        self.assertTrue(self.write()["ok"])
        with open(victim) as handle:
            self.assertEqual(handle.read(), "keep me")
        self.assertFalse(os.path.islink(self.path + ".bak"))
        with open(self.path + ".bak", "rb") as handle:
            self.assertEqual(handle.read(), self.original)

    def test_a_sheet_changed_meanwhile_is_left_alone(self):
        # Another program saves the sheet while this one is writing.
        theirs = self.original + b"\n% saved by another program\n"
        real = sheet.write_new

        def meanwhile(directory, data, mode):
            with open(self.path, "wb") as handle:
                handle.write(theirs)
            return real(directory, data, mode)

        sheet.write_new = meanwhile
        try:
            reply = self.write()
        finally:
            sheet.write_new = real
        self.assertEqual(reply["error"], "changed")
        with open(self.path, "rb") as handle:
            self.assertEqual(handle.read(), theirs)
        self.assertFalse(os.path.exists(self.path + ".bak"))
        self.assertEqual(self.leftovers(), [])



SPELL_PAGE = """<div id="page-content"><p>Source: Player's Handbook</p>
<p><em>Level 3 Evocation (Sorcerer, Wizard)</em></p>
<p><strong>Casting Time:</strong> Action<br />
<strong>Range:</strong> 150 feet<br />
<strong>Components:</strong> V, S, M (a ball of bat guano)<br />
<strong>Duration:</strong> Instantaneous</p>
<p>A bright streak flashes from you &amp; blossoms.</p>
<table class="wiki-content-table"><tr><th>d10</th><th>Behavior</th></tr><tr><td>1</td><td>Moves.</td></tr></table>
<p><strong>Spell Lists.</strong> Sorcerer, Wizard</p>
</div><script>ads()</script>"""


def ddb_spell_fields():
    """D&D Beyond's spell page: headings in fields of their own, level with
    the first spell under them, and the slots beside each."""
    F = sheet.Field
    rows = [("spellHeader0", "=== CANTRIPS ===", 629), ("spellSlotHeader0", "(At Will)", 629),
            ("spellName0", "Sacred Flame", 628), ("spellPrepared0", "O", 628),
            ("spellHeader1", "=== 1st LEVEL ===", 581), ("spellSlotHeader1", "4 Slots OOOO", 581),
            ("spellName1", "Faerie Fire", 570), ("spellPrepared1", "P", 570),
            ("spellSource1", "Cleric (Always Prepared)", 570), ("spellSaveHit1", "DEX 14", 570),
            ("spellName2", "Bless", 558), ("spellPrepared2", "O", 558), ("spellNotes2", "1/LR, D: 1m, V/S/M", 558),
            ("spellCastingTime2", "1A", 558), ("spellSaveHit2", "--", 558),
            ("spellHeader2", "=== 2nd LEVEL ===", 346), ("spellSlotHeader2", "2 Slots OO", 346),
            ("spellName3", "Aid", 335), ("spellName4", "", 323),
            ("spellCastingClass0", "Cleric", 700), ("spellCastingAbility0", "WIS", 700),
            ("spellSaveDC0", "14", 700), ("spellAtkBonus0", "+6", 700)]
    fields = {}
    for name, value, y in rows:
        x = 149 if "SlotHeader" in name else 300 if name.startswith(("spellCasting", "spellSave", "spellAtk")) else 42
        if name.startswith(("spellPrepared", "spellSource", "spellNotes", "spellCastingTime", "spellSaveHit")):
            x = 200
        fields[name] = F(name, value, 4, [x, y, x + 100, y + 10], "/Tx")
    # The list goes on in the next column, under no heading of its own.
    fields["spellName5"] = F("spellName5", "Hold Person", 4, [320, 620, 420, 630], "/Tx")
    return fields


class Spellbook(unittest.TestCase):
    def test_d_and_d_beyond_spells_by_level(self):
        book = sheet.sheet_spells(ddb_spell_fields())
        self.assertEqual([(s["name"], s["level"]) for s in book["spells"]],
                         [("Sacred Flame", 0), ("Faerie Fire", 1), ("Bless", 1), ("Aid", 2), ("Hold Person", 2)])
        bless = book["spells"][2]
        self.assertEqual((bless["prepared"], bless["notes"], bless["time"], bless["saveHit"]), ("O", "1/LR, D: 1m, V/S/M", "1A", ""))
        self.assertEqual(book["spells"][1]["class"], "Cleric (Always Prepared)")
        self.assertEqual(book["slots"], [4, 2, 0, 0, 0, 0, 0, 0, 0])
        self.assertEqual(book["casting"], [{"class": "Cleric", "ability": "WIS", "dc": "14", "attack": "+6"}])

    def test_older_exports_head_the_rows_themselves(self):
        f = fields(SpellName0="=== CANTRIPS ===", SpellName1="Light", SpellName2="=== 1st LEVEL ===",
                   SpellName3="Shield", Prepared3="P", Source3="PHB 275")
        book = sheet.sheet_spells(f)
        self.assertEqual([(s["name"], s["level"], s["prepared"], s["source"]) for s in book["spells"]],
                         [("Light", 0, "", ""), ("Shield", 1, "P", "PHB 275")])
        self.assertIsNone(book["slots"])
        self.assertEqual(sheet.sheet_spells(fields(Name="Hollis"))["spells"], [])

    def test_a_spells_page(self):
        spell = sheet.parse_spell(SPELL_PAGE)
        self.assertEqual((spell["source"], spell["kind"], spell["time"], spell["range"], spell["duration"]),
                         ("Player's Handbook", "Level 3 Evocation (Sorcerer, Wizard)", "Action", "150 feet", "Instantaneous"))
        self.assertEqual(spell["components"], "V, S, M (a ball of bat guano)")
        self.assertEqual(spell["text"], "A bright streak flashes from you & blossoms.\n\nd10 | Behavior\n\n1 | Moves.")
        self.assertIsNone(sheet.parse_spell("<html>no content</html>"))

    def test_page_names(self):
        self.assertEqual(sheet.spell_slugs("Tasha's Hideous Laughter"),
                         ["tashas-hideous-laughter", "tasha-s-hideous-laughter"])
        self.assertEqual(sheet.spell_slugs("Detect Magic [R]"), ["detect-magic"])
        self.assertEqual(sheet.spell_slugs("Blindness/Deafness"), ["blindness-deafness"])
        self.assertEqual(sheet.spell_slugs(""), [])


class Traits(unittest.TestCase):
    # In D&D Beyond's layout, made up.
    TEXT = """=== ROGUE FEATURES ===

* Sneaky Step • PHB 10
You can move quietly.

Twice as quietly at night.

   | 2 / Long Rest • 1 Bonus Action

* Rogue Subclass • PHB 11
| Night Walker (XY)

* Tricks • XY
   | Vanish •
When you are seen, you can expend a use.
      | Special

=== FEATS ===

* Lucky Start • PHB 200
You reroll one die.
"""

    def test_sections_features_and_choices(self):
        found = sheet.parse_traits(self.TEXT)
        self.assertEqual([s["title"] for s in found], ["Rogue Features", "Night Walker (XY)", "Feats"])
        step = found[0]["features"][0]
        self.assertEqual((step["name"], step["source"]), ("Sneaky Step", "PHB 10"))
        self.assertEqual(step["text"], "You can move quietly.\n\nTwice as quietly at night.")
        self.assertEqual(step["uses"], ["2 / Long Rest · 1 Bonus Action"])
        tricks = found[1]["features"][0]
        self.assertEqual(tricks["options"], [{"name": "Vanish", "uses": ["Special"],
                                              "text": "When you are seen, you can expend a use."}])
        self.assertEqual(found[2]["features"][0]["text"], "You reroll one die.")

    def test_the_official_sheets_box_comes_back_as_it_is(self):
        found = sheet.parse_traits("Darkvision: 60 ft.\nRelentless <b>Endurance</b>")
        self.assertEqual(len(found), 1)
        self.assertEqual(found[0]["features"][0]["text"], "Darkvision: 60 ft. Relentless <b>Endurance</b>")

    def test_fields_in_their_order(self):
        fields = {"FeaturesTraits2": "* B", "FeaturesTraits10": "* C", "FeaturesTraits1": "* A", "Other": "* X"}
        self.assertEqual(sheet.trait_text(fields), "* A\n* B\n* C")

if __name__ == "__main__":
    unittest.main()


WIKIDOT_INDEX = """<ul><li class="tabview-tab-selected"><a href="javascript:;"><em>Common</em></a></li>
<li><a href="javascript:;"><em>Rare</em></a></li></ul>
<div id="wiki-tab-0-0"><a href="/magic-item:bag-of-holding">Bag of Holding</a>
<a href="/magic-item:sources">Magic Items by Source</a></div>
<div id="wiki-tab-0-1"><a href="/magic-item:flame-tongue">Flame Tongue</a>
<a href="/magic-item:bag-of-holding">Bag of Holding</a></div>"""

WIKIDOT_SPECIES = """<div class="page-title page-header"><span>Aasimar</span></div>
<div id="page-content"><p>Source: Player's Handbook</p>
<p><strong>Creature Type:</strong> Humanoid<br /><strong>Size:</strong> Medium or Small<br />
<strong>Speed:</strong> 30 feet</p><p>As an Aasimar, you have these special traits.</p>
<p><strong>Darkvision.</strong> You have Darkvision with a range of 60 feet.</p>
<p><strong>Giant Ancestry.</strong> Choose one of the following:</p><ul><li><strong>Cloud.</strong> Teleport.</li></ul>
<p><strong>Dwarven Toughness.</strong> Your Hit Point maximum increases by 1, and it increases by 1 again whenever you gain a level.</p>
<p><strong>Keen Senses.</strong> You have proficiency in the Perception skill.</p>
<p>Here are the transformation options:<br /><strong>Heavenly Wings.</strong> Wings.</p>
<p><strong>Inner Radiance.</strong> Light.</p>
<script>ads()</script></div><div class="page-tags"></div>"""

WIKIDOT_BACKGROUND = """<div class="page-title page-header"><span>Farmer</span></div>
<div id="page-content"><p>Source: Player's Handbook</p>
<p><strong>Ability Scores:</strong> Strength, Constitution, Wisdom<br />
<strong>Feat:</strong> <a href="/feat:tough">Tough</a><br />
<strong>Skill Proficiencies:</strong> Animal Handling and Nature<br />
<strong>Tool Proficiency:</strong> Carpenter's Tools<br />
<strong>Equipment:</strong> Choose A or B: (A) Sickle, Healer's Kit, Iron Pot, 30 GP; or (B) 50 GP</p>
</div><div class="page-tags"></div>"""

WIKIDOT_ITEM = """<div class="page-title page-header"><span>Cloak of Protection</span></div>
<div id="page-content"><p>Source: Dungeon Master's Guide</p>
<p><em>Wondrous Item, Uncommon (Requires Attunement)</em></p>
<p>You gain a +1 bonus to Armor Class and saving throws while you wear this cloak.</p>
</div><div class="page-tags"></div>"""


class Catalogs(unittest.TestCase):
    def test_wikidot_index(self):
        found = sheet.parse_wikidot_index(WIKIDOT_INDEX, "items")
        self.assertEqual([(e["name"], e["ref"], e["group"]) for e in found],
                         [("Bag of Holding", "bag-of-holding", "Common"), ("Flame Tongue", "flame-tongue", "Rare")])
        self.assertEqual(found[1]["rarity"], "Rare")

    def test_wikidot_species(self):
        s = sheet.parse_wikidot_species(WIKIDOT_SPECIES, "aasimar")
        # The transformation options aren't traits of their own; a trait's
        # own list doesn't end the traits.
        self.assertEqual(s["traits"], ["Darkvision", "Giant Ancestry", "Dwarven Toughness", "Keen Senses"])
        self.assertEqual((s["name"], s["size"], s["speed"], s["skills"]), ("Aasimar", "Medium", 30, ["perception"]))
        self.assertEqual(s["hpPerLevel"], 1)
        self.assertTrue(s["flexible"])
        self.assertEqual(s["source"], "Player's Handbook")

    def test_wikidot_background(self):
        b = sheet.parse_wikidot_background(WIKIDOT_BACKGROUND, "farmer")
        self.assertEqual(b["abilities"], ["str", "con", "wis"])
        self.assertEqual(b["feat"], "Tough")
        self.assertEqual(b["skills"], ["animalHandling", "nature"])
        self.assertEqual(b["tool"], "Carpenter's Tools")
        self.assertEqual((b["kit"], b["kitGold"]), (["Sickle", "Healer's Kit", "Iron Pot"], 30))

    def test_wikidot_item(self):
        i = sheet.parse_wikidot_item(WIKIDOT_ITEM, "cloak-of-protection")
        self.assertEqual((i["rarity"], i["attunement"], i["effect"]), ("Uncommon", True, {"ac": 1, "saves": 1}))

    def test_open5e(self):
        doc = {"display_name": "Tome of Heroes", "gamesystem": {"key": "5e-2014"}}
        s = sheet.parse_open5e("species", {"name": "Mushroomfolk", "document": doc, "traits": [
            {"name": "Ability Score Increase", "desc": "Your Wisdom score increases by 2."},
            {"name": "Size", "desc": "Your size is Small."},
            {"name": "Speed", "desc": "Your base walking speed is 25 feet."},
            {"name": "Clan Athlete", "desc": "You have proficiency in the Athletics skill."}]})
        self.assertEqual((s["bonus"], s["size"], s["speed"], s["skills"], s["traits"]),
                         ({"wis": 2}, "Small", 25, ["athletics"], ["Clan Athlete"]))
        self.assertEqual(s["source"], "Tome of Heroes")
        b = sheet.parse_open5e("background", {"name": "Acolyte", "document": doc, "benefits": [
            {"name": "Ability Scores", "desc": "Intelligence, Wisdom, Charisma"},
            {"name": "Feat", "desc": "Magic Initiate (Cleric)"},
            {"name": "Skill Proficiencies", "desc": "Insight and Religion"},
            {"name": "Equipment", "desc": "*Choose A or B:* (A) Book, Robe, 8 GP; or (B) 50 GP"}]})
        self.assertEqual((b["abilities"], b["feat"], b["skills"], b["kit"], b["kitGold"]),
                         (["int", "wis", "cha"], "Magic Initiate (Cleric)", ["insight", "religion"], ["Book", "Robe"], 8))
        i = sheet.parse_open5e("items", {"name": "Ring of Protection", "requires_attunement": True,
                                         "rarity": {"name": "Rare"}, "category": {"name": "Ring"},
                                         "desc": "You gain a +1 bonus to AC and saving throws while wearing this ring."})
        self.assertEqual((i["rarity"], i["attunement"], i["effect"]), ("Rare", True, {"ac": 1, "saves": 1}))

    def test_refs_are_checked(self):
        # A ref goes into a fixed site's address: nothing else gets through.
        for source, ref in (("wikidot", "../admin"), ("wikidot", "a b"), ("open5e", "x/../y"),
                            ("fandom", "a|b"), ("elsewhere", "x")):
            self.assertEqual(sheet.entry("species", source, ref), (None, "no-such-page"))


class PublishNew(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.tmp, self.path = os.path.join(self.dir.name, "staged.pdf"), os.path.join(self.dir.name, "sheet.pdf")
        with open(self.tmp, "wb") as f:
            f.write(b"%PDF-1.7 whole")

    def tearDown(self):
        self.dir.cleanup()

    def read(self, path):
        with open(path, "rb") as f:
            return f.read()

    def test_rename_never_replaces(self):
        # No hard links (FAT): the staged file is renamed into place.
        with mock.patch.object(sheet.os, "link", side_effect=OSError("no links")):
            sheet.publish_new(self.tmp, self.path)
        self.assertEqual(self.read(self.path), b"%PDF-1.7 whole")
        self.assertFalse(os.path.exists(self.tmp))
        # A file already there is refused, and left as it was.
        with open(self.tmp, "wb") as f:
            f.write(b"%PDF-1.7 second")
        with mock.patch.object(sheet.os, "link", side_effect=OSError("no links")):
            with self.assertRaises(FileExistsError):
                sheet.publish_new(self.tmp, self.path)
        self.assertEqual(self.read(self.path), b"%PDF-1.7 whole")
        self.assertTrue(os.path.exists(self.tmp))

    def copy_only(self, copy=None):
        stack = contextlib.ExitStack()
        stack.enter_context(mock.patch.object(sheet.os, "link", side_effect=OSError("no links")))
        stack.enter_context(mock.patch.object(sheet, "rename_no_replace", return_value=False))
        if copy:
            stack.enter_context(mock.patch.object(sheet.shutil, "copyfileobj", side_effect=copy))
        return stack

    def test_failed_copy_leaves_nothing(self):
        def broken_copy(source, target):
            target.write(b"%PDF-1.7 ha")
            raise OSError("disk full")
        with self.copy_only(broken_copy):
            with self.assertRaises(OSError):
                sheet.publish_new(self.tmp, self.path)
        self.assertFalse(os.path.exists(self.path))
        self.assertTrue(os.path.exists(self.tmp))
        # The retry goes through.
        with self.copy_only():
            sheet.publish_new(self.tmp, self.path)
        self.assertEqual(self.read(self.path), b"%PDF-1.7 whole")
        # A file already there is refused, and left as it was.
        with self.copy_only():
            with self.assertRaises(FileExistsError):
                sheet.publish_new(self.tmp, self.path)
        self.assertEqual(self.read(self.path), b"%PDF-1.7 whole")

    def test_failed_copy_keeps_a_replacement(self):
        # Another program replaces the half-written file before the copy
        # fails: the cleanup sees it isn't its own, and leaves it.
        def replaced_meanwhile(source, target):
            target.write(b"%PDF-1.7 ha")
            fd, other = tempfile.mkstemp(dir=self.dir.name)
            with os.fdopen(fd, "wb") as f:
                f.write(b"someone else's")
            os.replace(other, self.path)
            raise OSError("disk full")
        with self.copy_only(replaced_meanwhile):
            with self.assertRaises(OSError):
                sheet.publish_new(self.tmp, self.path)
        self.assertEqual(self.read(self.path), b"someone else's")


class ReplaceRevision(unittest.TestCase):
    """Saving over a sheet: only the revision that was read is replaced, and
    no revision of the user's is ever lost, whatever fails. Each test runs
    with the atomic swap (Linux) and without it (FAT, Windows)."""

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.dir.name, "sheet.pdf")
        self.write(self.path, b"read")

    def tearDown(self):
        self.dir.cleanup()

    def write(self, path, data):
        with open(path, "wb") as f:
            f.write(data)

    def read(self, path):
        with open(path, "rb") as f:
            return f.read()

    def files(self):
        return sorted(os.listdir(self.dir.name))

    def contents(self):
        """Every file's content, hidden ones too."""
        return sorted(self.read(os.path.join(self.dir.name, f)) for f in self.files())

    def kept(self):
        return [f for f in self.files() if ".kept-" in f]

    def both(self):
        """The swap, and the drive without it."""
        real = sheet.exchange
        yield "swap", real
        yield "no swap", lambda a, b: False

    def run_save(self, swap, data=b"new"):
        with mock.patch.object(sheet, "exchange", side_effect=swap):
            sheet.replace_revision(self.path, b"read", data, 0o644)

    def test_saves_and_backs_up_the_revision_replaced(self):
        for name, swap in self.both():
            with self.subTest(name):
                self.write(self.path, b"read")
                self.run_save(swap)
                self.assertEqual(self.read(self.path), b"new")
                self.assertEqual(self.read(self.path + ".bak"), b"read")
                self.assertEqual(self.files(), ["sheet.pdf", "sheet.pdf.bak"])

    def test_a_save_before_the_check_wins(self):
        for name, swap in self.both():
            with self.subTest(name):
                self.write(self.path, b"theirs")
                with self.assertRaises(sheet.SheetChanged):
                    self.run_save(swap)
                self.assertEqual(self.read(self.path), b"theirs")
                self.assertEqual(self.files(), ["sheet.pdf"])

    def test_a_save_just_after_the_check_wins(self):
        for name, swap in self.both():
            with self.subTest(name):
                self.write(self.path, b"read")
                real = sheet.still_the_same
                calls = []

                def check(path, data):
                    same = real(path, data)
                    if not calls:
                        self.write(self.path, b"theirs")  # the app saves right after
                    calls.append(path)
                    return same
                with mock.patch.object(sheet, "still_the_same", side_effect=check):
                    with self.assertRaises(sheet.SheetChanged):
                        self.run_save(swap)
                self.assertEqual(self.read(self.path), b"theirs")
                self.assertEqual(self.files(), ["sheet.pdf"])

    def test_publishing_fails_and_the_original_stays(self):
        # The reviewer's case: publishing the new sheet fails for a reason
        # other than a file being in the way.
        def broken_swap(a, b):
            raise OSError(errno.EIO, "I/O error")

        def broken_publish(tmp, path):
            raise OSError(errno.ENOSPC, "No space left on device")
        for name, swap in (("swap", broken_swap), ("no swap", lambda a, b: False)):
            with self.subTest(name):
                self.write(self.path, b"read")
                with mock.patch.object(sheet, "publish_new", side_effect=broken_publish):
                    with self.assertRaises(OSError):
                        self.run_save(swap)
                self.assertEqual(self.read(self.path), b"read")
                self.assertEqual(self.files(), ["sheet.pdf"])

    def test_an_original_that_cant_go_back_is_kept(self):
        # Without the swap, publishing fails and so does putting the sheet
        # back under its name: it's kept under one of its own.
        def broken_publish(tmp, path):
            raise OSError(errno.EIO, "I/O error")
        with mock.patch.object(sheet, "publish_new", side_effect=broken_publish), \
             mock.patch.object(sheet, "rename_no_replace", side_effect=OSError(errno.EIO, "I/O error")), \
             mock.patch.object(sheet.sys, "stderr"):
            with self.assertRaises(OSError):
                self.run_save(lambda a, b: False)
        self.assertIn(b"read", self.contents())

    def test_a_new_file_while_the_path_is_empty_stays(self):
        real = sheet.publish_new

        def publish(tmp, path):
            self.write(path, b"theirs")
            return real(tmp, path)
        with mock.patch.object(sheet, "publish_new", side_effect=publish):
            with self.assertRaises(sheet.SheetChanged):
                self.run_save(lambda a, b: False)
        self.assertEqual(self.read(self.path), b"theirs")
        self.assertEqual(self.read(self.path + ".bak"), b"read")
        self.assertEqual(self.files(), ["sheet.pdf", "sheet.pdf.bak"])

    def test_a_revision_that_cant_go_back_is_kept(self):
        for name, swap in self.both():
            with self.subTest(name):
                for f in self.files():
                    os.unlink(os.path.join(self.dir.name, f))
                self.write(self.path, b"read")
                real_check, real_publish, real_swap = sheet.still_the_same, sheet.publish_new, swap
                calls = []

                def check(path, data):
                    same = real_check(path, data)
                    if not calls:
                        self.write(self.path, b"theirs")  # saved after the check
                    calls.append(path)
                    return same
                swaps = []

                def swapping(a, b):
                    if swaps:
                        self.write(self.path, b"third")  # and again, during the swap back
                    swaps.append(a)
                    return real_swap(a, b)

                def publish(tmp, path):
                    if path == self.path:
                        self.write(path, b"third")  # and again, meanwhile
                    return real_publish(tmp, path)
                real_rename = sheet.rename_no_replace

                def rename(src, dst):
                    if dst == self.path and not os.path.lexists(dst):
                        self.write(dst, b"third")  # and again, before it goes back
                    return real_rename(src, dst)
                with mock.patch.object(sheet, "still_the_same", side_effect=check), \
                     mock.patch.object(sheet, "publish_new", side_effect=publish), \
                     mock.patch.object(sheet, "rename_no_replace", side_effect=rename), \
                     mock.patch.object(sheet, "exchange", side_effect=swapping):
                    with self.assertRaises(sheet.SheetChanged):
                        sheet.replace_revision(self.path, b"read", b"new", 0o644)
                # Both of the other program's saves survive; nothing of ours is left.
                self.assertEqual(len(self.kept()), 1)
                self.assertEqual(sorted(self.contents()), [b"theirs", b"third"])

    def test_a_backup_that_cant_be_written_is_kept(self):
        for name, swap in self.both():
            with self.subTest(name):
                for f in self.files():
                    os.unlink(os.path.join(self.dir.name, f))
                self.write(self.path, b"read")
                real = os.replace

                def replace(src, dst):
                    if str(dst).endswith(".bak"):
                        raise OSError(errno.EIO, "I/O error")
                    return real(src, dst)
                with mock.patch.object(sheet.os, "replace", side_effect=replace):
                    self.run_save(swap)
                self.assertEqual(self.read(self.path), b"new")
                self.assertEqual(len(self.kept()), 1)
                self.assertEqual(self.read(os.path.join(self.dir.name, self.kept()[0])), b"read")
                self.assertEqual(len(self.files()), 2)


SPLIT_TABLE = """
<table class="wiki-content-table"><tr><th>Level</th><th>Proficiency Bonus</th><th>Class Features</th></tr>
%s</table>
<table class="wiki-content-table"><tr><th>Level</th><th>Channel Divinity</th><th>1st</th><th>2nd</th></tr>
%s</table>
""" % ("".join("<tr><td>%d</td><td>+%d</td><td>Feature %d</td></tr>" % (n, 2 + (n - 1) // 4, n) for n in range(1, 21)),
       "".join("<tr><td>%d</td><td>%d</td><td>%d</td><td>%s</td></tr>" % (n, 1 if n < 11 else 2, min(4, n + 1), "-" if n < 5 else "2")
               for n in range(1, 21)))


class ClassTables(unittest.TestCase):
    def test_a_split_table_is_merged(self):
        # The 2024 Paladin and Artificer keep their spell slots in a second table.
        t = sheet.parse_class_table(SPLIT_TABLE)
        self.assertEqual(t["header"], ["Level", "Proficiency Bonus", "Class Features", "Channel Divinity", "1st", "2nd"])
        self.assertEqual(t["levels"]["5"]["1st"], "4")
        self.assertEqual(t["levels"]["5"]["2nd"], "2")
        self.assertEqual(t["levels"]["11"]["Channel Divinity"], "2")
        self.assertEqual(t["levels"]["3"]["Class Features"], "Feature 3")

    def test_wiki_classes_beyond_the_books(self):
        self.assertEqual(sheet.class_slug("Blood Hunter 3"), "blood")
        self.assertEqual(sheet.HIT_DIE["blood"], 10)
        self.assertIn("blood", sheet.WIKI_CLASSES["2014"])
        self.assertNotIn("mystic", sheet.WIKI_CLASSES["2024"])
        self.assertIn("artificer", sheet.WIKI_CLASSES["2024"])
        page = ('<a href="/blood-hunter:ghostslayer">Ghostslayer</a> <a href="/blood-hunter:blood-curse">Blood Curse</a>'
                '<a href="/mystic:talents">Psionic Talents</a>')
        self.assertEqual([x["name"] for x in sheet.parse_subclass_links(page, "dnd5e.wikidot.com", "blood-hunter")],
                         ["Ghostslayer"])
        self.assertIsNone(sheet.parse_subclass_links(page, "dnd5e.wikidot.com", "mystic"))

    def test_subclass_choices(self):
        chosen = ["Blood Hunter Order", "Mystic Order", "Artificer Subclass", "Primal Path", "Paladin Subclass"]
        later = ["Subclass Feature", "Mystic Order feature", "Order Feature"]
        self.assertTrue(all(sheet.SUBCLASS_FEATURES.search(x) for x in chosen))
        self.assertFalse(any(sheet.SUBCLASS_FEATURES.search(x) for x in later))


class Multiclass(unittest.TestCase):
    def test_new_class_skill(self):
        F = sheet.Field
        fields = {f.name: f for f in [
            F("Perception", "+1", 0, [40, 300, 60, 310], "/Tx"),
            F("Check Box 30", "/Off", 0, [30, 300, 36, 309], "/Btn"),
            F("Passive", "11", 0, [40, 100, 60, 110], "/Tx"),
            F("Stealth", "+4", 0, [40, 200, 60, 210], "/Tx"),
            F("Check Box 31", "/Yes", 0, [30, 200, 36, 209], "/Btn")]}
        plan = {"profFrom": 2, "profTo": 2}
        values = {}
        # Perception is ticked, and it and the passive gain the bonus;
        # Stealth is known already; History has no place on this sheet.
        notes = sheet.skill_values(fields, plan, ["perception", "stealth", "history"], values)
        self.assertEqual(values, {"Check Box 30": "/Yes", "Perception": "+3", "Passive": "13"})
        self.assertEqual(notes, ["skill-history"])
        self.assertEqual(sheet.parse_choices('{"skills": ["stealth", "<b>"]}'), {"skills": ["stealth"]})

    def test_class_box(self):
        self.assertEqual(sheet.split_classes("Fighter 3 / Wizard 2"),
                         [{"name": "Fighter", "level": 3}, {"name": "Wizard", "level": 2}])
        self.assertEqual(sheet.split_classes("Fighter (Champion) 3/Rogue 1"),
                         [{"name": "Fighter", "level": 3}, {"name": "Rogue", "level": 1}])
        self.assertEqual(sheet.split_classes("Fighter 30 / Bard"), [{"name": "Fighter", "level": 20}])

    def test_written_out(self):
        class Field:
            def __init__(self, name, value):
                self.name, self.value = name, value
        fields = {"ClassLevel": Field("ClassLevel", "Fighter 3"), "ProfBonus": Field("ProfBonus", "+2")}
        values, _ = sheet.base_values(fields, 0, 5, "Fighter 3 / Wizard 2")
        self.assertEqual(values["ClassLevel"], "Fighter 3 / Wizard 2")
        self.assertEqual(values["ProfBonus"], "+3")
        # One class on a sheet that has several is never written.
        fields["ClassLevel"].value = "Fighter 3 / Wizard 2"
        values, skipped = sheet.base_values(fields, 0, 6, "Fighter")
        self.assertNotIn("ClassLevel", values)
        self.assertIn("classLevel-multiclass", skipped)


class Monsters(unittest.TestCase):
    def test_a_creature_keeps_what_a_fight_needs(self):
        found = sheet.parse_creature({
            "key": "srd-2024_goblin-warrior", "name": "Goblin Warrior",
            "document": {"display_name": "5e 2024 Rules"}, "type": {"name": "Fey"},
            "armor_class": 15, "hit_points": 10, "hit_dice": "3d6", "initiative_bonus": 2,
            "experience_points": 50, "actions": [{"name": "<script>"}]})
        self.assertEqual(found, {"name": "Goblin Warrior", "ref": "srd-2024_goblin-warrior", "group": "5e 2024 Rules",
                                 "type": "Fey", "ac": 15, "hp": 10, "init": 2, "dice": "3d6", "xp": 50})

    def test_odd_creatures_are_left_out_or_trimmed(self):
        self.assertIsNone(sheet.parse_creature({"key": "../x", "name": "X", "armor_class": 10, "hit_points": 5}))
        self.assertIsNone(sheet.parse_creature({"key": "x", "name": "X", "armor_class": "10", "hit_points": 5}))
        self.assertIsNone(sheet.parse_creature({"key": "x", "name": "", "armor_class": 10, "hit_points": 5}))
        self.assertIsNone(sheet.parse_creature("goblin"))
        odd = sheet.parse_creature({"key": "x", "name": "X", "armor_class": 10, "hit_points": 5,
                                    "hit_dice": "lots", "initiative_bonus": True})
        self.assertEqual((odd["init"], "dice" in odd), (0, False))
        self.assertEqual(sheet.parse_creature({"key": "x", "name": "X", "armor_class": 10, "hit_points": 50,
                                               "hit_dice": "10d8 + 5"})["dice"], "10d8+5")
