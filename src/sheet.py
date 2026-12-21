#!/usr/bin/env python3
"""Read, level up, and update a D&D 5e character sheet PDF.

  sheet.py read    <pdf>
  sheet.py stats   <pdf>
  sheet.py write   <pdf> --level N [--xp N | --milestone] [--class NAME]
                   [--hp-current N --hp-temp N]
  sheet.py plan    <pdf> --class NAME --rules 2014|2024 --from N --to N
  sheet.py levelup <pdf> --class NAME --rules 2014|2024 --from N --to N
                   [--hp-gain N] [--xp N | --milestone] [--choices JSON]
                   [--class-text "Fighter 3 / Wizard 2" --total N]
                   (--from and --to are the levels of the class levelled;
                   --total is the character's, for the proficiency bonus)
  sheet.py subclasses <class> --rules 2014|2024
  sheet.py features   <link or name> --class NAME --rules 2014|2024
  sheet.py feats      - --rules 2014|2024
  sheet.py spells     <spell list> --rules 2014|2024
  sheet.py spell      <spell name> --rules 2014|2024
  sheet.py spellbook <pdf>
  sheet.py appearance <pdf>
  sheet.py monsters 2014|2024
  sheet.py creature <open5e key>
  sheet.py spell-texts '["Bless", "Shield"]' --rules 2014|2024
  sheet.py apply   <pdf> --values JSON
  sheet.py fill    <new pdf> --values JSON [--from <pdf>]

Prints one line of JSON and exits 0; failures are {"ok": false, "error": code}.

Works with the official fillable 5e sheet and with D&D Beyond exports (whose
fields sit on the pages without a form dictionary). A sheet whose XP reads
"Milestone" is a milestone character: its XP field is left alone.

A level-up takes each new level's features, class columns and spell slots
from the class table on the community wiki (dnd5e.wikidot.com for the 2014
rules, dnd2024.wikidot.com for 2024), fetched only when a level-up needs a
class it has not seen and then kept in ~/.cache/charkeep. Only
feature names and table values are used, with a link to the page. Hit dice,
hit points and proficiency come from the rules themselves, so a level-up
still works offline, without the feature names.

The lists a level-up chooses from (subclasses, feats, spells) come from the
same wikis, and a subclass's features from its page there or on dandwiki.com,
the homebrew wiki, by name or by a link to one of those three sites. The
D&D 5e Wiki on Fandom (dnd-5e.fandom.com) adds the 2014 books' subclasses,
and answers `species <name>`, `background <name>`, `items -` (every magic
item, and whether it needs attunement) and `item <name>`. Choices
(--choices) are an object with any of: "asi" ({"dex": 2}), "feat" ({"name",
"url"}), "subclass" ({"name", "url", "features": [{"level", "name"}]}), and
"spells" ([{"name", "level", "time", "range", "duration", "components"}]).
An ability increase carries through to everything that follows from it.

A plan or a wiki list for a character without a sheet takes "-" as the PDF,
and a plan for a new character goes --from 0 --to 1.

`apply` writes a character's equipment to its sheet: attacks, Armor Class,
coins, inventory, attuned items and carried weight, and what was added in
the app ("added": skills, expertise, saves, proficiencies, feats, traits;
see added_values()). `fill` makes a fresh
sheet from the official blank one (downloaded once from Wizards of the Coast,
checked against its known hash, and kept in the cache) with everything in
--values, and the text CharKeep doesn't keep (features, personality,
backstory, spells) carried over from the --from sheet. --values is the
object CharKeep derives from a character; see apply_values().

Before a write the previous file is kept beside it as <name>.pdf.bak, and the
new file replaces the old one in a single rename. A write is refused with
"changed" if the sheet changed on disk after it was read, so a save from
another program is never overwritten.
"""

import errno
import hashlib
import html
import io
import json
import os
import re
import shutil
import stat
import sys
import tempfile
import time
import urllib.parse
import urllib.request

MAX_PDF_BYTES = 50 * 1024 * 1024
MAX_PAGE_BYTES = 3 * 1024 * 1024
FETCH_TIMEOUT = 10
CACHE_DAYS = 30
# Windows keeps caches in the local app data folder, not in the home folder;
# elsewhere XDG_CACHE_HOME says where (a Flatpak's own, writable one).
CACHE_DIR = (os.path.join(os.environ["LOCALAPPDATA"], "CharKeep", "cache")
             if os.name == "nt" and os.environ.get("LOCALAPPDATA")
             else os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache"),
                               "charkeep"))

HIT_DIE = {
    "artificer": 8, "barbarian": 12, "bard": 8, "cleric": 8, "druid": 8,
    "fighter": 10, "monk": 8, "paladin": 10, "ranger": 10, "rogue": 8,
    "sorcerer": 6, "warlock": 8, "wizard": 6,
    # From dnd5e.wikidot.com beyond the books: Critical Role's Blood Hunter,
    # and the Mystic from Unearthed Arcana. A class is known by the first
    # word of its name.
    "blood": 10, "mystic": 8,
}
BOOK_CLASSES = {"artificer", "barbarian", "bard", "cleric", "druid", "fighter", "monk", "paladin",
                "ranger", "rogue", "sorcerer", "warlock", "wizard"}
# A class's page on the wikis, where it isn't its first word.
CLASS_PAGES = {"blood": "blood-hunter"}

# The only pages ever fetched: a fixed host per ruleset, a fixed list of classes.
WIKI = {
    "2014": "https://dnd5e.wikidot.com/%s",
    "2024": "https://dnd2024.wikidot.com/%s:main",
}
WIKI_CLASSES = {
    "2014": set(HIT_DIE),
    "2024": set(BOOK_CLASSES),
}

# Pages a user may point a subclass or feat at.
SOURCE_HOSTS = {"dnd5e.wikidot.com": "dnd5e.wikidot.com", "dnd2024.wikidot.com": "dnd2024.wikidot.com",
                "www.dandwiki.com": "www.dandwiki.com", "dandwiki.com": "www.dandwiki.com"}
SPELL_LISTS = {
    "2014": "https://dnd5e.wikidot.com/spells:%s",
    "2024": "https://dnd2024.wikidot.com/%s:spell-list",
}
SPELL_CLASSES = {
    "2014": {"artificer", "bard", "cleric", "druid", "paladin", "ranger", "sorcerer", "warlock", "wizard"},
    "2024": {"artificer", "bard", "cleric", "druid", "paladin", "ranger", "sorcerer", "warlock", "wizard"},
}
FEAT_PAGES = {"2014": "https://dnd5e.wikidot.com/", "2024": "https://dnd2024.wikidot.com/feat:all"}
SPELL_LEVEL_NAMES = ["CANTRIPS", "1st LEVEL", "2nd LEVEL", "3rd LEVEL", "4th LEVEL", "5th LEVEL",
                     "6th LEVEL", "7th LEVEL", "8th LEVEL", "9th LEVEL"]
ABILITY_NAMES = {"str": "Strength", "dex": "Dexterity", "con": "Constitution",
                 "int": "Intelligence", "wis": "Wisdom", "cha": "Charisma"}
# The ability behind each skill, by normalised field name.
SKILL_ABILITY = {"acrobatics": "dex", "animal": "wis", "animalhandling": "wis", "arcana": "int",
                 "athletics": "str", "deception": "cha", "history": "int", "insight": "wis",
                 "intimidation": "cha", "investigation": "int", "medicine": "wis", "nature": "int",
                 "perception": "wis", "performance": "cha", "persuasion": "cha", "religion": "int",
                 "sleightofhand": "dex", "stealth": "dex", "survival": "wis"}

# The feature a subclass is chosen with. The 2024 tables call the later
# ones "Subclass Feature", and the Mystic's "Mystic Order feature": those
# aren't a choice.
SUBCLASS_FEATURES = re.compile(
    r"subclass(?! feature)|archetype|tradition|primal path|bard college|divine domain|druid circle|"
    r"sacred oath|conclave|sorcerous origin|otherworldly patron|artificer specialist|"
    r"blood hunter order|mystic order(?! feature)",
    re.I)
SPELL_COLUMNS = re.compile(r"cantrips|spells known|prepared spells|invocations", re.I)
SLOT_COLUMNS = ["1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th", "9th"]

# Normalised (lowercase, letters and digits only) field names to look for.
CANDIDATES = {
    "xp": ["xp", "experience", "experiencepoints", "exp"],
    "classLevel": ["classlevel", "classandlevel", "classlvl", "classlevels"],
    "prof": ["profbonus", "proficiencybonus", "proficiency"],
    "name": ["charactername", "name", "charname", "character"],
    "conMod": ["conmod", "constitutionmod", "constitutionmodifier"],
    "maxHp": ["maxhp", "hpmax", "hitpointmaximum", "maxhitpoints"],
    "hdTotal": ["hdtotal", "hitdicetotal", "total"],
}

SAVES = ["strength", "dexterity", "constitution", "intelligence", "wisdom", "charisma"]
SKILLS = ["acrobatics", "animal", "animalhandling", "arcana", "athletics", "deception",
          "history", "insight", "intimidation", "investigation", "medicine", "nature",
          "perception", "performance", "persuasion", "religion", "sleightofhand",
          "stealth", "survival"]
# Feats and traits on the sheet that add hit points every level.
HP_PER_LEVEL = [
    (re.compile(r"\bTough\b"), 2, "Tough"),
    (re.compile(r"Dwarven Toughness", re.I), 1, "Dwarven Toughness"),
    (re.compile(r"Draconic Resilience", re.I), 1, "Draconic Resilience"),
]

# Passive scores and the skill each follows. The official sheet has one,
# D&D Beyond prints three.
PASSIVES = {"passive": "perception", "passive1": "perception",
            "passive2": "insight", "passive3": "investigation"}


def out(payload):
    print(json.dumps(payload))
    return 0


def fail(code, message=""):
    return out({"ok": False, "error": code, "message": str(message)[:300]})


def norm(name):
    return re.sub(r"[^a-z0-9]", "", str(name).lower())


def clean(text, limit=120):
    text = re.sub(r"[\x00-\x1f\x7f]+", " ", str(text or ""))
    return re.sub(r"\s+", " ", text).strip()[:limit]


def prof_bonus(level):
    return 2 + (max(1, min(20, level)) - 1) // 4


def parse_int(text):
    m = re.match(r"^\s*([+-]?)\s*(\d{1,4})\s*$", str(text or ""))
    if not m:
        return None
    return -int(m.group(2)) if m.group(1) == "-" else int(m.group(2))


def signed(n):
    return "+%d" % n if n >= 0 else "%d" % n


# ---------------------------------------------------------------- PDF fields

class Field:
    def __init__(self, name, value, page, rect, kind):
        self.name = name
        self.value = value
        self.page = page
        self.rect = rect
        self.kind = kind


def collect_fields(reader):
    """Every named widget, read off the pages, so a sheet with a form and a
    D&D Beyond export without one look the same."""
    fields = {}
    for index, page in enumerate(reader.pages):
        annots = page.get("/Annots")
        annots = annots.get_object() if annots is not None else []
        for ref in annots:
            annot = ref.get_object()
            if annot.get("/Subtype") != "/Widget":
                continue
            parent = annot["/Parent"].get_object() if "/Parent" in annot else None
            name = annot.get("/T") if "/T" in annot else (parent.get("/T") if parent is not None else None)
            if name is None:
                continue
            name = str(name)
            if name in fields:
                continue
            value = annot.get("/V")
            if value is None and parent is not None:
                value = parent.get("/V")
            kind = annot.get("/FT") or (parent.get("/FT") if parent is not None else None)
            try:
                rect = [float(v) for v in annot.get("/Rect", [0, 0, 0, 0])]
            except (TypeError, ValueError):
                rect = [0, 0, 0, 0]
            fields[name] = Field(name, "" if value is None else str(value).strip(), index, rect, str(kind))
    return fields


def find_roles(fields):
    by_norm = {}
    for name in fields:
        by_norm.setdefault(norm(name), name)
    found = {}
    for role, options in CANDIDATES.items():
        for option in options:
            if option in by_norm:
                found[role] = by_norm[option]
                break
    return found


def split_class_level(text):
    """'Fighter 3' -> ('Fighter', 3). Multiclass text keeps its level as None."""
    text = (text or "").strip()
    if "/" in text:
        return text, None
    m = re.match(r"^(.*?)[\s:,-]*(\d{1,2})\s*$", text)
    if m:
        return m.group(1).strip(), int(m.group(2))
    return text, None


def split_classes(text):
    """'Fighter 3 / Wizard 2' -> [{"name": "Fighter", "level": 3}, {"name": "Wizard", "level": 2}].
    A subclass in brackets is left out: 'Fighter (Champion) 3' is a Fighter 3."""
    found = []
    for part in (text or "").split("/")[:13]:
        part = re.sub(r"\([^)]*\)", " ", part)
        name, level = split_class_level(re.sub(r"\s+", " ", part).strip())
        if name and level:
            found.append({"name": clean(name, 40), "level": max(1, min(20, level))})
    return found


def detect_rules(fields):
    for f in fields.values():
        if "2024" in f.value:
            return "2024"
    return ""


def open_pdf(path):
    try:
        import pypdf  # noqa: F401
    except ImportError:
        return None, fail("missing-pypdf", "Install python-pypdf")
    from pypdf import PdfReader

    if not os.path.isfile(path):
        return None, fail("not-found", path)
    # Read once, into memory: a save later checks the file still holds these
    # bytes, and keeps them as the backup.
    try:
        with open(path, "rb") as handle:
            data = handle.read(MAX_PDF_BYTES + 1)
    except OSError as error:
        return None, fail("unreadable", error)
    if len(data) > MAX_PDF_BYTES:
        return None, fail("too-big", path)
    try:
        reader = PdfReader(io.BytesIO(data))
        fields = collect_fields(reader)
    except Exception as error:  # a broken or encrypted PDF
        return None, fail("unreadable", error)
    if not fields:
        return None, fail("no-form", "This PDF has no fillable fields")
    reader.charkeep_source = data
    return (reader, fields), None


class SheetChanged(Exception):
    """The sheet on disk is no longer the one that was read."""


def still_the_same(path, data):
    try:
        with open(path, "rb") as handle:
            return handle.read(len(data) + 1) == data
    except OSError:
        return False


def write_new(directory, data, mode):
    """Writes data to a new file of its own in directory, and returns its
    path. mkstemp creates it exclusively, so nothing already there, such as
    a symlink, is followed."""
    fd, tmp = tempfile.mkstemp(prefix=".charkeep-", suffix=".pdf", dir=directory)
    try:
        with os.fdopen(fd, "wb") as handle:
            handle.write(data)
        os.chmod(tmp, mode)
    except BaseException:
        os.unlink(tmp)
        raise
    return tmp


def proficiency_of(fields, target):
    """How proficient the save or skill in `target` is, from the marker just
    left of it on the same line: a ticked box, or D&D Beyond's P, E or H.
    Returns 0, 0.5, 1 or 2."""
    best = None
    for f in fields.values():
        if f.page != target.page or f is target:
            continue
        if not re.search(r"prof|check ?box", f.name, re.I):
            continue
        dx = target.rect[0] - f.rect[0]
        dy = abs(target.rect[1] - f.rect[1])
        if 0 < dx <= 40 and dy <= 6 and (best is None or dx < best[0]):
            best = (dx, f)
    if best is None:
        return 0
    marker = best[1]
    value = marker.value.strip()
    if marker.kind == "/Btn":
        return 0 if value in ("", "/Off", "Off", "None") else 1
    upper = value.upper()
    if upper == "E":
        return 2
    if upper == "H":
        return 0.5
    return 1 if value else 0


# ---------------------------------------------------------------- the wiki

def class_slug(class_name):
    words = re.findall(r"[a-z]+", (class_name or "").lower())
    return words[0] if words else ""


def fetch_page(url):
    request = urllib.request.Request(url, headers={"User-Agent": "charkeep/1.0"})
    with urllib.request.urlopen(request, timeout=FETCH_TIMEOUT) as response:
        data = response.read(MAX_PAGE_BYTES + 1)
    if len(data) > MAX_PAGE_BYTES:
        raise ValueError("page too large")
    return data.decode("utf-8", errors="replace")


def cell_text(cell):
    return clean(html.unescape(re.sub(r"<[^>]+>", " ", cell)))


def parse_class_table(page):
    """The class's level table: header names, and one row per level 1-20.
    Some pages (the 2024 Paladin and Artificer) split it in two, features in
    one table and the class's columns (spells, slots) in another: those
    columns are added from any other table with a row for each level."""
    tables = []
    for table in re.findall(r'<table class="wiki-content-table">(.*?)</table>', page, re.S):
        rows = [[cell_text(c) for c in re.findall(r"<t[dh][^>]*>(.*?)</t[dh]>", row, re.S)]
                for row in re.findall(r"<tr>(.*?)</tr>", table, re.S)]
        header_at = next((i for i, r in enumerate(rows) if r and r[0].lower() == "level"), None)
        if header_at is None:
            continue
        header = rows[header_at][:20]
        levels = {}
        for row in rows[header_at + 1:]:
            m = re.match(r"^(\d{1,2})", row[0] if row else "")
            if not m or not 1 <= int(m.group(1)) <= 20 or len(row) != len(header):
                continue
            levels[int(m.group(1))] = dict(zip(header, row))
        if len(levels) >= 15:
            tables.append((header, levels))
    main = next((t for t in tables if any("proficiency" in c.lower() for c in t[0])), None)
    if main is None:
        return None
    header, levels = list(main[0]), main[1]
    for other_header, other_levels in tables:
        if other_header is main[0] or len(other_levels) < 20:
            continue
        added = [c for c in other_header[1:] if c not in header][:20 - len(header)]
        for col in added:
            header.append(col)
            for n, row in levels.items():
                row[col] = other_levels.get(n, {}).get(col, "")
    return {"header": header, "levels": {str(k): v for k, v in levels.items()}}


def cached(name, url, parse, produce=None):
    """What `parse` makes of the page at `url`, kept in the cache as `name`
    and fetched again once it is old. Returns (data, error). `produce`, when
    given, makes the data itself instead, for what takes several requests."""
    path = os.path.join(CACHE_DIR, name)
    old = None
    try:
        with open(path, encoding="utf-8") as handle:
            old = json.load(handle)
        if time.time() - os.path.getmtime(path) < CACHE_DAYS * 86400:
            return old, ""
    except (OSError, ValueError):
        old = None
    try:
        data = produce() if produce else parse(fetch_page(url))
    except Exception:
        data = None
    if not data:
        # Offline, a missing page, or the wiki changed its layout: an old
        # copy still serves.
        return old, "" if old else "wiki-unavailable"
    try:
        os.makedirs(CACHE_DIR, exist_ok=True)
        fd, tmp = tempfile.mkstemp(dir=CACHE_DIR, suffix=".json")
    except OSError:
        return data, ""  # a cache that can't be written only costs a fetch next time
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            json.dump(data, handle)
        os.replace(tmp, path)
    except OSError:
        if os.path.exists(tmp):
            os.unlink(tmp)
    return data, ""


def cache_name(kind, url):
    return "%s-%s.json" % (kind, hashlib.sha1(url.encode("utf-8")).hexdigest()[:16])


def class_table(rules, slug):
    """The cached table, fetched when missing or old. Returns (table, url, error)."""
    if slug not in WIKI_CLASSES.get(rules, ()):
        return None, "", "unknown-class"
    url = WIKI[rules] % CLASS_PAGES.get(slug, slug)
    table, error = cached("wiki-%s-%s-v2.json" % (rules, slug), url, parse_class_table)
    return table, url, error


def source_url(text):
    """The page a user's link points at, when it is on one of the wikis;
    otherwise None. Only https, no query, no climbing out of the path."""
    f = FANDOM_LINK.match(text or "")
    if f:
        return fandom_url(urllib.parse.unquote(f.group(1)), urllib.parse.unquote(f.group(2) or ""))
    m = re.match(r"^\s*(?:https?://)?([a-z0-9.]+)(/[A-Za-z0-9_:().,'%/-]{1,160})\s*$", text or "")
    if not m or m.group(1) not in SOURCE_HOSTS or ".." in m.group(2) or "//" in m.group(2):
        return None
    return "https://%s%s" % (SOURCE_HOSTS[m.group(1)], m.group(2))


def page_body(page):
    """The article itself, without the site's menus around it."""
    for start, end in (('id="page-content"', 'id="page-info"'), ('id="mw-content-text"', 'class="printfooter"')):
        a = page.find(start)
        if a >= 0:
            b = page.find(end, a)
            return page[a:b if b > 0 else len(page)]
    return page


def page_title(page):
    m = (re.search(r'<div class="page-title[^"]*">\s*<span>(.*?)</span>', page, re.S)
         or re.search(r"<title>(.*?)</title>", page, re.S))
    title = clean(html.unescape(re.sub(r"<[^>]+>", "", m.group(1))) if m else "", 100)
    return re.sub(r"\s+-\s+(D&D Wiki|DND 5th Edition)\s*$", "", title)


FEATURE_TAG = re.compile(r"<(h[2-4]|dt)\b[^>]*>(.*?)</\1>", re.S)
LEVEL_TEXT = re.compile(r"\b(\d{1,2})(?:st|nd|rd|th)[ -]level\b|\blevel (\d{1,2})\b", re.I)


def parse_features(page):
    """A subclass page's features and the level each comes at: every heading
    (or dandwiki's bold terms) whose name or first lines name a level."""
    body = page_body(page)
    tags = list(FEATURE_TAG.finditer(body))
    found, seen = [], set()
    for i, m in enumerate(tags):
        name = clean(html.unescape(re.sub(r"<[^>]+>", "", m.group(2))), 80)
        end = tags[i + 1].start() if i + 1 < len(tags) else len(body)
        text = clean(html.unescape(re.sub(r"<[^>]+>", " ", body[m.end():min(end, m.end() + 1500)])), 300)
        named = re.match(r"^level (\d{1,2})\s*:\s*(.+)$", name, re.I)
        if named:
            level, name = int(named.group(1)), named.group(2)
        else:
            said = LEVEL_TEXT.search(text)
            if not said:
                continue
            level = int(said.group(1) or said.group(2))
        if not 1 <= level <= 20 or not name or name.lower() in seen or re.match(r"^(table|contents)\b", name, re.I):
            continue
        seen.add(name.lower())
        found.append({"level": level, "name": name})
    found.sort(key=lambda f: f["level"])
    title = page_title(page)
    if not found:
        return None
    return {"title": title, "features": found[:40]}


def subclass_name(title, class_name):
    """'Fighter: Gunslinger (HB)' -> 'Gunslinger'; 'Gunslinger (5e Subclass)' -> 'Gunslinger'."""
    name = re.sub(r"^%s\s*:\s*" % re.escape(class_name), "", title, flags=re.I)
    name = re.sub(r"\s*\((HB|5e Subclass|5e Archetype|UA)\)\s*", " ", name, flags=re.I)
    return clean(name, 60)


def parse_subclass_links(page, host, slug):
    found, seen = [], set()
    pattern = r'href="(?:https?://%s)?/%s:([a-z0-9-]{1,60})"[^>]*>([^<]{1,80})</a>' % (re.escape(host), re.escape(slug))
    for sub, name in re.findall(pattern, page):
        # Not subclasses: a class's spell list, and the Blood Hunter's and
        # Mystic's lists of curses, talents and disciplines.
        if sub in ("main", "spell-list", "blood-curse", "talents", "disciplines") or sub in seen:
            continue
        seen.add(sub)
        found.append({"name": clean(html.unescape(name), 60), "url": "https://%s/%s:%s" % (host, slug, sub),
                      "ua": bool(re.search(r"(^|-)ua(-|$)", sub))})
    return found[:80] or None


def parse_feats(page):
    """Feat names and links; the 2024 wiki also groups them by category."""
    found, seen, category = [], set(), ""
    for m in re.finditer(r'<h1[^>]*>(.*?)</h1>|<a href="(?:https?://[a-z0-9.]+)?/feat:([a-z0-9-]{1,60})"[^>]*>([^<]{1,80})</a>', page, re.S):
        if m.group(1) is not None:
            category = clean(html.unescape(re.sub(r"<[^>]+>", "", m.group(1))), 40)
            continue
        if m.group(2) in seen:
            continue
        seen.add(m.group(2))
        found.append({"name": clean(html.unescape(m.group(3)), 60), "category": category if category.lower().endswith(" feats") else "",
                      "slug": m.group(2)})
    return found[:400] or None


def parse_spells(page):
    """A class's spell list: one table per spell level, cantrips first."""
    spells = []
    tables = re.findall(r'<table class="wiki-content-table">(.*?)</table>', page, re.S)
    for level, table in enumerate(tables[:10]):
        rows = [[cell_text(c) for c in re.findall(r"<t[dh][^>]*>(.*?)</t[dh]>", row, re.S)]
                for row in re.findall(r"<tr[^>]*>(.*?)</tr>", table, re.S)]
        if not rows:
            continue
        header = [h.lower() for h in rows[0]]

        def col(row, *names):
            for n in names:
                if n in header and header.index(n) < len(row):
                    return row[header.index(n)]
            return ""

        for row in rows[1:]:
            name = col(row, "spell name", "name")
            if not name:
                continue
            spells.append({"name": clean(name, 60), "level": level, "school": clean(col(row, "school"), 30),
                           "time": clean(col(row, "casting time"), 30), "range": clean(col(row, "range"), 30),
                           "duration": clean(col(row, "duration"), 40), "components": clean(col(row, "components"), 30)})
    return spells[:800] or None


def wiki_subclasses(slug, rules):
    """The subclasses of a class on the wiki for its rules, then the other
    ruleset's, which many tables mix in."""
    if slug not in WIKI_CLASSES["2014"]:
        return [], "unknown-class"
    found, names, errors = [], set(), []
    for r in [rules] + [x for x in WIKI if x != rules]:
        if slug not in WIKI_CLASSES[r]:
            continue
        url = WIKI[r] % CLASS_PAGES.get(slug, slug)
        host = re.match(r"https://([^/]+)", url).group(1)
        links, error = cached("subclasses-%s-%s.json" % (r, slug), url,
                              lambda page: parse_subclass_links(page, host, CLASS_PAGES.get(slug, slug)))
        errors.append(error)
        for link in links or []:
            if link["name"].lower() not in names:
                names.add(link["name"].lower())
                found.append(dict(link, rules=r))
    # The D&D 5e Wiki has the 2014 books' subclasses the wikidot lists may not.
    fandom, error = fandom_class(slug) if slug in BOOK_CLASSES else (None, "")
    errors.append(error)
    for sub in (fandom or {}).get("subclasses", []):
        if sub["name"].lower() not in names:
            names.add(sub["name"].lower())
            found.append({"name": sub["name"], "url": fandom_url(fandom["title"], sub["name"]), "ua": False,
                          "rules": "2014"})
    return found, "" if found else next((e for e in errors if e), "wiki-unavailable")


def wiki_features(target, class_name, rules):
    """A subclass's features from a link, or from its name looked up on the
    wikis (dnd5e.wikidot.com keeps official subclasses that aren't in a book's
    list, such as the Gunslinger, at <class>:<name>)."""
    url = source_url(target) if "/" in (target or "") else None
    if "/" in (target or "") and not url:
        return None, "bad-link"
    slug = class_slug(class_name)
    if url and url.startswith(FANDOM):
        # A link to a subclass's section on a class page of the D&D 5e Wiki.
        section = urllib.parse.unquote(url.partition("#")[2]).replace("_", " ")
        found = fandom_subclass(class_name, section) if section else None
        return (found, "") if found else (None, "no-such-page")
    if url:
        candidates = [url]
    else:
        page = re.sub(r"[^a-z0-9]+", "-", (target or "").lower()).strip("-")[:60]
        if not page or slug not in WIKI_CLASSES["2014"]:
            return None, "no-such-page"
        hosts = {"2014": "https://dnd5e.wikidot.com/%s:%s", "2024": "https://dnd2024.wikidot.com/%s:%s"}
        candidates = [hosts[r] % (CLASS_PAGES.get(slug, slug), page) for r in [rules] + [x for x in hosts if x != rules]
                      if slug in WIKI_CLASSES[r]]
    for candidate in candidates:
        data, error = cached(cache_name("features", candidate), candidate, parse_features)
        if data:
            title = data.get("title", "")
            homebrew = "(HB)" in title or ("dandwiki.com" in candidate and "5e_SRD" not in candidate)
            return {"name": subclass_name(title, class_name) or clean(target, 60), "url": candidate,
                    "homebrew": homebrew, "features": data["features"]}, ""
    if not url:
        found = fandom_subclass(class_name, target)
        if found:
            return found, ""
    return None, "no-such-page"


# ---------------------------------------------------------------- the D&D 5e Wiki on Fandom
#
# dnd-5e.fandom.com keeps the 2014 books' species, backgrounds, subclasses and
# magic items, from Xanathar's to the Astral Adventurer's Guide. It runs
# MediaWiki, so pages come as wikitext through its API rather than as HTML to
# pick apart. Only names, numbers and short facts are kept, with a link.

FANDOM = "https://dnd-5e.fandom.com"
FANDOM_LINK = re.compile(r"^\s*(?:https?://)?dnd-5e\.fandom\.com/wiki/([A-Za-z0-9_%()'.,:-]{1,100})"
                         r"(?:#([A-Za-z0-9_%()'.,:-]{1,100}))?\s*$")
ABILITY_KEYS = {"strength": "str", "dexterity": "dex", "constitution": "con",
                "intelligence": "int", "wisdom": "wis", "charisma": "cha"}
SKILL_NAMES = {"acrobatics": "acrobatics", "animal handling": "animalHandling", "arcana": "arcana",
               "athletics": "athletics", "deception": "deception", "history": "history", "insight": "insight",
               "intimidation": "intimidation", "investigation": "investigation", "medicine": "medicine",
               "nature": "nature", "perception": "perception", "performance": "performance",
               "persuasion": "persuasion", "religion": "religion", "sleight of hand": "sleightOfHand",
               "stealth": "stealth", "survival": "survival"}
RARITIES = ("Common", "Uncommon", "Rare", "Very Rare", "Legendary", "Artifact")
# A species' trait, bold and italic in wikitext: five quote marks each side.
BOLD_TERM = re.compile("'{5}\\s*([^'\\n]{1,60}?)\\.?\\s*'{5}")


def fandom_url(title, section=""):
    def part(text):
        return urllib.parse.quote(clean(text, 100).replace(" ", "_"), safe="()'.,:-_")
    return "%s/wiki/%s%s" % (FANDOM, part(title), ("#" + part(section)) if section else "")


def fandom_api(**params):
    params["format"] = "json"
    return FANDOM + "/api.php?" + urllib.parse.urlencode(params)


def fandom_page(text):
    """The title, wikitext and categories of an API parse reply, or None."""
    data = json.loads(text).get("parse")
    if not isinstance(data, dict):
        return None
    return {"title": clean(data.get("title"), 100), "text": str((data.get("wikitext") or {}).get("*") or "")[:MAX_PAGE_BYTES],
            "categories": [clean(c.get("*"), 60).replace("_", " ") for c in data.get("categories") or [] if isinstance(c, dict)]}


def wiki_text(text):
    """Wikitext as plain text: links to their words, no templates or markup."""
    text = re.sub(r"<ref[^>]*>.*?</ref>|<sup>.*?</sup>|<!--.*?-->", "", text, flags=re.S)
    for _ in range(3):
        text = re.sub(r"\{\{[^{}]*\}\}", "", text)
    text = re.sub(r"\[\[(?:[^|\]]*\|)?([^\]]*)\]\]", r"\1", text)
    text = re.sub(r"\[https?://\S+ ([^\]]*)\]", r"\1", text)
    text = re.sub(r"'{2,}", "", text)
    return html.unescape(re.sub(r"<[^>]+>", "", text))


def first_version(text):
    """A page's first version of its rules: later ones (a playtest, another
    book) start under a top-level heading."""
    m = re.search(r"^=[^=].*=\s*$", text, re.M)
    return text[:m.start()] if m else text


def bold_terms(text):
    """Bold and italic paragraph names, as (name, text) pairs."""
    parts = BOLD_TERM.split(text)
    return [(clean(wiki_text(parts[i]), 60).rstrip("."), wiki_text(parts[i + 1]).strip()) for i in range(1, len(parts) - 1, 2)]


def parse_species(page):
    """Speed, size, ability increases, proficiencies and traits of a species."""
    text = first_version(page["text"])
    terms = bold_terms(text)
    if not terms:
        return None
    # A subrace or another book's version starts over with its own ability
    # increases or speed; the first version ends there.
    starts = [m.start() for m in BOLD_TERM.finditer(text)]
    seen = set()
    for i, (name, _) in enumerate(terms):
        key = name.lower()
        if key in seen and key in ("ability score increase", "ability score increases", "speed", "size"):
            terms, text = terms[:i], text[:starts[i]]
            break
        seen.add(key)
    plain = wiki_text(text)
    species = {"name": re.sub(r"\s*\((Race|Species)\)\s*$", "", page["title"]), "traits": [], "skills": [],
               "weapons": [], "armor": [], "url": fandom_url(page["title"])}
    return species_facts(species, terms, plain)


SPECIES_SKIP = {"ability score increase", "ability score increases", "creature type", "size", "speed", "languages",
                "age", "alignment", "subrace", "subraces", "life span"}


def species_facts(species, terms, plain):
    """What a species' named traits (name, text) and its text as a whole say:
    its increases, size, speeds, training and skills."""
    for name, body in terms:
        if name.lower() not in SPECIES_SKIP and name not in species["traits"]:
            species["traits"].append(clean(name, 60))
        if name.lower().startswith("ability score increase"):
            fixed = {}
            for ability, n in re.findall(r"your (strength|dexterity|constitution|intelligence|wisdom|charisma) score "
                                         r"increases by (\d)", body, re.I):
                fixed[ABILITY_KEYS[ability.lower()]] = int(n)
            if fixed:
                species["bonus"] = fixed
            elif re.search(r"increase one (ability )?score by 2", body, re.I):
                species["flexible"] = True
        if name.lower() == "size":
            sizes = re.findall(r"\b(Tiny|Small|Medium|Large)\b", body)
            species["size"] = "Medium" if "Medium" in sizes else sizes[0] if sizes else "Medium"
    m = re.search(r"walking speed is (\d{2,3}) feet|^Speed[.:]?\s*(\d{2,3}) feet", plain, re.I | re.M)
    species["speed"] = int(m.group(1) or m.group(2)) if m else 30
    other = re.findall(r"(swimming|climbing|flying|burrowing) speed (?:equal to your walking speed|of (\d{2,3}) feet)", plain, re.I)
    species["speeds"] = ["%s %s" % (kind.lower(), feet or species["speed"]) for kind, feet in other][:4]
    if re.search(r"proficiency with (all )?firearms", plain, re.I):
        species["weapons"].append("firearms")
    for listed in re.findall(r"proficiency with the ([a-z ,]+?)\.", plain, re.I):
        for w in re.split(r",\s*(?:and\s+)?|\s+and\s+", listed):
            w = clean(w, 40).lower()
            if w and len(species["weapons"]) < 12 and w not in species["weapons"]:
                species["weapons"].append(w)
    for kind in re.findall(r"proficiency with (light|medium|heavy)(?: and (light|medium|heavy))? armor", plain, re.I):
        species["armor"] += [k.lower() for k in kind if k]
    for skill in re.findall(r"proficiency in the ([A-Za-z ]{4,20}?) skill", plain, re.I):
        key = SKILL_NAMES.get(skill.lower())
        if key and key not in species["skills"]:
            species["skills"].append(key)
    if re.search(r"one size larger when determining your carrying capacity", plain, re.I):
        species["carryLarger"] = True
    if IGNORES_LOADING.search(plain):
        species["ignoresLoading"] = True
    if re.search(r"hit point maximum increases by 1, and it increases by 1 (?:again )?(?:every time|whenever) you gain a level",
                 plain, re.I):
        species["hpPerLevel"] = 1
    species["traits"] = species["traits"][:20]
    return species


def parse_background(page):
    """Skills, tools, languages and belongings of a background."""
    plain = wiki_text(first_version(page["text"]))
    return background_facts(re.sub(r"\s*\(Background\)\s*$", "", page["title"]), plain, fandom_url(page["title"]))


def background_facts(name, plain, url):
    """A background from its \"Label: value\" lines: skills, tools, languages
    and belongings, and in the 2024 rules its three abilities and feat."""

    def line(label):
        m = re.search(r"^\*?\s*%s\s*:?\s*(.+)$" % label, plain, re.I | re.M)
        return clean(m.group(1), 300).lstrip(": ") if m else ""

    skills = [SKILL_NAMES[s.strip().lower()] for s in re.split(r",\s*|\s+and\s+", line("Skill Proficiencies?"))
              if s.strip().lower() in SKILL_NAMES]
    equipment = line("Equipment")
    if not skills and not equipment:
        return None
    # The 2024 choice of belongings or gold: the belongings, with their coins.
    m = re.search(r"\(A\)\s*(.*?)(?:;\s*or\s*)?\(B\)", equipment, re.I)
    if m:
        equipment = m.group(1).rstrip(" ;,")
    gold = re.findall(r"(\d{1,3}) gp", equipment, re.I)
    items = []
    for piece in re.split(r",\s*(?:and\s+)?|\s+and\s+", re.sub(r"\(.*?\)", "", equipment)):
        piece = re.sub(r"^(a|an|one|some)\s+((?:set|bottle|pouch|vial|pair) of\s+)?", "", clean(piece, 80), flags=re.I).rstrip(".")
        if not piece or re.search(r"\bgp\b|containing|^choose\b", piece, re.I) or re.search(r"\bof$", piece) or len(piece) < 3:
            continue
        piece = shorten(piece, 60)
        items.append(piece[:1].upper() + piece[1:])
    found = {"name": clean(name, 60), "skills": skills[:4],
             "tool": shorten(line("Tool Proficienc(?:y|ies)"), 120), "languages": shorten(line("Languages?"), 120),
             "kit": items[:15], "kitGold": int(gold[-1]) if gold else 0, "url": url}
    abilities = [ABILITY_KEYS[a.lower()] for a in re.findall(r"\b(%s)\b" % "|".join(ABILITY_KEYS), line("Ability Scores"), re.I)]
    if len(abilities) == 3:
        found["abilities"] = abilities
    feat = shorten(re.sub(r"\s*\(see chapter \d+\)", "", line("Feat")), 60)
    if feat:
        found["feat"] = feat
    return found


def shorten(text, limit):
    """Text cut at a word, with an ellipsis, when it's longer than limit."""
    return text if len(text) <= limit else text[:limit].rsplit(" ", 1)[0].rstrip(",;") + "…"


def wiki_lookup(kind, name, exact=False):
    """A species or background by name: '<name> (Race)' and the like first,
    then the name alone; with exact, only the page of that title. Returns
    (data, error)."""
    name = clean(name, 100 if exact else 60)
    if not name:
        return None, "no-such-page"
    titles = [name] if exact else {"species": ["%s (Race)" % name, "%s (Species)" % name, name],
                                   "background": ["%s (Background)" % name, name]}[kind]
    parse = parse_species if kind == "species" else parse_background
    error = "no-such-page"
    for title in titles:
        url = fandom_api(action="parse", prop="wikitext|categories", redirects="1", page=title)

        def read(text):
            # A page that isn't there is remembered too, so it isn't asked
            # for again every time.
            page = fandom_page(text)
            return (parse(page) or {"missing": True}) if page and page["text"] else {"missing": True}

        data, error = cached(cache_name("fandom-" + kind, url), url, read)
        if data and not data.get("missing"):
            return data, ""
        if error:
            return None, error
    return None, "no-such-page"


def parse_class_page(text):
    """A class page's subclasses, each with its features and their levels:
    every subclass is a level-two section, its features level-three ones."""
    page = fandom_page(text)
    if not page:
        return None
    wikitext = page["text"]
    listed = [clean(n, 60) for n in re.findall(r"^\*\s*\[\[#([^|\]]{1,60})\|", wikitext, re.M)]
    sections = re.split(r"^==\s*([^=\n]{1,80}?)\s*==\s*$", wikitext, flags=re.M)
    found = []
    for i in range(1, len(sections) - 1, 2):
        name = clean(wiki_text(sections[i]), 60)
        if name not in listed:
            continue
        features, seen = [], set()
        parts = re.split(r"^===\s*([^=\n]{1,80}?)\s*===\s*$", sections[i + 1], flags=re.M)
        for j in range(1, len(parts) - 1, 2):
            feature = clean(wiki_text(parts[j]), 80)
            said = LEVEL_TEXT.search(wiki_text(parts[j + 1])[:400])
            if not said or feature.lower() in seen:
                continue
            level = int(said.group(1) or said.group(2))
            if 1 <= level <= 20:
                seen.add(feature.lower())
                features.append({"level": level, "name": feature})
        if features:
            features.sort(key=lambda f: f["level"])
            found.append({"name": name, "features": features[:40]})
    return {"subclasses": found[:60]} if found else None


def fandom_class(class_name):
    slug = class_slug(class_name)
    if slug not in BOOK_CLASSES:
        return None, "unknown-class"
    title = slug.capitalize()
    url = fandom_api(action="parse", prop="wikitext", page=title)
    data, error = cached("fandom-class-%s.json" % slug, url, parse_class_page)
    return (dict(data, title=title) if data else None), error


def fandom_subclass(class_name, name):
    data, _ = fandom_class(class_name)
    for sub in (data or {}).get("subclasses", []):
        if sub["name"].lower() == clean(name, 60).lower():
            return {"name": sub["name"], "url": fandom_url(data["title"], sub["name"]), "homebrew": False,
                    "features": sub["features"]}
    return None


def magic_effect(text):
    """The numbers a magic item adds that CharKeep can count."""
    plain = wiki_text(text)
    effect = {}
    m = re.search(r"\+(\d) bonus to (?:AC|Armor Class) and saving throws", plain, re.I)
    if m:
        effect["ac"] = effect["saves"] = int(m.group(1))
    else:
        m = re.search(r"\+(\d) bonus to (?:your )?(?:AC|Armor Class)\b", plain, re.I)
        if m:
            effect["ac"] = int(m.group(1))
        m = re.search(r"\+(\d) bonus to (?:all )?saving throws", plain, re.I)
        if m:
            effect["saves"] = int(m.group(1))
    m = re.search(r"\+(\d) bonus to spell attack rolls( and (?:to )?(?:your |the )?(?:spell )?(?:saving throw |save )DCs?)?", plain, re.I)
    if m:
        effect["spellAttack"] = int(m.group(1))
        if m.group(2):
            effect["spellDc"] = int(m.group(1))
    for ability, n in re.findall(r"your (Strength|Dexterity|Constitution|Intelligence|Wisdom|Charisma) score is (\d{2})", plain, re.I):
        effect.setdefault("score", {})[ABILITY_KEYS[ability.lower()]] = int(n)
    return effect


def parse_magic_item(text):
    page = fandom_page(text)
    if not page or not page["text"]:
        return None
    body = first_version(page["text"])
    m = re.search(r"''([^'\n]{3,160}?(?:common|uncommon|rare|legendary|artifact|varies)[^'\n]{0,80}?)''", body, re.I)
    kind = clean(wiki_text(m.group(1)), 120).rstrip(".") if m else ""
    rarity = next((r for r in reversed(RARITIES) if r in page["categories"]), "")
    if "Magic Items" not in page["categories"] and not kind:
        return None
    return {"name": page["title"], "type": kind, "rarity": rarity,
            "attunement": "Attunement" in page["categories"] or "requires attunement" in kind.lower(),
            "effect": magic_effect(body), "url": fandom_url(page["title"])}


def category_titles(category, limit=4000):
    """Every page in a category, five hundred a request."""
    titles, more = [], {}
    while len(titles) < limit:
        url = fandom_api(action="query", list="categorymembers", cmtitle="Category:" + category,
                         cmlimit="500", cmnamespace="0", **more)
        data = json.loads(fetch_page(url))
        titles += [clean(m.get("title"), 100) for m in data.get("query", {}).get("categorymembers", [])]
        cont = data.get("continue", {}).get("cmcontinue")
        if not cont:
            break
        more = {"cmcontinue": cont}
    return titles


def fandom_items():
    """The wiki's magic items by name, and whether each needs attunement."""
    def produce():
        names = category_titles("Magic Items")
        attune = set(category_titles("Attunement"))
        return [{"name": n, "attunement": n in attune} for n in names if n] or None
    return cached("fandom-magic-items.json", "", None, produce)


def fandom_item(name):
    url = fandom_api(action="parse", prop="wikitext|categories", redirects="1", page=clean(name, 100))
    data, error = cached(cache_name("fandom-item", url), url, parse_magic_item)
    return (data, "") if data else (None, error or "no-such-page")


# ---------------------------------------------------------------- catalogs
#
# Every species, background and magic item the sources list, to search
# rather than know by name: the D&D 5e Wiki on Fandom (the 2014 books),
# dnd2024.wikidot.com (the 2024 books, by setting or rarity) and Open5e
# (api.open5e.com: the SRDs and openly licensed books, as JSON). A list keeps
# names only; picking an entry reads it from where it was listed.

OPEN5E = "https://api.open5e.com/v2/"
OPEN5E_KINDS = {"species": "species", "background": "backgrounds", "items": "magicitems"}
WIKIDOT_2024 = "https://dnd2024.wikidot.com/"
WIKIDOT_KINDS = {"species": "species", "background": "background", "items": "magic-item"}
FANDOM_CATEGORIES = {"species": "Races", "background": "Backgrounds"}
REF = {"fandom": re.compile(r"^[^\x00-\x1f<>\[\]{}|#]{1,100}$"),
       "wikidot": re.compile(r"^[a-z0-9-]{1,80}$"),
       "open5e": re.compile(r"^[a-z0-9_-]{1,100}$")}


def open5e_list(kind, rules):
    """Open5e's entries for the rules, a thousand a request."""
    def produce():
        found, page = [], 1
        while page <= 6:
            url = OPEN5E + "%s/?%s" % (OPEN5E_KINDS[kind], urllib.parse.urlencode(
                {"limit": 1000, "page": page, "document__gamesystem__key": "5e-" + rules,
                 "fields": "key,name,document,rarity,requires_attunement,category,is_subspecies,subspecies_of"}))
            data = json.loads(fetch_page(url))
            for r in data.get("results") or []:
                if not isinstance(r, dict) or not REF["open5e"].match(str(r.get("key", ""))):
                    continue
                doc = r.get("document") if isinstance(r.get("document"), dict) else {}
                entry = {"name": clean(r.get("name"), 80), "from": "open5e", "ref": r["key"],
                         "group": clean(doc.get("display_name") or doc.get("name"), 60)}
                if kind == "items":
                    rarity = r.get("rarity") if isinstance(r.get("rarity"), dict) else {}
                    category = r.get("category") if isinstance(r.get("category"), dict) else {}
                    entry["rarity"] = clean(rarity.get("name"), 20)
                    entry["type"] = clean(category.get("name"), 40)
                    entry["attunement"] = r.get("requires_attunement") is True
                if entry["name"]:
                    found.append(entry)
            if not data.get("next"):
                break
            page += 1
        return found or None
    return cached("open5e-%s-%s.json" % (kind, rules), "", None, produce)


# Monsters for the initiative tracker: every creature Open5e has for the
# rules, with what a fight needs (armour class, hit points and their dice,
# initiative bonus) inline, so picking one needs no second request.
HIT_DICE = re.compile(r"^\d{1,3}d\d{1,3}(\s*[+-]\s*\d{1,4})?$")


def parse_creature(r):
    if not isinstance(r, dict) or not REF["open5e"].match(str(r.get("key", ""))):
        return None
    name = clean(r.get("name"), 80)
    def number(key, low, high):
        v = r.get(key)
        return v if isinstance(v, int) and not isinstance(v, bool) and low <= v <= high else None
    ac, hp, init = number("armor_class", 0, 50), number("hit_points", 1, 5000), number("initiative_bonus", -10, 30)
    if not name or ac is None or hp is None:
        return None
    doc = r.get("document") if isinstance(r.get("document"), dict) else {}
    kind = r.get("type") if isinstance(r.get("type"), dict) else {}
    dice = re.sub(r"\s+", "", clean(r.get("hit_dice"), 20))
    entry = {"name": name, "ref": r["key"], "group": clean(doc.get("display_name") or doc.get("name"), 60),
             "type": clean(kind.get("name"), 30), "ac": ac, "hp": hp, "init": init if init is not None else 0}
    if HIT_DICE.match(dice):
        entry["dice"] = dice
    xp = number("experience_points", 0, 200000)
    if xp is not None:
        entry["xp"] = xp
    return entry


def monsters(rules):
    def produce():
        found, page = [], 1
        while page <= 6:
            url = OPEN5E + "creatures/?" + urllib.parse.urlencode(
                {"limit": 1000, "page": page, "document__gamesystem__key": "5e-" + rules,
                 "fields": "key,name,document,type,armor_class,hit_points,hit_dice,initiative_bonus,experience_points"})
            data = json.loads(fetch_page(url))
            found += [e for e in map(parse_creature, data.get("results") or []) if e]
            if not data.get("next"):
                break
            page += 1
        return sorted(found, key=lambda e: (e["name"].lower(), e["group"])) or None
    return cached("open5e-creatures-%s.json" % rules, "", None, produce)


STAT_ABILITIES = [("str", "strength"), ("dex", "dexterity"), ("con", "constitution"),
                  ("int", "intelligence"), ("wis", "wisdom"), ("cha", "charisma")]
ACTION_KINDS = {"ACTION": "action", "BONUS_ACTION": "bonus", "REACTION": "reaction", "LEGENDARY_ACTION": "legendary",
                "LAIR_ACTION": "lair", "MYTHIC_ACTION": "mythic"}
DAMAGE_RE = re.compile(r"\(\s*(\d{1,2}d\d{1,3}(?:\s*[+\u2212-]\s*\d{1,3})?)\s*\)\s*([A-Za-z]{3,12})")
SAVE_RE = re.compile(r"\bDC\s*(\d{1,2})\s+(Strength|Dexterity|Constitution|Intelligence|Wisdom|Charisma)\b", re.I)
HIT_RE = re.compile(r"(?:Attack Roll:\s*|\b)([+\u2212-]\s*\d{1,2})(?:\s*to hit\b|\s*,)", re.I)


def parse_statblock(r):
    """A creature's whole stat block from Open5e, cut to what a DM reads at
    the table: its numbers, saves and skills, defences, traits, and each
    action with the attack roll, damage and save it names."""
    base = parse_creature(r)
    if not base:
        return None
    def num(v, low, high):
        return v if isinstance(v, (int, float)) and not isinstance(v, bool) and low <= v <= high else None
    def obj(key):
        v = r.get(key)
        return v if isinstance(v, dict) else {}
    scores, mods = obj("ability_scores"), obj("modifiers")
    abilities, saves = {}, {}
    saved = obj("saving_throws_all") or obj("saving_throws")
    for short, long in STAT_ABILITIES:
        score = num(scores.get(long), 1, 30)
        mod = num(mods.get(long), -5, 10)
        if mod is None and score is not None:
            mod = (score - 10) // 2
        if score is not None:
            abilities[short] = {"score": int(score), "mod": int(mod)}
        save = num(saved.get(long), -10, 30)
        saves[short] = int(save) if save is not None else (int(mod) if mod is not None else 0)
    skills = {}
    for name, bonus in list(obj("skill_bonuses").items())[:20]:
        key = SKILL_NAMES.get(str(name).replace("_", " ").lower())
        if key and num(bonus, -10, 30) is not None:
            skills[key] = int(bonus)
    # "speed" is the stat block's own; "speed_all" adds the climbing and
    # swimming anyone can do at half speed.
    speed = obj("speed") or obj("speed_all")
    moves = []
    for kind in ("walk", "burrow", "climb", "fly", "swim"):
        feet = num(speed.get(kind), 1, 1000)
        if feet:
            moves.append(("%d ft." if kind == "walk" else kind + " %d ft.") % feet)
    senses = []
    for kind in ("blindsight", "darkvision", "tremorsense", "truesight"):
        feet = num(r.get(kind + "_range"), 1, 1000)
        if feet:
            senses.append("%s %d ft." % (kind.capitalize(), feet))
    passive = num(r.get("passive_perception"), 0, 50)
    defences = obj("resistances_and_immunities")
    def shown(key):
        return clean(defences.get(key + "_display"), 200)
    languages = obj("languages")
    cr = num(r.get("challenge_rating"), 0, 30)
    size = obj("size")
    block = dict(base)
    block.update({
        "size": clean(size.get("name"), 20), "alignment": clean(r.get("alignment"), 40),
        "acDetail": clean(r.get("armor_detail"), 60), "speed": ", ".join(moves),
        "abilities": abilities, "saves": saves, "skills": skills,
        "senses": ", ".join(senses), "passive": int(passive) if passive is not None else None,
        "languages": clean(languages.get("as_string"), 160),
        "cr": ("1/8" if cr == 0.125 else "1/4" if cr == 0.25 else "1/2" if cr == 0.5 else str(int(cr))) if cr is not None else "",
        "immune": shown("damage_immunities"), "resist": shown("damage_resistances"),
        "vulnerable": shown("damage_vulnerabilities"), "conditionImmune": shown("condition_immunities"),
        "traits": [], "actions": []})
    for t in (r.get("traits") or [])[:20]:
        if isinstance(t, dict) and clean(t.get("name"), 60):
            block["traits"].append({"name": clean(t.get("name"), 60), "text": clean(t.get("desc"), 1200)})
    actions = [a for a in (r.get("actions") or [])[:40] if isinstance(a, dict) and clean(a.get("name"), 60)]
    order = list(ACTION_KINDS.values())
    for a in actions:
        text = clean(a.get("desc"), 1500)
        entry = {"name": clean(a.get("name"), 60), "kind": ACTION_KINDS.get(a.get("action_type"), "action"), "text": text}
        limits = a.get("usage_limits") if isinstance(a.get("usage_limits"), dict) else {}
        param = num(limits.get("param"), 1, 20)
        if limits.get("type") == "RECHARGE_ON_ROLL" and param:
            entry["usage"] = "Recharge %d\u20136" % param if param < 6 else "Recharge 6"
        elif limits.get("type") == "PER_DAY" and param:
            entry["usage"] = "%d/Day" % param
        cost = num(a.get("legendary_action_cost"), 1, 5)
        if cost and cost > 1:
            entry["usage"] = "Costs %d Actions" % cost
        attacks = [x for x in (a.get("attacks") or []) if isinstance(x, dict)]
        hit = num(attacks[0].get("to_hit_mod"), -10, 30) if attacks else None
        if hit is None:
            m = HIT_RE.search(text)
            if m and ("attack" in text.lower()[:40]):
                hit = int(m.group(1).replace("\u2212", "-").replace(" ", ""))
        if hit is not None:
            entry["hit"] = int(hit)
        m = DAMAGE_RE.search(text)
        if m:
            entry["damage"] = re.sub(r"\s+", "", m.group(1)).replace("\u2212", "-")
            entry["damageType"] = m.group(2).lower()
        m = SAVE_RE.search(text)
        if m:
            entry["save"] = {"dc": int(m.group(1)), "ability": m.group(2)[:3].lower()}
        place = num(a.get("order_in_statblock"), 0, 100)
        block["actions"].append((order.index(entry["kind"]), place if place is not None else 100, entry))
    block["actions"] = [e for _, _, e in sorted(block["actions"], key=lambda t: (t[0], t[1]))]
    return block


def creature(ref):
    """One creature's stat block from Open5e, kept in the cache."""
    if not REF["open5e"].match(ref or ""):
        return None, "not-found"
    return cached("open5e-creature-%s.json" % ref, OPEN5E + "creatures/%s/" % ref,
                  lambda text: parse_statblock(json.loads(text)))


def parse_wikidot_index(text, kind):
    """A dnd2024.wikidot.com index page's entries, each with the tab it sits
    under: a setting for species and backgrounds, a rarity for items."""
    prefix = WIKIDOT_KINDS[kind]
    tabs = [clean(html.unescape(t), 40) for t in re.findall(r'<li[^>]*><a href="javascript:;"><em>([^<]{1,40})</em>', text)]
    blocks = re.split(r'<div id="wiki-tab-0-(\d+)"', text)
    found, seen = [], set()
    for i in range(1, len(blocks) - 1, 2):
        group = tabs[int(blocks[i])] if int(blocks[i]) < len(tabs) else ""
        for slug, name in re.findall(r'<a href="/%s:([a-z0-9-]{1,80})"[^>]*>([^<]{1,80})</a>' % re.escape(prefix), blocks[i + 1]):
            # Pages about the items rather than items: how they're made,
            # sorted by source or type.
            if slug in seen or slug in ("all", "sources", "type", "crafting", "consumable", "rarity"):
                continue
            seen.add(slug)
            entry = {"name": clean(html.unescape(name), 80), "from": "wikidot", "ref": slug, "group": group}
            if kind == "items" and group in RARITIES:
                entry["rarity"] = group
            found.append(entry)
    return found or None


def wiki_list(kind, rules):
    """The wiki's entries for the rules: wikidot's index for 2024, Fandom's
    category for the 2014 books (and, for items, for both)."""
    if rules == "2024":
        url = WIKIDOT_2024 + "%s:all" % WIKIDOT_KINDS[kind]
        found, error = cached("wikidot-%s-index.json" % kind, url, lambda text: parse_wikidot_index(text, kind))
        if kind != "items":
            return found, error
        more, _ = fandom_list("items")
        return (found or []) + (more or []), error if not found else ""
    return fandom_list(kind)


def fandom_list(kind):
    if kind == "items":
        items, error = fandom_items()
        return [{"name": i["name"], "from": "fandom", "ref": i["name"], "group": "D&D 5e Wiki",
                 "attunement": i.get("attunement", False)} for i in items or []], error

    def produce():
        titles = category_titles(FANDOM_CATEGORIES[kind], 1500)
        strip = r"\s*\((Race|Species|Background)\)\s*$"
        return [{"name": clean(re.sub(strip, "", t), 80), "from": "fandom", "ref": t, "group": "D&D 5e Wiki"}
                for t in titles if t] or None
    return cached("fandom-%s-list.json" % kind, "", None, produce)


def catalog(kind, rules):
    """Every entry the sources have for the rules, each name once a source.
    Returns (entries, error): an error only when no source answered."""
    found, errors = [], []
    for source in (wiki_list, open5e_list):
        entries, error = source(kind, rules)
        found += entries or []
        if error and not entries:
            errors.append(error)
    found.sort(key=lambda e: (e["name"].lower(), e["from"]))
    return found[:6000], ("" if found else (errors[0] if errors else "wiki-unavailable"))


def wikidot_content(text):
    """The page's own content: from its first paragraph to its tags."""
    m = re.search(r'<div id="page-content">(.*?)(?:<div class="page-tags">|$)', text, re.S)
    body = m.group(1) if m else ""
    return re.sub(r"<script.*?</script>", "", body, flags=re.S)


def html_plain(body):
    text = re.sub(r"<(?:/p|br\s*/?|/li|/h\d|/tr)>", "\n", body)
    text = html.unescape(re.sub(r"<[^>]+>", "", text))
    return "\n".join(clean(line, 2000) for line in text.splitlines() if line.strip())


def wikidot_source(plain):
    m = re.search(r"^Source:\s*(.+)$", plain, re.M)
    return clean(m.group(1), 60) if m else ""


def parse_wikidot_species(text, slug):
    body = wikidot_content(text)
    plain = html_plain(body)
    if not re.search(r"^Speed:", plain, re.M):
        return None
    # A trait opens its paragraph with its name in bold. Once a paragraph
    # without a name ends a line in a colon ("Here are the transformation
    # options:"), bold names that follow are options within a trait, not
    # traits of their own. (A trait's own list of options is in that trait's
    # paragraph, or a list under it.)
    terms, options = [], False
    for paragraph in re.findall(r"<p>(.*?)</p>", body, re.S):
        m = re.match(r"\s*<strong>([^<]{1,60}?)\.?</strong>", paragraph)
        if m and not options and not m.group(1).endswith(":"):
            terms.append((clean(html.unescape(m.group(1)), 60), ""))
        if not m and any(line.rstrip().endswith(":") for line in html_plain(paragraph).splitlines()):
            options = True
    species = {"name": title_of(text) or slug.replace("-", " ").title(), "traits": [], "skills": [], "weapons": [],
               "armor": [], "url": WIKIDOT_2024 + "species:" + slug, "source": wikidot_source(plain)}
    species = species_facts(species, terms, plain)
    m = re.search(r"^Size:\s*(.*)$", plain, re.M)
    sizes = re.findall(r"\b(Tiny|Small|Medium|Large)\b", m.group(1) if m else "")
    species["size"] = "Medium" if "Medium" in sizes or not sizes else sizes[0]
    species["flexible"] = True   # the 2024 rules put the increases on the background
    return species


def parse_wikidot_background(text, slug):
    plain = html_plain(wikidot_content(text))
    found = background_facts(title_of(text) or slug.replace("-", " ").title(), plain, WIKIDOT_2024 + "background:" + slug)
    if found:
        found["source"] = wikidot_source(plain)
    return found


def parse_wikidot_item(text, slug):
    body = wikidot_content(text)
    plain = html_plain(body)
    m = re.search(r"<p>\s*<em>([^<]{3,160})</em>\s*</p>", body)
    kind = clean(html.unescape(m.group(1)), 120) if m else ""
    if not kind:
        return None
    rarity = next((r for r in reversed(RARITIES) if r.lower() in kind.lower()), "")
    return {"name": title_of(text) or slug.replace("-", " ").title(), "type": kind, "rarity": rarity,
            "attunement": "attunement" in kind.lower(), "effect": magic_effect(plain),
            "url": WIKIDOT_2024 + "magic-item:" + slug, "source": wikidot_source(plain)}


def title_of(text):
    m = re.search(r'<div class="page-title page-header"><span>([^<]{1,80})</span>', text)
    return clean(html.unescape(m.group(1)), 80) if m else ""


def open5e_entry(kind, key):
    url = OPEN5E + "%s/%s/" % (OPEN5E_KINDS[kind], key)
    return cached(cache_name("open5e-" + kind, url), url, lambda text: parse_open5e(kind, json.loads(text)))


def parse_open5e(kind, data):
    if not isinstance(data, dict) or not clean(data.get("name"), 80):
        return None
    name = clean(data.get("name"), 80)
    doc = data.get("document") if isinstance(data.get("document"), dict) else {}
    source = clean(doc.get("display_name") or doc.get("name"), 60)
    url = "https://open5e.com/"
    if kind == "species":
        traits = [t for t in data.get("traits") or [] if isinstance(t, dict)][:30]
        terms = [(clean(t.get("name"), 60), clean(t.get("desc"), 2000)) for t in traits if clean(t.get("name"), 60)]
        plain = "\n".join("%s. %s" % (n, b) for n, b in terms)
        for n, b in terms:
            if n.lower() == "speed" and re.match(r"\d{2,3}", b):
                plain = "Speed: %s\n" % b + plain
        species = {"name": name, "traits": [], "skills": [], "weapons": [], "armor": [], "url": url, "source": source}
        species = species_facts(species, terms, plain)
        if (doc.get("gamesystem") or {}).get("key") == "5e-2024":
            species["flexible"] = True
        return species
    if kind == "background":
        benefits = [b for b in data.get("benefits") or [] if isinstance(b, dict)][:20]
        plain = "\n".join("%s: %s" % (clean(b.get("name"), 60), clean(re.sub(r"[*_]", "", str(b.get("desc") or "")), 600))
                          for b in benefits)
        found = background_facts(name, plain, url)
        if found:
            found["source"] = source
        return found
    rarity = data.get("rarity") if isinstance(data.get("rarity"), dict) else {}
    category = data.get("category") if isinstance(data.get("category"), dict) else {}
    kind_text = clean(category.get("name"), 40)
    if data.get("requires_attunement") is True:
        kind_text += " (requires attunement)"
    return {"name": name, "type": kind_text, "rarity": clean(rarity.get("name"), 20),
            "attunement": data.get("requires_attunement") is True,
            "effect": magic_effect(clean(data.get("desc"), 4000)), "url": url, "source": source}


def entry(kind, source, ref):
    """One species, background or magic item, read from where it was listed.
    Returns (data, error)."""
    if source not in REF or not REF[source].match(ref or ""):
        return None, "no-such-page"
    if source == "fandom":
        found, error = fandom_item(ref) if kind == "items" else wiki_lookup(kind, ref, exact=True)
    elif source == "wikidot":
        url = WIKIDOT_2024 + "%s:%s" % (WIKIDOT_KINDS[kind], ref)
        parse = {"species": parse_wikidot_species, "background": parse_wikidot_background, "items": parse_wikidot_item}[kind]
        found, error = cached(cache_name("wikidot-" + kind, url), url, lambda text: parse(text, ref) or {"missing": True})
    else:
        found, error = open5e_entry(kind, ref)
    if not found or found.get("missing"):
        return None, error or "no-such-page"
    return found, ""


# ---------------------------------------------------------------- level-ups

def make_plan(fields, class_name, rules, level_from, level_to):
    slug = class_slug(class_name)
    roles = find_roles(fields)
    con_mod = parse_int(fields[roles["conMod"]].value) if "conMod" in roles else None
    hit_die = HIT_DIE.get(slug)
    gained = max(0, level_to - level_from)
    text = "\n".join(f.value for f in fields.values() if f.kind == "/Tx")
    extra = [(n, why) for pattern, n, why in HP_PER_LEVEL if pattern.search(text)]
    extra_per_level = sum(n for n, _ in extra)

    plan = {
        "rules": rules, "className": class_name, "from": level_from, "to": level_to,
        "hitDie": hit_die, "conMod": con_mod if con_mod is not None else 0,
        "conKnown": con_mod is not None,
        "profFrom": prof_bonus(level_from), "profTo": prof_bonus(level_to),
        "levels": [], "slots": None, "reminders": [], "url": "", "wiki": "",
        "hpExtraPerLevel": extra_per_level, "hpExtraFrom": [why for _, why in extra],
        "subclassLevel": 0, "spellList": slug if slug in SPELL_CLASSES.get(rules, ()) else "", "spellMax": 0,
        "abilities": {a: v for a, v in ability_scores(fields).items()},
    }
    if hit_die:
        bonus = plan["conMod"] + extra_per_level
        per_level = max(1, hit_die // 2 + 1 + bonus)
        plan["hpAverage"] = per_level * gained
        plan["hpRoll"] = "%dd%d%s" % (gained, hit_die,
                                      ("+%d" % (bonus * gained)) if bonus > 0
                                      else ("-%d" % (-bonus * gained)) if bonus < 0 else "")
    if plan["profTo"] > plan["profFrom"]:
        plan["reminders"].append({"kind": "prof", "from": plan["profFrom"], "to": plan["profTo"]})

    table, url, error = class_table(rules, slug) if gained else (None, "", "")
    plan["url"] = url
    plan["wiki"] = error
    if not table:
        return plan

    rows = table["levels"]
    header = table["header"]
    feature_col = next((h for h in header if "feature" in h.lower()), None)
    skip = {"level", "proficiency bonus"} | ({feature_col.lower()} if feature_col else set())
    # The level a subclass is chosen at, so one picked late still counts.
    plan["subclassLevel"] = next((n for n in range(1, 21) if SUBCLASS_FEATURES.search(rows.get(str(n), {}).get(feature_col, ""))), 0)
    for level in range(level_from + 1, level_to + 1):
        row, before = rows.get(str(level), {}), rows.get(str(level - 1), {})
        names = [clean(n, 80) for n in re.split(r",\s*", row.get(feature_col, "")) if n.strip() and n.strip() != "-"]
        changes = []
        for col in header:
            if col.lower() in skip or col in SLOT_COLUMNS:
                continue
            if row.get(col, "") != before.get(col, ""):
                changes.append({"name": clean(col, 40), "from": clean(before.get(col, ""), 20), "to": clean(row.get(col, ""), 20)})
        plan["levels"].append({"level": level, "features": names[:12], "changes": changes[:8]})
        joined = " ".join(names)
        if "ability score improvement" in joined.lower():
            plan["reminders"].append({"kind": "asi", "level": level})
        if SUBCLASS_FEATURES.search(joined):
            plan["reminders"].append({"kind": "subclass", "level": level})
        if "epic boon" in joined.lower():
            plan["reminders"].append({"kind": "boon", "level": level})
        for change in changes:
            if SPELL_COLUMNS.search(change["name"]):
                plan["reminders"].append({"kind": "spells", "level": level, "name": change["name"],
                                          "from": change["from"], "to": change["to"]})

    last = rows.get(str(level_to), {})
    if any(col in header for col in SLOT_COLUMNS):
        plan["slots"] = [parse_int(last.get(col, "")) or 0 for col in SLOT_COLUMNS]
        plan["spellMax"] = max([i + 1 for i, n in enumerate(plan["slots"]) if n] or [0])
    # A warlock's pact slots are one column: "Slot Level" reads "3rd".
    slot_level = next((h for h in header if h.lower() == "slot level"), None)
    if slot_level:
        m = re.match(r"^(\d)", last.get(slot_level, ""))
        plan["spellMax"] = int(m.group(1)) if m else 0
    return plan


def level_up_values(fields, plan, hp_gain, values=None, choices=None):
    """The field values a level-up changes, and notes on what it left alone.
    Adds to `values`, so the effects of a choice made with it stack."""
    roles = find_roles(fields)
    values = {} if values is None else values
    notes = []
    delta = plan["profTo"] - plan["profFrom"]
    half = plan["profTo"] // 2 - plan["profFrom"] // 2

    def bump(field, amount, sign):
        n = parse_int(values.get(field.name, field.value))
        if n is None or amount == 0:
            return
        values[field.name] = signed(n + amount) if sign else str(n + amount)

    if hp_gain and "maxHp" in roles:
        n = parse_int(values.get(roles["maxHp"], fields[roles["maxHp"]].value))
        if n is not None:
            values[roles["maxHp"]] = str(n + hp_gain)
        else:
            notes.append("hp")

    if plan["hitDie"] and "hdTotal" in roles:
        current = fields[roles["hdTotal"]].value
        if current == "" or re.match(r"^\d+\s*d\s*\d+$", current):
            values[roles["hdTotal"]] = "%dd%d" % (plan["to"], plan["hitDie"])

    if delta:
        skill_prof = {}
        for f in fields.values():
            n = norm(f.name)
            if n.startswith("st") and n[2:] in SAVES:
                bump(f, delta * proficiency_of(fields, f), True)
            elif n in SKILLS:
                level = proficiency_of(fields, f)
                skill_prof[n] = level
                bump(f, half if level == 0.5 else int(delta * level), True)
        for f in fields.values():
            n = norm(f.name)
            if n in PASSIVES:
                level = skill_prof.get(PASSIVES[n], 0)
                bump(f, half if level == 0.5 else int(delta * level), False)
            elif re.match(r"^spellsavedc\d*$", n):
                bump(f, delta, False)
            elif re.match(r"^spellatkbonus\d*$", n) or re.match(r"^wpn\d*atkbonus$", n):
                bump(f, delta, True)

    if plan["slots"] is not None:
        slot_fields = {}
        for f in fields.values():
            m = re.match(r"^slotstotal(\d+)$", norm(f.name))
            if m and 19 <= int(m.group(1)) <= 27:
                slot_fields[int(m.group(1)) - 18] = f.name
        if slot_fields:
            for spell_level, name in slot_fields.items():
                count = plan["slots"][spell_level - 1]
                values[name] = str(count) if count else ""
        elif any(plan["slots"]):
            notes.append("slots")

    choices = choices or {}
    if choices.get("asi"):
        notes += ability_values(fields, plan, choices["asi"], values)
    notes += skill_values(fields, plan, choices.get("skills") or [], values)
    feat = (choices.get("feat") or {}).get("name", "")
    tough = {"Tough": 2}.get(feat, 0)
    if tough and "maxHp" in roles:
        # Tough counts every level, the ones before it too.
        n = parse_int(values.get(roles["maxHp"], fields[roles["maxHp"]].value))
        if n is not None:
            values[roles["maxHp"]] = str(n + tough * plan["to"])
    if choices.get("spells"):
        notes += spell_values(fields, choices["spells"], values, plan["className"])

    block = feature_block(plan, choices)
    if block:
        target = features_field(fields)
        if target:
            current = fields[target].value
            values[target] = (current + "\n\n" + block) if current else block
        else:
            notes.append("features")
    return values, notes


def feature_block(plan, choices=None):
    choices = choices or {}
    subclass = choices.get("subclass") or {}
    lines = []
    for level in range(plan["from"] + 1, plan["to"] + 1):
        entry = next((e for e in plan["levels"] if e["level"] == level), {"features": [], "changes": []})
        gained = [f["name"] for f in subclass.get("features", []) if f.get("level") == level]
        if not entry["features"] and not gained and level != plan["to"]:
            continue
        lines.append("=== LEVEL %d %s (%s rules) ===" % (level, plan["className"].upper(), plan["rules"]))
        lines += ["* " + name for name in entry["features"]]
        lines += ["* %s: %s" % (subclass.get("name", ""), name) for name in gained]
        if entry["changes"]:
            lines.append(" · ".join("%s: %s" % (c["name"], c["to"]) for c in entry["changes"]))
    if subclass.get("name") and subclass.get("new"):
        lines.append("Subclass: %s" % subclass["name"])
    if choices.get("asi") and not (choices.get("feat") or {}).get("name"):
        lines.append("Ability Score Improvement: " + ", ".join(
            "%s +%d" % (ABILITY_NAMES[a], n) for a, n in choices["asi"].items()))
    if (choices.get("feat") or {}).get("name"):
        bonus = ", ".join("%s +%d" % (ABILITY_NAMES[a], n) for a, n in (choices.get("asi") or {}).items())
        lines.append("Feat: %s%s" % (choices["feat"]["name"], " (%s)" % bonus if bonus else ""))
    if choices.get("spells"):
        lines.append("Spells learned: " + ", ".join(sp["name"] for sp in choices["spells"]))
    # In D&D Beyond's own form, so the sheet reads back with them.
    masteries = [m for m in choices.get("masteries") or []
                 if isinstance(m, dict) and clean(m.get("weapon"), 40) and str(m.get("mastery", "")).lower() in
                 (x.lower() for x in MASTERIES)]
    if masteries:
        lines.append("Weapon Mastery:")
        lines += ["| %s (%s) •" % (clean(m["weapon"], 40), next(x for x in MASTERIES if x.lower() == m["mastery"].lower()))
                  for m in masteries]
    if plan["slots"] is not None and any(plan["slots"]):
        lines.append("Spell slots: " + " / ".join(str(n) for n in plan["slots"] if n))
    links = [plan["url"], subclass.get("url", ""), (choices.get("feat") or {}).get("url", "")]
    lines += [link for link in links if link]
    return "\n".join(lines) if len(lines) > 0 else ""


# ---------------------------------------------------------------- choices

def ability_scores(fields):
    """Each ability's score and modifier on the sheet."""
    by_norm = {}
    for f in fields.values():
        by_norm.setdefault(norm(f.name), f)
    scores = {}
    for a in ABILITIES:
        score = parse_int(by_norm[a].value) if a in by_norm else None
        if score is not None:
            scores[a] = score
    return scores


def ability_values(fields, plan, increases, values):
    """Raise ability scores and carry each new modifier into the saves,
    skills, passives, initiative, spellcasting, weapons and hit points that
    use it. Returns notes on what it could not decide for the player."""
    notes = []
    by_norm = {}
    for f in fields.values():
        by_norm.setdefault(norm(f.name), f)

    def now(field):
        return values.get(field.name, field.value)

    def bump(field, amount, sign=True):
        n = parse_int(now(field))
        if n is not None and amount:
            values[field.name] = signed(n + amount) if sign else str(n + amount)

    old_mod, changed = {}, {}
    for a in ABILITIES:
        score = parse_int(by_norm[a].value) if a in by_norm else None
        old_mod[a] = (score - 10) // 2 if score is not None else None
        n = increases.get(a, 0)
        if not n:
            continue
        if score is None:
            notes.append("ability-" + a)
            continue
        new = min(20, score + n)
        values[by_norm[a].name] = str(new)
        delta = (new - 10) // 2 - old_mod[a]
        if a + "mod" in by_norm:
            values[by_norm[a + "mod"].name] = signed((new - 10) // 2)
        if delta:
            changed[a] = delta

    for f in fields.values():
        n = norm(f.name)
        if n.startswith("st") and n[2:] in SAVES:
            bump(f, changed.get(ABILITIES[SAVES.index(n[2:])], 0))
        elif n in SKILL_ABILITY:
            bump(f, changed.get(SKILL_ABILITY[n], 0))
        elif n in PASSIVES:
            bump(f, changed.get(SKILL_ABILITY[PASSIVES[n]], 0), False)
        elif n in ("init", "initiative"):
            bump(f, changed.get("dex", 0))

    # Spellcasting follows the ability named on the sheet.
    casting = next((f.value for f in fields.values() if norm(f.name).startswith("spellcastingability") and f.value), "")
    cast = next((a for a in ABILITIES if casting.lower().startswith(a)), None)
    if cast and changed.get(cast):
        for f in fields.values():
            if re.match(r"^spellsavedc\d*$", norm(f.name)):
                bump(f, changed[cast], False)
            elif re.match(r"^spellatkbonus\d*$", norm(f.name)):
                bump(f, changed[cast])

    # A weapon follows Strength or Dexterity: the one whose modifier and the
    # old proficiency bonus add up to its attack bonus. When both do, it's the
    # player's call.
    if changed.get("str") or changed.get("dex"):
        for f in fields.values():
            m = re.match(r"^wpn(\d*)atkbonus$", norm(f.name))
            if not m:
                continue
            atk = parse_int(f.value)
            if atk is None:
                continue
            uses = [a for a in ("str", "dex") if old_mod[a] is not None and old_mod[a] + plan["profFrom"] == atk]
            if len(uses) != 1:
                if any(changed.get(a) for a in ("str", "dex")):
                    # The first weapon's name field has no number.
                    name = by_norm.get("wpnname%s" % m.group(1)) or (by_norm.get("wpnname") if m.group(1) in ("", "1") else None)
                    notes.append("weapon:" + (name.value if name else "?"))
                continue
            delta = changed.get(uses[0], 0)
            if not delta:
                continue
            bump(f, delta)
            damage = by_norm.get("wpn%sdamage" % m.group(1))
            if damage:
                dm = re.match(r"^(\d+d\d+)\s*([+-]\s*\d+)?(.*)$", now(damage))
                if dm and int((dm.group(2) or "+0").replace(" ", "")) == old_mod[uses[0]]:
                    new_mod = old_mod[uses[0]] + delta
                    values[damage.name] = "%s%s%s" % (dm.group(1), signed(new_mod) if new_mod else "", dm.group(3))

    if changed.get("con"):
        roles = find_roles(fields)
        if "maxHp" in roles:
            bump(fields[roles["maxHp"]], changed["con"] * plan["to"], False)
    if changed.get("dex"):
        notes.append("ac")
    return notes


def official_spell_lines(fields):
    """The official sheet's spell lines, by spell level: the lines under each
    level's slot box, cantrips above the first."""
    slots = {}
    for f in fields.values():
        m = re.match(r"^slotstotal(\d+)$", norm(f.name))
        if m and 19 <= int(m.group(1)) <= 27:
            slots[int(m.group(1)) - 18] = f
    groups = {}
    for f in fields.values():
        if not re.match(r"^spells\d+$", norm(f.name)):
            continue
        column = [(lvl, s) for lvl, s in slots.items() if s.page == f.page and abs(s.rect[0] - f.rect[0]) < 40]
        above = [(lvl, s) for lvl, s in column if s.rect[1] > f.rect[1]]
        if above:
            level = min(above, key=lambda t: t[1].rect[1] - f.rect[1])[0]
        elif column:
            level = 0
        else:
            continue
        groups.setdefault(level, []).append(f)
    for lines in groups.values():
        lines.sort(key=lambda f: -f.rect[1])
    return groups


SPELL_TABLE = ["spellname", "prepared", "source", "savehit", "castingtime", "range", "duration",
               "components", "notes", "spellsource"]


def spell_values(fields, spells, values, class_name):
    """Write new spells onto the sheet: on the official sheet's lines for
    their level, or into D&D Beyond's spell table under the level's heading."""
    notes = []
    groups = official_spell_lines(fields)
    if groups:
        for spell in spells:
            lines = groups.get(spell["level"], [])
            if any(values.get(f.name, f.value).lower() == spell["name"].lower() for f in lines):
                continue
            free = next((f for f in lines if not values.get(f.name, f.value)), None)
            if free is None:
                notes.append("spell-full:" + spell["name"])
            else:
                values[free.name] = spell["name"]
        return notes

    cells = {}
    for f in fields.values():
        m = re.match(r"^(%s)(\d+)$" % "|".join(SPELL_TABLE), norm(f.name))
        if m:
            cells[(m.group(1), int(m.group(2)))] = f
    size = 0
    while ("spellname", size) in cells:
        size += 1
    if not size:
        return ["spells"]
    rows = [{c: cells[(c, i)].value if (c, i) in cells else "" for c in SPELL_TABLE} for i in range(size)]

    def heading_level(row):
        m = re.match(r"^=+\s*(.+?)\s*=+$", row["spellname"])
        if not m:
            return None
        if "cantrip" in m.group(1).lower():
            return 0
        d = re.match(r"^(\d)", m.group(1))
        return int(d.group(1)) if d else None

    for spell in sorted(spells, key=lambda sp: sp["level"]):
        if any(r["spellname"].lower() == spell["name"].lower() for r in rows):
            continue
        row = dict.fromkeys(SPELL_TABLE, "")
        row.update({"spellname": spell["name"], "castingtime": spell.get("time", ""), "range": spell.get("range", ""),
                    "duration": spell.get("duration", ""), "components": spell.get("components", ""),
                    "spellsource": class_name})
        at = next((i for i, r in enumerate(rows) if heading_level(r) == spell["level"]), None)
        if at is not None:
            at += 1
            while at < len(rows) and rows[at]["spellname"] and heading_level(rows[at]) is None:
                at += 1
            rows.insert(at, row)
            continue
        later = next((i for i, r in enumerate(rows) if (heading_level(r) or -1) > spell["level"]), None)
        if later is None:
            later = max([i + 1 for i, r in enumerate(rows) if any(r.values())] or [0])
        heading = dict.fromkeys(SPELL_TABLE, "")
        heading["spellname"] = "=== %s ===" % SPELL_LEVEL_NAMES[spell["level"]]
        rows[later:later] = [heading, row]

    while len(rows) > size and not any(rows[-1].values()):
        rows.pop()
    if len(rows) > size:
        return ["spells-full"]
    for i, row in enumerate(rows):
        for c in SPELL_TABLE:
            if (c, i) in cells and cells[(c, i)].value != row[c]:
                values[cells[(c, i)].name] = row[c]
    return notes


def parse_choices(text):
    """The player's choices, checked and cut to size."""
    raw = json.loads(text) if text else {}
    if not isinstance(raw, dict) or len(text or "") > 40000:
        raise ValueError("choices")
    choices = {}
    asi = raw.get("asi") or {}
    if isinstance(asi, dict):
        asi = {a: whole(n, 0, 2) for a, n in asi.items() if a in ABILITIES and whole(n, 0, 2)}
        if sum(asi.values()) > 2:
            raise ValueError("asi")
        if asi:
            choices["asi"] = asi
    feat = raw.get("feat") or {}
    if isinstance(feat, dict) and clean(feat.get("name"), 60):
        choices["feat"] = {"name": clean(feat.get("name"), 60), "url": source_url(feat.get("url", "")) or ""}
    sub = raw.get("subclass") or {}
    if isinstance(sub, dict) and clean(sub.get("name"), 60):
        features = [{"level": whole(f.get("level"), 1, 20), "name": clean(f.get("name"), 80)}
                    for f in (sub.get("features") or [])[:40] if isinstance(f, dict) and clean(f.get("name"), 80)]
        choices["subclass"] = {"name": clean(sub.get("name"), 60), "url": source_url(sub.get("url", "")) or "",
                               "new": sub.get("new") is True, "features": features}
    spells = []
    for sp in (raw.get("spells") or [])[:40]:
        if isinstance(sp, dict) and clean(sp.get("name"), 60):
            spells.append({"name": clean(sp.get("name"), 60), "level": whole(sp.get("level", 0), 0, 9),
                           **{k: clean(sp.get(k, ""), 40) for k in ("time", "range", "duration", "components")}})
    if spells:
        choices["spells"] = spells
    skills = [k for k in (raw.get("skills") or [])[:4] if k in SKILL_KEYS.values()]
    if skills:
        choices["skills"] = skills
    masteries = []
    for m in (raw.get("masteries") or [])[:6]:
        if isinstance(m, dict) and clean(m.get("weapon"), 40):
            mastery = next((x for x in MASTERIES if x.lower() == str(m.get("mastery", "")).lower()), None)
            if mastery:
                masteries.append({"weapon": clean(m.get("weapon"), 40), "mastery": mastery})
    if masteries:
        choices["masteries"] = masteries
    return choices


def features_field(fields):
    """Where new features go: after the last features box with text in it,
    in the next empty one, or the last one when none is empty."""
    boxes = [f for f in fields.values() if re.match(r"^(featurestraits\d*|featuresandtraits|feattraits)$", norm(f.name))]
    if not boxes:
        return None
    boxes.sort(key=lambda f: (f.page, -f.rect[1] // 50, f.rect[0]))
    filled = [i for i, f in enumerate(boxes) if f.value]
    if not filled:
        return boxes[0].name
    last = filled[-1]
    if len(boxes[last].value) < 1200:
        return boxes[last].name
    return boxes[last + 1].name if last + 1 < len(boxes) else boxes[last].name


# ---------------------------------------------------------------- stats

ABILITIES = ["str", "dex", "con", "int", "wis", "cha"]
SKILL_KEYS = {"acrobatics": "acrobatics", "animal": "animalHandling", "animalhandling": "animalHandling",
              "arcana": "arcana", "athletics": "athletics", "deception": "deception",
              "history": "history", "insight": "insight", "intimidation": "intimidation",
              "investigation": "investigation", "medicine": "medicine", "nature": "nature",
              "perception": "perception", "performance": "performance", "persuasion": "persuasion",
              "religion": "religion", "sleightofhand": "sleightOfHand", "stealth": "stealth",
              "survival": "survival"}
CURRENT_HP = ["currenthp", "hpcurrent", "currenthitpoints"]
TEMP_HP = ["temphp", "hptemp", "temporaryhitpoints"]


MASTERIES = ["Cleave", "Graze", "Nick", "Push", "Sap", "Slow", "Topple", "Vex"]
MASTERY_RE = "|".join(MASTERIES)


def split_mastery(name):
    """'Rapier (Vex)' -> ('Rapier', 'Vex'); a name without one -> (name, '')."""
    m = re.match(r"^\s*(.+?)\s*\((%s)\)\s*$" % MASTERY_RE, name or "", re.I)
    if not m:
        return (name or "").strip(), ""
    return m.group(1), next(x for x in MASTERIES if x.lower() == m.group(2).lower())


def masteries_of(fields):
    """The 2024 rules' weapon masteries the sheet names, in order: D&D Beyond
    writes each under Weapon Mastery as '| Shotgun (Push) •' (and again as
    '| Push (Shotgun): Special'), and a hand-filled sheet often names the weapon
    'Rapier (Vex)'. Each weapon once, at most 12."""
    found = []

    def add(weapon, mastery):
        weapon = clean(weapon, 40)
        if not weapon or len(found) >= 12 or weapon.lower() in (w["weapon"].lower() for w in found):
            return
        mastery = next(x for x in MASTERIES if x.lower() == mastery.lower())
        found.append({"weapon": weapon, "mastery": mastery})

    for f in fields.values():
        text = f.value if isinstance(f.value, str) else ""
        if not text or text == "None":
            continue
        n = norm(f.name)
        if re.match(r"^wpnname\d*$", n):
            weapon, mastery = split_mastery(text)
            if mastery:
                add(weapon, mastery)
            continue
        for m in re.finditer(r"^[ \t]*\|[ \t]*([^|\n()]{1,40}?)[ \t]*\((%s)\)[ \t]*(?:•|$)" % MASTERY_RE, text, re.I | re.M):
            add(m.group(1), m.group(2))
        for m in re.finditer(r"^[ \t]*\|[ \t]*(%s)[ \t]*\(([^|\n()]{1,40}?)\)[ \t]*:" % MASTERY_RE, text, re.I | re.M):
            add(m.group(2), m.group(1))
    return found


IGNORES_LOADING = re.compile(r"ignore the loading property (?:of|for) (?:any |all )?firearms?", re.I)


def ignores_loading(fields):
    """Whether a trait on the sheet lets the character ignore the Loading
    property of firearms: a Giff's Firearms Mastery. (It says nothing of
    Reload, which still holds.)"""
    return any(isinstance(f.value, str) and IGNORES_LOADING.search(f.value) for f in fields.values()
               if re.match(r"^(featurestraits\d*|featuresandtraits|feattraits|features\w*|traits\w*|racialtraits\w*)$", norm(f.name)))


CARRY_LARGER = re.compile(r"\b(Hippo|Powerful|Equine|Little Giant) Build\b|one size larger when determining your carrying capacity|"
                          r"count as one size larger[^.]{0,80}carry", re.I)


def carries_larger(fields):
    """Whether a trait on the sheet counts the character as one size larger
    for carrying capacity: a Giff's Hippo Build, a Goliath's or Firbolg's
    Powerful Build, a Centaur's Equine Build."""
    return any(isinstance(f.value, str) and CARRY_LARGER.search(f.value) for f in fields.values()
               if re.match(r"^(featurestraits\d*|featuresandtraits|feattraits|features\w*|traits\w*|racialtraits\w*)$", norm(f.name)))


def stats_of(fields):
    """Everything on the sheet a roll or the HP tracker needs."""
    by_norm = {}
    for f in fields.values():
        by_norm.setdefault(norm(f.name), f)

    def num(*names):
        for n in names:
            if n in by_norm:
                return parse_int(by_norm[n].value)
        return None

    abilities = {}
    for a in ABILITIES:
        score, mod = num(a), num(a + "mod")
        if mod is None and score is not None:
            mod = (score - 10) // 2
        if score is not None or mod is not None:
            abilities[a] = {"score": score, "mod": mod}

    saves, skills = {}, {}
    for f in fields.values():
        n = norm(f.name)
        if n.startswith("st") and n[2:] in SAVES:
            value = parse_int(f.value)
            if value is not None:
                saves[ABILITIES[SAVES.index(n[2:])]] = {"value": value, "prof": proficiency_of(fields, f)}
        elif n in SKILL_KEYS and SKILL_KEYS[n] not in skills:
            value = parse_int(f.value)
            if value is not None:
                skills[SKILL_KEYS[n]] = {"value": value, "prof": proficiency_of(fields, f)}

    weapons = []
    for f in fields.values():
        m = re.match(r"^wpnname(\d*)$", norm(f.name))
        if not m or not f.value or f.value == "None":
            continue
        i = m.group(1) or "1"
        atk = num("wpn%satkbonus" % i)
        damage = by_norm.get("wpn%sdamage" % i)
        name, mastery = split_mastery(clean(f.value, 40))
        notes = by_norm.get("wpnnotes%s" % i)
        weapon = {"index": int(i), "name": name, "atk": atk,
                  "damage": clean(damage.value, 40) if damage and damage.value != "None" else ""}
        if notes is not None and notes.value and notes.value != "None":
            weapon["notes"] = clean(notes.value, 80)
        if mastery:
            weapon["mastery"] = mastery
        weapons.append(weapon)
    weapons.sort(key=lambda w: w["index"])

    spell_atk = next((parse_int(f.value) for f in fields.values()
                      if re.match(r"^spellatkbonus\d*$", norm(f.name)) and parse_int(f.value) is not None), None)
    spell_dc = next((parse_int(f.value) for f in fields.values()
                     if re.match(r"^spellsavedc\d*$", norm(f.name)) and parse_int(f.value) is not None), None)
    passive = num("passive", "passive1")
    speed = by_norm.get("speed")
    roles = find_roles(fields)
    return {
        "abilities": abilities, "saves": saves, "skills": skills, "weapons": weapons[:8],
        "masteries": masteries_of(fields),
        "carryLarger": carries_larger(fields),
        "ignoresLoading": ignores_loading(fields),
        "initiative": num("init", "initiative"), "ac": num("ac", "armorclass"),
        "speed": clean(speed.value, 30) if speed and speed.value != "None" else "",
        "passive": passive, "spellAtk": spell_atk, "spellDc": spell_dc,
        "maxHp": parse_int(fields[roles["maxHp"]].value) if "maxHp" in roles else None,
        "currentHp": num(*CURRENT_HP), "tempHp": num(*TEMP_HP),
    }


def hp_values(fields, current, temp):
    values = {}
    for f in fields.values():
        n = norm(f.name)
        if n in CURRENT_HP and current is not None:
            values[f.name] = str(current)
        elif n in TEMP_HP and temp is not None:
            # D&D Beyond writes "--" for none.
            values[f.name] = str(temp) if temp > 0 else ("--" if "-" in f.value else "")
    return values


# ---------------------------------------------------------------- commands

def cmd_read(path):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    _, fields = opened
    roles = find_roles(fields)
    class_text = fields[roles["classLevel"]].value if "classLevel" in roles else ""
    class_name, level = split_class_level(class_text)
    classes = split_classes(class_text) if "/" in class_text else []
    if len(classes) > 1:
        class_name, level = classes[0]["name"], min(20, sum(c["level"] for c in classes))
    xp_text = fields[roles["xp"]].value if "xp" in roles else ""
    digits = re.sub(r"[^\d]", "", xp_text)
    return out({
        "ok": True,
        "name": clean(fields[roles["name"]].value, 60) if "name" in roles else "",
        "className": clean(class_name, 60),
        "level": level,
        "classes": classes if len(classes) > 1 else [],
        "xp": int(digits[:9]) if digits else 0,
        "milestone": "milestone" in xp_text.lower(),
        "rules": detect_rules(fields),
        "fields": roles,
    })


def base_values(fields, xp, level, class_name):
    roles = find_roles(fields)
    values, skipped = {}, []
    if xp is None:
        skipped.append("xp-milestone")
    elif "xp" in roles:
        values[roles["xp"]] = "{:,}".format(xp)
    else:
        skipped.append("xp")
    # D&D Beyond repeats name and class on every page.
    class_fields = [f.name for f in fields.values() if norm(f.name).rstrip("0123456789") in CANDIDATES["classLevel"]]
    for name in class_fields or ([roles["classLevel"]] if "classLevel" in roles else []):
        current_name, _ = split_class_level(fields[name].value)
        # Several classes come written out, "Fighter 3 / Wizard 2", and are
        # written so; a sheet that has them is never made one class again.
        if class_name and len(split_classes(class_name)) > 1:
            values[name] = class_name
            continue
        if "/" in current_name:
            skipped.append("classLevel-multiclass")
            break
        values[name] = ("%s %d" % (class_name or current_name, level)).strip()
    if not class_fields and "classLevel" not in roles:
        skipped.append("classLevel")
    if "prof" in roles:
        values[roles["prof"]] = "+%d" % prof_bonus(level)
    else:
        skipped.append("prof")
    if xp is not None and "xp" in roles:
        for f in fields.values():
            if norm(f.name).rstrip("0123456789") in CANDIDATES["xp"] and f.name != roles["xp"]:
                values[f.name] = values[roles["xp"]]
    return values, sorted(set(skipped))


def ensure_form(writer):
    """Give a file whose widgets have no form dictionary one, listing them,
    so they can be filled like any other form."""
    from pypdf.generic import ArrayObject, DictionaryObject, NameObject, TextStringObject

    root = writer._root_object
    if "/AcroForm" in root and root["/AcroForm"].get_object().get("/Fields"):
        return
    refs = ArrayObject()
    for page in writer.pages:
        annots = page.get("/Annots")
        annots = annots.get_object() if annots is not None else []
        for ref in annots:
            annot = ref.get_object()
            if annot.get("/Subtype") == "/Widget" and "/T" in annot and "/Parent" not in annot:
                refs.append(ref)
    form = DictionaryObject()
    form[NameObject("/Fields")] = refs
    form[NameObject("/DA")] = TextStringObject("/Helv 0 Tf 0 g")
    root[NameObject("/AcroForm")] = writer._add_object(form)


MULTILINE = 1 << 12
AUTO_SIZE = re.compile(r"(/[A-Za-z0-9_-]+)\s+0(?:\.0+)?\s+Tf")


def prepare_fields(writer, values):
    """Give multi-line boxes CharKeep fills a fixed small font: left at the
    form's automatic size, pypdf draws them in 12 point, and a list or a
    block of features runs out of the box."""
    from pypdf.generic import NameObject, TextStringObject

    form = writer._root_object.get("/AcroForm")
    default_da = str(form.get_object().get("/DA", "/Helv 0 Tf 0 g")) if form is not None else "/Helv 0 Tf 0 g"
    for page in writer.pages:
        for ref in page.get("/Annots") or []:
            annot = ref.get_object()
            parent = annot["/Parent"].get_object() if "/Parent" in annot else None
            name = annot.get("/T") if "/T" in annot else (parent.get("/T") if parent is not None else None)
            if name is None or str(name) not in values:
                continue
            flags = int(annot.get("/Ff", parent.get("/Ff", 0) if parent is not None else 0) or 0)
            kind = annot.get("/FT") or (parent.get("/FT") if parent is not None else None)
            if kind == "/Tx" and flags & MULTILINE:
                da = str(annot.get("/DA") or (parent.get("/DA") if parent is not None else None) or default_da)
                if AUTO_SIZE.search(da):
                    da = AUTO_SIZE.sub(r"\1 7 Tf", da)
                    annot[NameObject("/DA")] = TextStringObject(da)
                size = re.search(r"([\d.]+)\s+Tf", da)
                size = float(size.group(1)) if size else 7.0
                width = float(annot["/Rect"][2]) - float(annot["/Rect"][0])
                values[str(name)] = wrap_text(values[str(name)], width, size)
            elif kind == "/Tx":
                # A one-line box: shrink the type when the text is wider than
                # the box, rather than have the viewer cut it off.
                da = str(annot.get("/DA") or (parent.get("/DA") if parent is not None else None) or default_da)
                size = re.search(r"([\d.]+)\s+Tf", da)
                size = float(size.group(1)) if size else 0.0
                if size <= 0:
                    size = 12.0
                width = float(annot["/Rect"][2]) - float(annot["/Rect"][0]) - 4
                needed = len(str(values[str(name)])) * size * 0.52
                if needed > width and width > 0:
                    smaller = max(6.0, round(size * width / needed, 1))
                    annot[NameObject("/DA")] = TextStringObject(re.sub(r"[\d.]+\s+Tf", "%g Tf" % smaller, da)
                                                               if re.search(r"[\d.]+\s+Tf", da) else da + " /Helv %g Tf" % smaller)


def wrap_text(text, width, size):
    """Break long lines to the box's width, since pypdf draws a multi-line
    box's lines as they are. Helvetica averages about half its size a letter."""
    import textwrap

    columns = max(10, int((width - 4) / (size * 0.5)))
    lines = []
    for line in str(text).split("\n"):
        indent = re.match(r"^\s*", line).group(0)
        lines += textwrap.wrap(line, columns, subsequent_indent=indent, break_long_words=True) or [""]
    return "\n".join(lines)


def tick_boxes(writer, values):
    """Show ticked checkboxes as ticked: pypdf sets their value but leaves the
    box's drawn state, which is what viewers and printers show."""
    from pypdf.generic import NameObject

    for page in writer.pages:
        for ref in page.get("/Annots") or []:
            annot = ref.get_object()
            name = annot.get("/T")
            if name is None or annot.get("/FT") != "/Btn" or str(name) not in values:
                continue
            on = values[str(name)] not in ("", "/Off", "Off")
            states = list(annot.get("/AP", {}).get("/N", {}).keys()) if "/AP" in annot else []
            state = next((st for st in states if st != "/Off"), "/Yes") if on else "/Off"
            annot[NameObject("/V")] = NameObject(state)
            annot[NameObject("/AS")] = NameObject(state)


def fill_writer(writer, values):
    # Older pypdf (5.x, as on the phone) fails on a form without its default
    # resources (/DR): give it an empty one.
    from pypdf.generic import DictionaryObject, NameObject
    form = writer._root_object.get("/AcroForm")
    if form is not None:
        form = form.get_object()
        if form.get("/DR") is None:
            form[NameObject("/DR")] = DictionaryObject()
    prepare_fields(writer, values)
    for page in writer.pages:
        if page.get("/Annots"):
            writer.update_page_form_field_values(page, values, auto_regenerate=False)
    tick_boxes(writer, values)


def save_values(path, reader, values):
    from pypdf import PdfWriter

    writer = PdfWriter(clone_from=reader)
    ensure_form(writer)
    fill_writer(writer, values)
    # pypdf draws the changed fields itself. Asking viewers to redraw every
    # field instead would restyle the ones this never touched.
    writer.set_need_appearances_writer(False)

    original = reader.charkeep_source
    buffer = io.BytesIO()
    writer.write(buffer)

    replace_revision(path, original, buffer.getvalue(), stat.S_IMODE(os.stat(path).st_mode))


def replace_revision(path, original, data, mode):
    """Replace the sheet at path with data, but only the revision that was
    read (original). A save by another program at any point in between wins.
    The revision replaced becomes path.bak. Raises SheetChanged when the
    sheet wasn't replaced.

    A file holding the user's data (the sheet, or a revision saved by another
    program) is only ever moved, never deleted: if it can't go where it
    belongs, it's kept beside the sheet under a name of its own. The only
    files deleted are this save's own staged copy, and only while they hold
    exactly what this staged."""
    directory = os.path.dirname(os.path.abspath(path))
    new = write_new(directory, data, mode)
    try:
        if not still_the_same(path, original):
            raise SheetChanged(path)
        swapped = exchange(new, path)
    except BaseException:
        os.unlink(new)  # nothing has moved: it's only the staged copy
        raise
    if not swapped:
        # This drive can't swap two files in one step (FAT, Windows).
        return replace_by_moving_aside(path, original, new, data)
    # The new sheet is in place, in one step: the path was never empty or
    # half written. Under the staged name is now whatever was there.
    if still_the_same(new, original):
        settle(new, path + ".bak", path)
        return
    # The sheet had been saved again after the check: swap back, in one step.
    try:
        if not exchange(new, path):
            raise OSError(errno.ENOTSUP, "can't swap back", path)
    except OSError:
        # Can't: the newer revision is kept beside the sheet, and the sheet
        # stays as written here.
        keep_beside(new, path)
        raise SheetChanged(path)
    # The staged name holds the new sheet again, unless yet another save came
    # in during the swap back: then that revision is kept.
    if still_the_same(new, data) and same_size(new, data):
        os.unlink(new)
    else:
        keep_beside(new, path)
    raise SheetChanged(path)


def replace_by_moving_aside(path, original, new, data):
    """replace_revision on a drive that can't swap two files: the sheet is
    moved aside, checked, and the new one published where it was. If that
    fails, the sheet goes back; if it can't, it's kept beside under a name
    of its own. Either way it is never deleted."""
    aside = write_new(os.path.dirname(os.path.abspath(path)), b"", 0o600)
    try:
        os.replace(path, aside)  # takes whatever revision is there, in one step
    except BaseException:
        os.unlink(aside)  # still the empty placeholder
        os.unlink(new)
        raise
    if not still_the_same(aside, original):
        # A newer revision arrived after the check: it goes back.
        os.unlink(new)
        restore_revision(aside, path)
        raise SheetChanged(path)
    try:
        publish_new(new, path)  # never replaces
    except FileExistsError:
        # Another program saved a new sheet while the path was empty: it
        # stays, and the revision that was read becomes the backup.
        os.unlink(new)
        settle(aside, path + ".bak", path)
        raise SheetChanged(path)
    except BaseException:
        # Publishing failed (a full disk, an I/O error): the sheet goes back.
        if os.path.lexists(new):
            os.unlink(new)
        restore_revision(aside, path)
        raise
    if os.path.lexists(new):
        os.unlink(new)  # a second name for the published sheet, or a copy of it
    settle(aside, path + ".bak", path)


def settle(revision, target, path):
    """Move a revision of the sheet to target (the backup), replacing it. If
    that fails, keep the revision beside the sheet instead."""
    try:
        os.replace(revision, target)
    except OSError:
        keep_beside(revision, path)


def restore_revision(aside, path):
    """Put a revision taken away back at path, without replacing what may
    have appeared there since. If something has, or it can't go back, the
    revision is kept beside it under a name of its own."""
    try:
        if rename_no_replace(aside, path):
            return
        publish_new(aside, path)
        os.unlink(aside)  # now a second name for, or a copy of, the restored sheet
        return
    except OSError:
        pass
    keep_beside(aside, path)


def keep_beside(revision, path):
    """Give a revision of the sheet a lasting name beside it,
    <sheet>.kept-<time>.pdf, without replacing anything. If even that fails,
    it stays where it is, under its hidden name, rather than being lost; the
    error says where."""
    stem = path[:-4] if path.lower().endswith(".pdf") else path
    stamp = time.strftime("%Y%m%d-%H%M%S")
    for n in range(1, 100):
        kept = "%s.kept-%s%s.pdf" % (stem, stamp, "" if n == 1 else "-%d" % n)
        try:
            if rename_no_replace(revision, kept):
                return kept
            os.link(revision, kept)
            os.unlink(revision)  # the revision has its lasting name now
            return kept
        except FileExistsError:
            continue
        except OSError:
            break
    sys.stderr.write("charkeep: an earlier version of %s is kept as %s\n" % (path, revision))
    return revision


def same_size(path, data):
    try:
        return os.lstat(path).st_size == len(data)
    except OSError:
        return False


# What a character looks like, as the sheet's own fields say: D&D Beyond's
# export and the official sheet both have these by name.
APPEARANCE_FIELDS = {
    "species": ["race", "species", "racesubrace"], "gender": ["gender"], "age": ["age"], "size": ["size"],
    "height": ["height"], "weight": ["weight"], "skin": ["skin"], "eyes": ["eyes"], "hair": ["hair"],
    "text": ["appearance", "characterappearance"], "background": ["background"],
}


def appearance_of(fields):
    by_norm = {}
    for f in fields.values():
        by_norm.setdefault(norm(f.name), f)
    found = {}
    for key, names in APPEARANCE_FIELDS.items():
        for n in names:
            value = clean(str(by_norm[n].value or ""), 600 if key == "text" else 60) if n in by_norm else ""
            if value and value.lower() not in ("-", "--", "none", "n/a"):
                found[key] = value
                break
    return found


def cmd_appearance(path):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    _, fields = opened
    return out({"ok": True, "appearance": appearance_of(fields)})


def cmd_stats(path):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    _, fields = opened
    return out({"ok": True, "stats": stats_of(fields)})


# The sheet's Features & Traits, as sections of features to read at the
# table. D&D Beyond's export spreads them over FeaturesTraits1, 2, ... in a
# regular layout:
#   === FIGHTER FEATURES ===          a section
#   * Second Wind • PHB-2024 91       a feature, and where it's from
#   As a Bonus Action, you can ...    its description
#      | 2 / Long Rest • 1 Bonus Action   how often, and what it takes
#      | Deadeye Shot •                   a choice made within it (a trick
#      When you make a firearm ...          shot, a weapon mastery), with its
#         | Special                         own description and use
#   | Gunslinger (CR)                  a subclass's features follow
# The official sheet has one free-text box; it comes back as it is.
TRAIT_FIELDS = re.compile(r"^(FeaturesTraits(\d+)|Features and Traits|Features & Traits|Feat\+Traits)$")
MAX_TRAIT_TEXT = 60_000


def trait_text(fields):
    found = []
    for name, field in fields.items():
        value = getattr(field, "value", field)
        m = TRAIT_FIELDS.match(name)
        if m and isinstance(value, str) and value.strip():
            found.append((int(m.group(2) or 0), name, value))
    return "\n".join(v for _, _, v in sorted(found))[:MAX_TRAIT_TEXT]


def paragraphs(lines):
    text, para = [], []
    for line in lines + [""]:
        if line.strip():
            para.append(clean(line, 2000))
        elif para:
            text.append(" ".join(para))
            para = []
    return "\n\n".join(text)


def parse_traits(text):
    sections, section, feature, option = [], None, None, None

    def finish_option():
        nonlocal option
        if option is not None:
            option["text"] = paragraphs(option.pop("lines"))
            feature["options"].append(option)
            option = None

    def finish_feature():
        nonlocal feature
        finish_option()
        if feature is not None:
            feature["text"] = paragraphs(feature.pop("lines"))
            section["features"].append(feature)
            feature = None

    def start_section(title):
        nonlocal section
        finish_feature()
        section = {"title": clean(title, 80), "features": []}
        sections.append(section)

    for raw in text.splitlines():
        line = raw.rstrip()
        heading = re.match(r"^\s*=== (.+?) ===\s*$", line)
        if heading:
            start_section(heading.group(1).strip().title())
            continue
        star = re.match(r"^\* (.+?)(?:\s+•\s*(.*))?$", line)
        if star:
            if section is None:
                start_section("")
            finish_feature()
            feature = {"name": clean(star.group(1), 80), "source": clean(star.group(2) or "", 60),
                       "uses": [], "options": [], "lines": []}
            continue
        pipe = re.match(r"^(\s*)\|\s*(.*?)\s*$", line)
        if pipe:
            indent, body = len(pipe.group(1)), pipe.group(2)
            left, bullet, right = body.partition("•")
            left, right = left.strip(), right.strip()
            if indent == 0 and not bullet and re.match(r"^[^:\d]+\([^)\d]*\)$", body):
                # "| Gunslinger (CR)": the subclass's own features follow.
                start_section(body)
                continue
            if feature is None:
                continue
            if bullet and not right:
                finish_option()
                option = {"name": clean(left, 80), "uses": [], "lines": []}
                continue
            use = clean(" · ".join(x for x in (left, right) if x), 80)
            if use:
                (option if option is not None and indent >= 6 else feature)["uses"].append(use)
            continue
        target = option if option is not None else feature
        if target is not None:
            target["lines"].append(line)
        elif line.strip():
            if section is None:
                start_section("")
            # Text outside any "* feature": the free-text box of the
            # official sheet, or a section's own words.
            feature = {"name": "", "source": "", "uses": [], "options": [], "lines": [line]}
    finish_feature()
    return [s for s in sections if s["features"] or s["title"]][:40]


def cmd_traits(path):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    _, fields = opened
    return out({"ok": True, "sections": parse_traits(trait_text(fields))})


SPELL_PAGES = {"2014": "https://dnd5e.wikidot.com/spell:%s", "2024": "https://dnd2024.wikidot.com/spell:%s"}
MAX_SPELL_TEXT = 6000


def spell_level_of(heading):
    """0 for "=== CANTRIPS ===", 3 for "=== 3rd LEVEL ===", None for a spell."""
    m = re.match(r"^=+\s*(.+?)\s*=+$", heading or "")
    if not m:
        return None
    if "cantrip" in m.group(1).lower():
        return 0
    d = re.match(r"^(\d)", m.group(1))
    return int(d.group(1)) if d else None


# D&D Beyond's spell table has had two sets of names; the first is today's.
SPELL_COLUMNS_DDB = {"prepared": ("spellprepared", "prepared"), "source": ("spellpage", "source"),
                     "saveHit": ("spellsavehit", "savehit"), "time": ("spellcastingtime", "castingtime"),
                     "range": ("spellrange", "range"), "duration": ("spellduration", "duration"),
                     "components": ("spellcomponents", "components"), "notes": ("spellnotes", "notes"),
                     "class": ("spellsource",)}


def sheet_spells(fields):
    """The spells on a sheet, by level: D&D Beyond's table, with what each
    column says, or the official sheet's lines under each level. Then how the
    character casts, and the slots the sheet gives each level.

    D&D Beyond puts each level's heading ("=== 1st LEVEL ===", and beside it
    "4 Slots OOOO") in fields of their own, level with the first spell under
    it; older exports wrote the heading as a row of the table. A spell is of
    the nearest heading above it in its column, or else of the one before."""
    by_norm = {norm(name): f for name, f in fields.items()}

    def text(f):
        v = getattr(f, "value", f) if f is not None else ""
        return v if isinstance(v, str) else ""

    def value(key):
        return text(by_norm.get(key))

    headings = []
    slots = [0] * 9
    for key, f in by_norm.items():
        m = re.match(r"^spellheader(\d+)$", key)
        level = spell_level_of(text(f)) if m else None
        if level is None:
            continue
        headings.append((f, level))
        n = re.match(r"^\s*(\d{1,2})\s*slot", value("spellslotheader" + m.group(1)), re.I)
        if level > 0 and n:
            slots[level - 1] = int(n.group(1))

    def heading_above(f):
        best = None
        for h, level in headings:
            if h.page == f.page and abs(h.rect[0] - f.rect[0]) < 60 and h.rect[1] >= f.rect[1] - 3:
                if best is None or h.rect[1] < best[0].rect[1]:
                    best = (h, level)
        return best[1] if best else None

    spells = []
    level = None
    i = 0
    while "spellname%d" % i in by_norm and len(spells) < 300:
        f = by_norm["spellname%d" % i]
        name = text(f).strip()
        heading = spell_level_of(name)
        if heading is not None:
            level = heading
        elif name:
            above = heading_above(f)
            if above is not None:
                level = above
            if level is not None:
                spell = {"name": clean(name, 60), "level": level}
                for key, columns in SPELL_COLUMNS_DDB.items():
                    spell[key] = next((clean(value("%s%d" % (c, i)), 80) for c in columns
                                       if "%s%d" % (c, i) in by_norm), "")
                spell["saveHit"] = "" if spell["saveHit"] in ("--", "-") else spell["saveHit"]
                spells.append(spell)
        i += 1
    if not spells:
        for lvl, lines in sorted(official_spell_lines(fields).items()):
            for f in lines:
                name = clean(text(f), 60)
                if name and len(spells) < 300:
                    spells.append({"name": name, "level": lvl})
    casting = []
    for j in range(4):
        cls = clean(value("spellcastingclass%d" % j), 40)
        if cls:
            casting.append({"class": cls, "ability": clean(value("spellcastingability%d" % j), 20),
                            "dc": clean(value("spellsavedc%d" % j), 10), "attack": clean(value("spellatkbonus%d" % j), 10)})
    # The official sheet's slot boxes.
    for lvl in range(1, 10):
        n = re.match(r"^\s*(\d{1,2})", value("slotstotal%d" % (18 + lvl)))
        if n and not slots[lvl - 1]:
            slots[lvl - 1] = int(n.group(1))
    return {"spells": spells, "casting": casting, "slots": slots if any(slots) else None}


def block_text(block):
    text = re.sub(r"<br\s*/?>", "\n", block)
    text = html.unescape(re.sub(r"<[^>]+>", "", text))
    return "\n".join(re.sub(r"[ \t\r\f\v ]+", " ", line).strip() for line in text.split("\n")).strip()


def parse_spell(page):
    """A spell's page on the wikis: its level and school, the four lines
    under them, and what it does, paragraph by paragraph."""
    start = page.find('<div id="page-content">')
    if start < 0:
        return None
    body = page[start:]
    end = min([i for i in (body.find("<script"), body.find('class="page-tags"'), body.find('id="page-info"'))
               if i >= 0] or [len(body)])
    body = body[:end]
    spell = {"source": "", "kind": "", "time": "", "range": "", "components": "", "duration": "", "text": ""}
    text = []
    keys = {"casting time": "time", "range": "range", "components": "components", "duration": "duration"}
    for tag, block in re.findall(r"<(p|li|tr|h\d)\b[^>]*>(.*?)</\1>", body, re.S):
        if tag == "tr":
            cells = [block_text(c) for c in re.findall(r"<t[dh][^>]*>(.*?)</t[dh]>", block, re.S)]
            line = " | ".join(c for c in cells if c)
        else:
            line = block_text(block)
        if not line:
            continue
        if not spell["source"] and line.lower().startswith("source:"):
            spell["source"] = clean(line[7:], 80)
            continue
        if not spell["kind"] and not text and re.search(r"cantrip|level", line, re.I) and len(line) < 120:
            spell["kind"] = clean(line, 120)
            continue
        if line.lower().startswith("casting time:"):
            for part in line.split("\n"):
                k, _, v = part.partition(":")
                if k.strip().lower() in keys:
                    spell[keys[k.strip().lower()]] = clean(v, 200)
            continue
        if line.lower().startswith("spell lists."):
            continue
        text.append(("• " if tag == "li" else "") + line)
    spell["text"] = "\n\n".join(text)[:MAX_SPELL_TEXT]
    return spell if spell["text"] or spell["kind"] else None


def spell_slugs(name):
    """The wikis' page names for a spell: "Tasha's Hideous Laughter" is
    tashas-hideous-laughter on one and tasha-s-hideous-laughter on another.
    A sheet's markers, "Fireball [R]" or "(Ritual)", aren't part of it."""
    base = re.sub(r"\s*[\[(].*$", "", name or "").strip().lower()
    out = []
    for text in (base.replace("'", "").replace("’", ""), base):
        slug = re.sub(r"[^a-z0-9]+", "-", text).strip("-")[:80]
        if slug and slug not in out:
            out.append(slug)
    return out


def wiki_spell(name, rules):
    order = [rules] + [r for r in SPELL_PAGES if r != rules]
    for r in order:
        for slug in spell_slugs(name):
            url = SPELL_PAGES[r] % slug
            data, _ = cached(cache_name("spell", url), url, parse_spell)
            if data:
                return dict(data, url=url), ""
    return None, "no-such-page"


def cmd_spellbook(path):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    _, fields = opened
    return out(dict({"ok": True}, **sheet_spells(fields)))


def cmd_write(path, xp, level, class_name, hp_current=None, hp_temp=None):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    reader, fields = opened
    values, skipped = base_values(fields, xp, level, class_name)
    values.update(hp_values(fields, hp_current, hp_temp))
    if not values:
        return fail("no-matching-fields", "No XP, class/level or proficiency field found")
    try:
        save_values(path, reader, values)
    except SheetChanged:
        return fail("changed", path)
    except Exception as error:
        return fail("write-failed", error)
    return out({"ok": True, "written": values, "skipped": skipped})


def cmd_plan(path, class_name, rules, level_from, level_to):
    if path == "-":
        return out({"ok": True, "plan": make_plan({}, class_name, rules, level_from, level_to)})
    opened, error = open_pdf(path)
    if error is not None:
        return error
    _, fields = opened
    return out({"ok": True, "plan": make_plan(fields, class_name, rules, level_from, level_to)})


def cmd_levelup(path, class_name, rules, level_from, level_to, hp_gain, xp, hp_current=None, hp_temp=None,
                choices=None, class_text="", total=None):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    reader, fields = opened
    plan = make_plan(fields, class_name, rules, level_from, level_to)
    # With several classes, the box shows them all and the proficiency
    # bonus follows the total; the plan follows the class levelled.
    values, skipped = base_values(fields, xp, total or level_to, class_text or class_name)
    _, notes = level_up_values(fields, plan, hp_gain, values, choices)
    values.update(hp_values(fields, hp_current, hp_temp))
    try:
        save_values(path, reader, values)
    except SheetChanged:
        return fail("changed", path)
    except Exception as error:
        return fail("write-failed", error)
    return out({"ok": True, "written": values, "skipped": skipped, "notes": notes, "plan": plan})


# ---------------------------------------------------------------- equipment and fresh sheets

BLANK_SHEET_URL = "https://media.wizards.com/2016/dnd/downloads/5E_CharacterSheet_Fillable.pdf"
BLANK_SHEET_SHA256 = "8e7b282db42af119c46fef696b15e7430cb1e93bd09a478780623ca1a1908a48"
MAX_VALUES_BYTES = 256 * 1024


def text_of(value, limit=120):
    return clean(value, limit) if isinstance(value, (str, int, float)) and not isinstance(value, bool) else ""


def number_of(value, low=-99, high=999999):
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    return max(low, min(high, value))


def weight_text(pounds):
    pounds = number_of(pounds, 0, 99999)
    if pounds is None:
        return ""
    return ("%g lb." % round(pounds, 2))


def parse_values(text):
    """The derived character from CharKeep, checked and cut to size."""
    if text is None or len(text) > MAX_VALUES_BYTES:
        raise ValueError("values")
    raw = json.loads(text)
    if not isinstance(raw, dict):
        raise ValueError("values")
    return raw


def by_norm_map(fields):
    found = {}
    for f in fields.values():
        found.setdefault(norm(f.name), f)
    return found


def skill_values(fields, plan, keys, values):
    """Make the character proficient in skills a new class brings: tick the
    box, and add the proficiency bonus to the skill and the passive that
    follows it. Returns notes on skills the sheet has no place for."""
    notes = []
    for key in keys:
        target = next((f for f in fields.values() if SKILL_KEYS.get(norm(f.name)) == key), None)
        marker = marker_of(fields, target) if target is not None else None
        if marker is None:
            notes.append("skill-" + key)
            continue
        if proficiency_of(fields, target) >= 1:
            continue
        values[marker.name] = "/Yes" if marker.kind == "/Btn" else "P"
        # Half proficiency (Jack of All Trades) gives way to the whole bonus.
        gain = plan["profTo"] - (plan["profTo"] // 2 if proficiency_of(fields, target) == 0.5 else 0)
        for f in [target] + [p for p in fields.values() if PASSIVES.get(norm(p.name)) == SKILL_KEYS[norm(target.name)].lower()]:
            n = parse_int(values.get(f.name, f.value))
            if n is not None:
                values[f.name] = signed(n + gain) if f is target else str(n + gain)
    return notes


PROF_HEADINGS = {"armor": "ARMOR", "weapon": "WEAPONS", "tool": "TOOLS", "language": "LANGUAGES"}
PROF_LABELS = {"armor": "Armor", "weapon": "Weapons", "tool": "Tools", "language": "Languages"}


def added_values(fields, added, values):
    """What was added in the CharKeep app onto a sheet of its own: skills,
    expertise and saves raised to at least what proficiency makes them,
    with their box ticked; tools, languages, weapons and armor in the
    proficiencies box; feats and traits in the features box. Only ever
    adds, so writing twice changes nothing. Returns notes on what had no
    place."""
    notes = []
    prof = number_of(added.get("prof"), 2, 6)
    level = number_of(added.get("level"), 1, 20)
    if prof is None:
        return notes
    prof = int(prof)
    mods = {a: (v or {}).get("mod") for a, v in stats_of(fields)["abilities"].items()}

    def raise_to(target, ability, times, letter):
        marker = marker_of(fields, target)
        mod = mods.get(ability)
        current = parse_int(values.get(target.name, target.value))
        if marker is not None and proficiency_of(fields, target) < times:
            values[marker.name] = "/Yes" if marker.kind == "/Btn" else letter
        if mod is None or current is None:
            return 0
        wanted = mod + prof * times
        if current >= wanted:
            return 0
        values[target.name] = signed(wanted)
        return wanted - current

    skills = [k for k in added.get("skills") or [] if k in SKILL_KEYS.values()][:18]
    expertise = [k for k in added.get("expertise") or [] if k in SKILL_KEYS.values()][:18]
    for key in dict.fromkeys(skills + expertise):
        target = next((f for f in fields.values() if SKILL_KEYS.get(norm(f.name)) == key), None)
        if target is None:
            notes.append("skill-" + key)
            continue
        times = 2 if key in expertise else 1
        gain = raise_to(target, SKILL_ABILITY[norm(target.name)], times, "E" if times == 2 else "P")
        if gain:
            for f in fields.values():
                if PASSIVES.get(norm(f.name)) == key.lower():
                    n = parse_int(values.get(f.name, f.value))
                    if n is not None:
                        values[f.name] = str(n + gain)

    for ability in [a for a in added.get("saves") or [] if a in ABILITIES][:6]:
        name = SAVES[ABILITIES.index(ability)]
        target = next((f for f in fields.values() if norm(f.name) == "st" + name), None)
        if target is None:
            notes.append("save-" + ability)
            continue
        raise_to(target, ability, 1, "P")

    # Tools, languages, weapons and armor: under D&D Beyond's heading for
    # them, or on a line of their own.
    profs = [p for p in added.get("profs") or [] if isinstance(p, dict) and p.get("type") in PROF_HEADINGS][:40]
    if profs:
        box = next((f for f in fields.values() if norm(f.name) in ("proficiencieslang", "otherproficienciesandlanguages",
                                                                     "proficienciesandlanguages", "proficiencies")), None)
        if box is None:
            notes.append("proficiencies")
        else:
            text = values.get(box.name, box.value if box.value != "None" else "")
            for p in profs:
                name = text_of(p.get("name"), 60)
                if not name or re.search(r"(?<!\w)%s(?!\w)" % re.escape(name), text, re.I):
                    continue
                heading = "=== %s ===" % PROF_HEADINGS[p["type"]]
                at = text.find(heading)
                if at >= 0:
                    # The heading's list runs to the blank line or the next
                    # heading; a write may have wrapped it over several lines.
                    body = at + len(heading)
                    ends = [i for i in (text.find("\n\n", body), text.find("===", body)) if i >= 0]
                    end = min(ends) if ends else len(text)
                    section = text[body:end].rstrip().rstrip(",")
                    joined = section + (", " if section.strip() else "\n") + name
                    text = text[:body] + joined + text[end:]
                else:
                    label = PROF_LABELS[p["type"]] + ": "
                    lines = text.split("\n")
                    i = next((i for i, l in enumerate(lines) if l.startswith(label)), -1)
                    if i >= 0:
                        lines[i] = lines[i].rstrip() + ", " + name
                    else:
                        lines.append(label + name)
                    text = "\n".join(l for l in lines if l is not None).strip("\n")
            if text != (box.value if box.value != "None" else ""):
                values[box.name] = text

    # Feats and traits: each by name, once. A feat that adds hit points every
    # level (Tough) raises the maximum as it goes on the sheet.
    feats = [f for f in added.get("feats") or [] if isinstance(f, dict) and text_of(f.get("name"), 60)][:40]
    traits = [t for t in added.get("traits") or [] if isinstance(t, dict) and text_of(t.get("name"), 80)][:40]
    if feats or traits:
        on_sheet = "\n".join(values.get(f.name, f.value) for f in fields.values()
                             if re.match(r"^(featurestraits\d*|featuresandtraits|feattraits|features\w*|traits\w*|actions\d*)$",
                                         norm(f.name)) and isinstance(f.value, str))
        lines = []
        hp_gain = 0
        for f in feats:
            name = text_of(f.get("name"), 60)
            if re.search(r"(?<!\w)%s(?!\w)" % re.escape(name), on_sheet, re.I):
                continue
            lines.append("* Feat: " + name)
            per = number_of(f.get("hpPerLevel"), 0, 5) or 0
            if per and level:
                hp_gain += int(per) * int(level)
        for t in traits:
            name = text_of(t.get("name"), 80)
            if re.search(r"(?<!\w)%s(?!\w)" % re.escape(name), on_sheet, re.I):
                continue
            body = text_of(t.get("text"), 600)
            lines.append("* " + name + ("\n" + body if body else ""))
        if lines:
            target = features_field(fields)
            if target:
                current = values.get(target, fields[target].value)
                current = "" if current == "None" else current
                block = "=== ADDED IN CHARKEEP ===\n" + "\n".join(lines) if "=== ADDED IN CHARKEEP ===" not in on_sheet \
                    else "\n".join(lines)
                values[target] = (current.rstrip() + "\n\n" + block) if current.strip() else block
            else:
                notes.append("features")
        roles = find_roles(fields)
        if hp_gain and "maxHp" in roles:
            n = parse_int(values.get(roles["maxHp"], fields[roles["maxHp"]].value))
            if n is not None:
                values[roles["maxHp"]] = str(n + hp_gain)
                for f in fields.values():
                    if norm(f.name) in CURRENT_HP:
                        cur = parse_int(values.get(f.name, f.value))
                        if cur is not None:
                            values[f.name] = str(cur + hp_gain)
    return notes


def marker_of(fields, target):
    """The proficiency box or letter just left of a save or skill."""
    best = None
    for f in fields.values():
        if f.page != target.page or f is target or not re.search(r"prof|check ?box", f.name, re.I):
            continue
        dx = target.rect[0] - f.rect[0]
        if 0 < dx <= 40 and abs(target.rect[1] - f.rect[1]) <= 6 and (best is None or dx < best[0]):
            best = (dx, f)
    return best[1] if best else None


def attack_rows(by):
    """The sheet's weapon rows, in order: name, bonus, damage and notes fields."""
    rows = []
    for i in range(1, 13):
        name = by.get("wpnname" if i == 1 else "wpnname%d" % i)
        if name is None:
            break
        rows.append({"name": name, "bonus": by.get("wpn%datkbonus" % i), "damage": by.get("wpn%ddamage" % i),
                     "notes": by.get("wpnnotes%d" % i)})
    return rows


SHORT_TYPES = {"bludgeoning": "B", "piercing": "P", "slashing": "S"}


def short_damage(text):
    """'1d8+4 slashing' -> '1d8+4 S', for the official sheet's narrow box."""
    return re.sub(r"\b(bludgeoning|piercing|slashing)\b", lambda m: SHORT_TYPES[m.group(1)], text, flags=re.I)


def equipment_values(fields, data, values):
    """Attacks, AC, coins, inventory, attunement and weight, onto either sheet."""
    by = by_norm_map(fields)
    notes = []

    def put(key, value):
        f = by.get(key)
        if f is not None:
            values[f.name] = value
            return True
        return False

    attacks = [a for a in data.get("attacks") or [] if isinstance(a, dict)][:40]
    rows = attack_rows(by)
    for i, row in enumerate(rows):
        a = attacks[i] if i < len(attacks) else {}
        for key in ("name", "bonus", "damage", "notes"):
            if row[key] is not None:
                text = text_of(a.get(key), 80 if key == "notes" else 40)
                if key == "damage" and row[key].rect[2] - row[key].rect[0] < 90:
                    text = short_damage(text)
                values[row[key].name] = text
    extra = attacks[len(rows):]
    if extra:
        box = by.get("attacksspellcasting")
        if box is not None:
            values[box.name] = "\n".join("%s  %s  %s" % (text_of(a.get("name"), 40), text_of(a.get("bonus"), 6),
                                                         text_of(a.get("damage"), 40)) for a in extra)
        else:
            notes.append("attacks-full")

    if number_of(data.get("ac")) is not None:
        put("ac", str(int(data["ac"])))
    coins = data.get("coins") if isinstance(data.get("coins"), dict) else {}
    for coin in ("cp", "sp", "ep", "gp", "pp"):
        n = number_of(coins.get(coin), 0, 10_000_000)
        put(coin, str(int(n or 0)))

    items = [i for i in data.get("items") or [] if isinstance(i, dict)][:200]
    slots = []
    n = 0
    while ("eqname%d" % n) in by:
        slots.append(n)
        n += 1
    if slots:
        for k in slots:
            item = items[k] if k < len(items) else {}
            qty = number_of(item.get("qty"), 0, 99999)
            values[by["eqname%d" % k].name] = text_of(item.get("name"), 60)
            if ("eqqty%d" % k) in by:
                values[by["eqqty%d" % k].name] = str(int(qty)) if item and qty is not None else ""
            if ("eqweight%d" % k) in by:
                w = number_of(item.get("weight"), 0, 99999)
                values[by["eqweight%d" % k].name] = weight_text(w * (qty or 1)) if item and w else ""
        if len(items) > len(slots):
            notes.append("items-full")
    elif "equipment" in by:
        lines = []
        for item in items:
            qty = number_of(item.get("qty"), 0, 99999) or 1
            lines.append(("%s ×%d" % (text_of(item.get("name"), 60), qty)) if qty > 1 else text_of(item.get("name"), 60))
        values[by["equipment"].name] = "\n".join(lines)

    attuned = [text_of(x, 60) for x in data.get("attuned") or []][:3]
    for k in range(1, 4):
        put("attunedname%d" % k, attuned[k - 1] if k <= len(attuned) else "")
    if number_of(data.get("weightCarried")) is not None:
        put("weightcarried", weight_text(data["weightCarried"]))
    if number_of(data.get("capacity")) is not None:
        put("encumbered", weight_text(data["capacity"]))
    if number_of(data.get("pushDragLift")) is not None:
        put("pushdraglift", weight_text(data["pushDragLift"]))
    return notes


def character_values(fields, data, values):
    """Everything else CharKeep knows about a character, for a fresh sheet."""
    by = by_norm_map(fields)

    def put(key, value):
        f = by.get(key)
        if f is not None and value not in (None, ""):
            values[f.name] = value

    put("charactername", text_of(data.get("name"), 60))
    put("charactername2", text_of(data.get("name"), 60))
    put("classlevel", text_of(data.get("classLevel"), 60))
    put("background", text_of(data.get("background"), 60))
    put("race", text_of(data.get("race"), 60))
    put("alignment", text_of(data.get("alignment"), 40))
    put("playername", text_of(data.get("player"), 60))
    put("xp", text_of(data.get("xp"), 20))
    prof = number_of(data.get("prof"), 0, 10)
    if prof is not None:
        put("profbonus", signed(int(prof)))
    abilities = data.get("abilities") if isinstance(data.get("abilities"), dict) else {}
    for a in ABILITIES:
        entry = abilities.get(a) if isinstance(abilities.get(a), dict) else {}
        score, mod = number_of(entry.get("score"), 1, 30), number_of(entry.get("mod"), -5, 10)
        if score is not None:
            put(a, str(int(score)))
        if mod is not None:
            put(a + "mod", signed(int(mod)))

    def mark(target, level):
        marker = marker_of(fields, target)
        if marker is None or not level:
            return
        if marker.kind == "/Btn":
            values[marker.name] = "/Yes"
        else:
            values[marker.name] = "E" if level >= 2 else "P"

    saves = data.get("saves") if isinstance(data.get("saves"), dict) else {}
    for a, full in zip(ABILITIES, SAVES):
        f, entry = by.get("st" + full), saves.get(a)
        if f is not None and isinstance(entry, dict) and number_of(entry.get("value")) is not None:
            values[f.name] = signed(int(entry["value"]))
            mark(f, number_of(entry.get("prof"), 0, 2) or 0)
    skills = data.get("skills") if isinstance(data.get("skills"), dict) else {}
    for key, f in by.items():
        if key not in SKILL_KEYS:
            continue
        entry = skills.get(SKILL_KEYS[key])
        if isinstance(entry, dict) and number_of(entry.get("value")) is not None:
            values[f.name] = signed(int(entry["value"]))
            mark(f, number_of(entry.get("prof"), 0, 2) or 0)
    if number_of(data.get("passive")) is not None:
        put("passive", str(int(data["passive"])))
        put("passive1", str(int(data["passive"])))
    if number_of(data.get("initiative")) is not None:
        put("initiative", signed(int(data["initiative"])))
    put("speed", text_of(data.get("speed"), 40))
    for key in ("hpmax", "maxhp"):
        if number_of(data.get("hpMax")) is not None:
            put(key, str(int(data["hpMax"])))
    for key in ("hpcurrent", "currenthp"):
        if number_of(data.get("hpCurrent")) is not None:
            put(key, str(int(data["hpCurrent"])))
    put("hdtotal", text_of(data.get("hitDiceTotal"), 20))
    put("hd", text_of(data.get("hitDice"), 20))
    put("proficiencieslang", str(data.get("proficiencies") or "")[:3000])
    put("featuresandtraits", str(data.get("features") or "")[:4000])

    cast = data.get("spellcasting") if isinstance(data.get("spellcasting"), dict) else None
    if cast:
        put("spellcastingclass2", text_of(cast.get("class"), 40))
        put("spellcastingability2", text_of(cast.get("ability"), 20))
        if number_of(cast.get("dc")) is not None:
            put("spellsavedc2", str(int(cast["dc"])))
        if number_of(cast.get("attack")) is not None:
            put("spellatkbonus2", signed(int(cast["attack"])))
    slots = data.get("slots") if isinstance(data.get("slots"), list) else []
    for i, n in enumerate(slots[:9]):
        if number_of(n, 0, 9):
            put("slotstotal%d" % (19 + i), str(int(n)))


CARRIED_TEXT = {
    # Official name: D&D Beyond's names for the same box.
    "personalitytraits": ["personalitytraits"], "ideals": ["ideals"], "bonds": ["bonds"], "flaws": ["flaws"],
    "backstory": ["backstory"], "allies": ["alliesorganizations", "allies"], "age": ["age"],
    "height": ["height"], "weight": ["weight"], "eyes": ["eyes"], "skin": ["skin"], "hair": ["hair"],
    "treasure": ["treasure"], "factionname": ["factionname"],
}


def spells_on(fields):
    """The spells written on a sheet, with their levels."""
    found = []
    groups = official_spell_lines(fields)
    if groups:
        for level, lines in groups.items():
            found += [{"name": clean(f.value, 60), "level": level} for f in lines if f.value]
        return found
    level = None
    by = by_norm_map(fields)
    i = 0
    while ("spellname%d" % i) in by:
        name = by["spellname%d" % i].value
        m = re.match(r"^=+\s*(.+?)\s*=+$", name)
        if m:
            level = 0 if "cantrip" in m.group(1).lower() else (int(m.group(1)[0]) if m.group(1)[0].isdigit() else None)
        elif name and level is not None:
            row = {"name": clean(name, 60), "level": level}
            for key, col in (("time", "castingtime"), ("range", "range"), ("duration", "duration"),
                             ("components", "components")):
                if ("%s%d" % (col, i)) in by:
                    row[key] = clean(by["%s%d" % (col, i)].value, 40)
            found.append(row)
        i += 1
    return found


def carried_values(source, blank, data, values):
    """Text from an old sheet that CharKeep doesn't keep, onto the fresh one."""
    src = by_norm_map(source)
    dst = by_norm_map(blank)
    for target, names in CARRIED_TEXT.items():
        if target in dst:
            text = next((src[n].value for n in names if n in src and src[n].value and src[n].value != "None"), "")
            if text:
                values[dst[target].name] = text[:3000]
    if not data.get("features"):
        boxes = [f for f in source.values() if re.match(r"^(featurestraits\d*|featuresandtraits|feattraits)$", norm(f.name))]
        boxes.sort(key=lambda f: (f.page, -f.rect[1] // 50, f.rect[0]))
        text = "\n\n".join(f.value for f in boxes if f.value and f.value != "None")
        if text:
            first, rest = text[:2400], text[2400:]
            if "featuresandtraits" in dst:
                values[dst["featuresandtraits"].name] = first
            if rest and "feattraits" in dst:
                values[dst["feattraits"].name] = rest[:4000]
    if not data.get("proficiencies") and "proficiencieslang" in src and "proficiencieslang" in dst:
        values[dst["proficiencieslang"].name] = src["proficiencieslang"].value[:3000]
    return spells_on(source)


def blank_sheet():
    """The official fillable sheet, from the cache or Wizards of the Coast."""
    path = os.path.join(CACHE_DIR, "5e-sheet.pdf")
    if os.path.isfile(path):
        with open(path, "rb") as handle:
            if hashlib.sha256(handle.read()).hexdigest() == BLANK_SHEET_SHA256:
                return path, None
    try:
        request = urllib.request.Request(BLANK_SHEET_URL, headers={"User-Agent": "charkeep/1.0"})
        with urllib.request.urlopen(request, timeout=FETCH_TIMEOUT * 3) as response:
            data = response.read(MAX_PDF_BYTES + 1)
    except Exception as error:
        return None, fail("offline", error)
    if hashlib.sha256(data).hexdigest() != BLANK_SHEET_SHA256:
        return None, fail("blank-sheet-changed", BLANK_SHEET_URL)
    os.makedirs(CACHE_DIR, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=CACHE_DIR, suffix=".pdf")
    try:
        with os.fdopen(fd, "wb") as handle:
            handle.write(data)
        os.replace(tmp, path)
    except BaseException:
        if os.path.exists(tmp):
            os.unlink(tmp)
        raise
    return path, None


def cmd_apply(path, data):
    opened, error = open_pdf(path)
    if error is not None:
        return error
    reader, fields = opened
    values = {}
    notes = equipment_values(fields, data, values)
    notes += added_values(fields, data.get("added") if isinstance(data.get("added"), dict) else {}, values)
    try:
        save_values(path, reader, values)
    except SheetChanged:
        return fail("changed", path)
    except Exception as error:
        return fail("write-failed", error)
    return out({"ok": True, "written": values, "notes": notes, "stats": stats_after(path)})


def stats_after(path):
    opened, error = open_pdf(path)
    return stats_of(opened[1]) if error is None else None


def cmd_fill(path, data, source=None):
    path = os.path.abspath(path)
    if not path.lower().endswith(".pdf") or os.path.exists(path):
        return fail("exists", path)
    if not os.path.isdir(os.path.dirname(path)):
        return fail("no-folder", os.path.dirname(path))
    blank, error = blank_sheet()
    if error is not None:
        return error
    opened, error = open_pdf(blank)
    if error is not None:
        return error
    reader, fields = opened
    values = {}
    spells = [s for s in data.get("spells") or [] if isinstance(s, dict)]
    if source:
        src, error = open_pdf(source)
        if error is not None:
            return error
        carried = carried_values(src[1], fields, data, values)
        known = {str(s.get("name", "")).lower() for s in spells}
        spells += [s for s in carried if s["name"].lower() not in known]
    character_values(fields, data, values)
    notes = equipment_values(fields, data, values)
    clean_spells = []
    for s in spells[:120]:
        level = number_of(s.get("level"), 0, 9)
        if text_of(s.get("name"), 60) and level is not None:
            clean_spells.append({"name": text_of(s.get("name"), 60), "level": int(level)})
    if clean_spells:
        notes += spell_values(fields, clean_spells, values, text_of(data.get("className"), 40))

    from pypdf import PdfWriter
    writer = PdfWriter(clone_from=reader)
    fill_writer(writer, values)
    writer.set_need_appearances_writer(False)
    fd, tmp = tempfile.mkstemp(prefix=".charkeep-", suffix=".pdf", dir=os.path.dirname(path))
    try:
        with os.fdopen(fd, "wb") as handle:
            writer.write(handle)
        os.chmod(tmp, 0o644 & ~current_umask())
        publish_new(tmp, path)
    except FileExistsError:
        return fail("exists", path)
    except Exception as error:
        return fail("write-failed", error)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)
    return out({"ok": True, "path": path, "notes": notes, "stats": stats_after(path)})


def renameat2(src, dst, flags):
    """Linux's renameat2. Returns False where the system or the drive can't
    do what flags ask."""
    try:
        import ctypes
        call = ctypes.CDLL(None, use_errno=True).renameat2
    except (OSError, AttributeError):
        return False
    call.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    call.restype = ctypes.c_int
    at_fdcwd = -100
    if call(at_fdcwd, os.fsencode(src), at_fdcwd, os.fsencode(dst), flags) == 0:
        return True
    code = ctypes.get_errno()
    if code == errno.EEXIST:
        raise FileExistsError(code, os.strerror(code), dst)
    if code in (errno.EINVAL, errno.ENOSYS, errno.EOPNOTSUPP, errno.ENOTSUP, errno.EPERM):
        return False
    raise OSError(code, os.strerror(code), dst)


def rename_no_replace(src, dst):
    """Rename src to dst in one step that fails, rather than replace, when
    dst exists. Returns False where the system can't do that."""
    if os.name == "nt":
        os.rename(src, dst)  # Windows never replaces with a rename
        return True
    return renameat2(src, dst, 1)  # RENAME_NOREPLACE


def exchange(a, b):
    """Swap the files at a and b in one step: each name then holds the
    other's file, and at no moment is either missing. Returns False where
    the system or the drive can't."""
    if os.name == "nt":
        return False
    return renameat2(a, b, 2)  # RENAME_EXCHANGE


def publish_new(tmp, path):
    """Put the staged file tmp in place as path, a new file: never replacing
    one, never leaving a partial one behind, and never removing one this
    didn't make."""
    try:
        # Fails rather than replace a file that appeared meanwhile; a link
        # itself is linked, not the file it points to.
        if os.link in os.supports_follow_symlinks:
            os.link(tmp, path, follow_symlinks=False)
        else:
            os.link(tmp, path)
        return
    except FileExistsError:
        raise
    except OSError:
        pass
    # A drive without hard links (FAT, as on many USB sticks): a rename that
    # won't replace, which those drives support.
    if rename_no_replace(tmp, path):
        return
    # Neither: create the file exclusively and copy into it. If the copy
    # fails, the file is removed only while it's still the one this created
    # (the same device and inode); one another program put there since stays.
    with open(tmp, "rb") as source:
        target = open(path, "xb")
        made = os.fstat(target.fileno())
        try:
            with target:
                shutil.copyfileobj(source, target)
                target.flush()
                os.fsync(target.fileno())
        except BaseException:
            try:
                now = os.lstat(path)
                if (now.st_dev, now.st_ino) == (made.st_dev, made.st_ino):
                    os.unlink(path)
            except OSError:
                pass
            raise


def current_umask():
    mask = os.umask(0)
    os.umask(mask)
    return mask


def parse_args(rest, spec, flags=()):
    opts = {k: None for k in spec}
    on = set()
    i = 0
    while i < len(rest):
        if rest[i] in flags:
            on.add(rest[i])
            i += 1
        elif rest[i] in spec and i + 1 < len(rest):
            opts[rest[i]] = rest[i + 1]
            i += 2
        else:
            raise ValueError("unknown argument")
    return opts, on


def whole(value, low, high):
    return max(low, min(high, int(value)))


def main(argv):
    if len(argv) < 2:
        return fail("usage", __doc__.strip().splitlines()[0])
    command, path, rest = argv[0], argv[1], argv[2:]
    try:
        if command in ("subclasses", "features", "feats", "spells"):
            opts, _ = parse_args(rest, ["--rules", "--class"])
            rules = opts["--rules"] if opts["--rules"] in WIKI else "2014"
            if command == "subclasses":
                found, error = wiki_subclasses(class_slug(path), rules)
                return out({"ok": True, "subclasses": found}) if found else fail(error)
            if command == "features":
                found, error = wiki_features(clean(path, 200), clean(opts["--class"] or "", 40), rules)
                return out({"ok": True, "subclass": found}) if found else fail(error)
            if command == "feats":
                found, error = cached("feats-%s.json" % rules, FEAT_PAGES[rules], parse_feats)
                site = re.match(r"https://[^/]+", FEAT_PAGES[rules]).group(0)
                found = [dict(f, url="%s/feat:%s" % (site, f["slug"])) for f in found or []]
                return out({"ok": True, "feats": found}) if found else fail(error)
            slug = class_slug(path)
            if slug not in SPELL_CLASSES[rules]:
                return fail("no-spell-list")
            found, error = cached("spells-%s-%s.json" % (rules, slug), SPELL_LISTS[rules] % slug, parse_spells)
            return out({"ok": True, "spells": found}) if found else fail(error)
        if command in ("species", "background"):
            found, error = wiki_lookup(command, path)
            return out({"ok": True, command: found}) if found else fail(error)
        if command in ("catalog", "entry"):
            opts, _ = parse_args(rest, ["--rules", "--from", "--kind"])
            rules = opts["--rules"] if opts["--rules"] in WIKI else "2014"
            if command == "catalog":
                if path not in OPEN5E_KINDS:
                    return fail("usage", "catalog species|background|items")
                found, error = catalog(path, rules)
                return out({"ok": True, "entries": found}) if found else fail(error)
            kind = opts["--kind"] if opts["--kind"] in OPEN5E_KINDS else ""
            found, error = entry(kind, opts["--from"], clean(path, 100)) if kind else (None, "usage")
            return out({"ok": True, "entry": found}) if found else fail(error)
        if command == "creature":
            found, error = creature(path)
            return out({"ok": True, "creature": found}) if found else fail(error or "not-found")
        if command == "monsters":
            rules = path if path in WIKI else "2014"
            found, error = monsters(rules)
            return out({"ok": True, "monsters": found}) if found else fail(error)
        if command == "items":
            found, error = fandom_items()
            return out({"ok": True, "items": found}) if found else fail(error)
        if command == "item":
            found, error = fandom_item(path)
            return out({"ok": True, "item": found}) if found else fail(error)
        if command in ("apply", "fill"):
            opts, _ = parse_args(rest, ["--values", "--from"])
            data = parse_values(opts["--values"])
            if command == "apply":
                return cmd_apply(path, data)
            return cmd_fill(path, data, opts["--from"])
        if command == "read":
            return cmd_read(path)
        if command == "stats":
            return cmd_stats(path)
        if command == "appearance":
            return cmd_appearance(path)
        if command == "traits":
            return cmd_traits(path)
        if command == "spellbook":
            return cmd_spellbook(path)
        if command == "spell-texts":
            # Many spells at once, for spell cards: the names as a JSON list.
            opts, _ = parse_args(rest, ["--rules"])
            rules = opts["--rules"] if opts["--rules"] in WIKI else "2014"
            try:
                names = json.loads(path)
            except ValueError:
                names = None
            if not isinstance(names, list):
                return fail("usage", "spell-texts '[\"Bless\", ...]' --rules 2014|2024")
            found = {}
            for name in names[:120]:
                name = clean(str(name), 80)
                if name and name.lower() not in found:
                    found[name.lower()], _ = wiki_spell(name, rules)
            return out({"ok": True, "spells": found})
        if command == "spell":
            opts, _ = parse_args(rest, ["--rules"])
            rules = opts["--rules"] if opts["--rules"] in WIKI else "2014"
            found, error = wiki_spell(clean(path, 80), rules)
            return out({"ok": True, "spell": found}) if found else fail(error)
        if command == "write":
            opts, on = parse_args(rest, ["--xp", "--level", "--class", "--hp-current", "--hp-temp"], ["--milestone"])
            xp = None if "--milestone" in on else whole(opts["--xp"], 0, 10_000_000)
            current = whole(opts["--hp-current"], 0, 9999) if opts["--hp-current"] is not None else None
            temp = whole(opts["--hp-temp"], 0, 9999) if opts["--hp-temp"] is not None else None
            return cmd_write(path, xp, whole(opts["--level"], 1, 20), clean(opts["--class"] or "", 160), current, temp)
        if command in ("plan", "levelup"):
            opts, on = parse_args(rest, ["--class", "--rules", "--from", "--to", "--hp-gain", "--xp",
                                         "--hp-current", "--hp-temp", "--choices", "--class-text", "--total"], ["--milestone"])
            rules = opts["--rules"] if opts["--rules"] in WIKI else "2014"
            class_name = clean(opts["--class"] or "", 40)
            # From level 0: a new character's plan, or a class taken up by
            # multiclassing.
            level_from, level_to = whole(opts["--from"], 0, 20), whole(opts["--to"], 1, 20)
            if command == "plan":
                return cmd_plan(path, class_name, rules, level_from, level_to)
            xp = None if "--milestone" in on or opts["--xp"] is None else whole(opts["--xp"], 0, 10_000_000)
            hp_gain = whole(opts["--hp-gain"], 0, 400) if opts["--hp-gain"] is not None else 0
            current = whole(opts["--hp-current"], 0, 9999) if opts["--hp-current"] is not None else None
            temp = whole(opts["--hp-temp"], 0, 9999) if opts["--hp-temp"] is not None else None
            choices = parse_choices(opts["--choices"])
            total = whole(opts["--total"], 1, 20) if opts["--total"] is not None else None
            return cmd_levelup(path, class_name, rules, level_from, level_to, hp_gain, xp, current, temp, choices,
                               clean(opts["--class-text"] or "", 160), total)
    except (TypeError, ValueError, AttributeError, json.JSONDecodeError) as error:
        return fail("usage", error)
    return fail("usage", __doc__.strip().splitlines()[0])


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
