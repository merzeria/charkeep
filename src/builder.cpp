#include "builder.h"

#include "backend.h"
#include "character.h"

#include <QRandomGenerator>
#include <QRegularExpression>
#include <algorithm>

namespace {

const QStringList kAbilities{"str", "dex", "con", "int", "wis", "cha"};
const QString kCustom = QStringLiteral("custom");

QString cleanText(const QString &text, int limit = 60) {
    static const QRegularExpression control("[\\x00-\\x1f\\x7f]+");
    return QString(text).replace(control, " ").simplified().left(limit);
}

QStringList strings(const QJsonArray &list) {
    QStringList out;
    for (const QJsonValue &v : list)
        out << v.toString();
    return out;
}

// The sizes of the non-zero bonuses, largest first: {dex: 1, str: 2} is [2, 1].
QList<int> shape(const QJsonObject &bonuses) {
    QList<int> out;
    for (const QString &a : kAbilities)
        if (bonuses.value(a).toInt() > 0)
            out << bonuses.value(a).toInt();
    std::sort(out.begin(), out.end(), std::greater<int>());
    return out;
}

} // namespace

Builder::Builder(Backend *backend, QObject *parent) : QObject(parent), m_backend(backend) {
    // A lookup that ends without an answer found nothing, or couldn't ask.
    connect(m_backend, &Backend::loadingChanged, this, [this] {
        bool settled = false;
        for (const QString &kind : {QStringLiteral("species"), QStringLiteral("background")}) {
            if (m_lookups.value(kind) == "searching" && !m_backend->loading().contains("builder-" + kind)) {
                // Said beside the field, not in the window's error banner.
                m_lookups[kind] = m_backend->quietError() == "wiki-unavailable" ? "offline" : "missing";
                settled = true;
            }
        }
        if (settled)
            emit changed();
    });
}

void Builder::lookup(const QString &kind) {
    if (!m_active || (kind != "species" && kind != "background") || m_draft.value(kind).toString() != kCustom)
        return;
    const QString name = m_draft.value(kind + "Name").toString().simplified();
    if (name.isEmpty() || m_lookups.value(kind) == "searching")
        return;
    m_draft.remove(kind + "Wiki");
    m_draft.remove(kind + "Ref");
    m_lookups[kind] = "searching";
    emit changed();
    m_backend->runHelper("builder-" + kind, {kind, name}, [this, kind, name](const QJsonObject &reply) {
        // The name may have changed while the wiki answered.
        if (!m_active || m_draft.value(kind + "Name").toString().simplified() != name)
            return;
        m_draft[kind + "Wiki"] = reply.value(kind).toObject();
        m_lookups[kind] = "found";
        m_draft["bonuses"] = QJsonObject();
        m_draft["skills"] = QJsonArray();
        emit changed();
    }, true);
}

void Builder::pickEntry(const QString &kind, const QVariantMap &entry) {
    static const QStringList sources{"fandom", "wikidot", "open5e"};
    const QString name = cleanText(entry.value("name").toString());
    const QString from = entry.value("from").toString();
    const QString ref = entry.value("ref").toString().left(100);
    if (!m_active || (kind != "species" && kind != "background") || name.isEmpty() || ref.isEmpty()
        || !sources.contains(from))
        return;
    const QString key = from + ":" + ref;
    m_draft[kind] = kCustom;
    m_draft[kind + "Name"] = name;
    m_draft[kind + "Ref"] = key;
    m_draft.remove(kind + "Wiki");
    m_draft["bonuses"] = QJsonObject();
    m_draft["skills"] = QJsonArray();
    m_lookups[kind] = "searching";
    emit changed();
    m_backend->runHelper("builder-" + kind,
                         {"entry", ref, "--rules", m_draft.value("rules").toString(), "--from", from, "--kind", kind},
                         [this, kind, key](const QJsonObject &reply) {
        // Another may have been picked while this was read.
        if (!m_active || m_draft.value(kind + "Ref").toString() != key)
            return;
        m_draft[kind + "Wiki"] = reply.value("entry").toObject();
        m_lookups[kind] = "found";
        m_draft["bonuses"] = QJsonObject();
        m_draft["skills"] = QJsonArray();
        emit changed();
    }, true);
}

void Builder::start() {
    m_draft = QJsonObject{
        {"name", ""},          {"player", ""},           {"alignment", ""},
        {"rules", "2024"},     {"className", ""},        {"milestone", true},
        {"species", ""},       {"speciesName", ""},      {"background", ""},
        {"backgroundName", ""}, {"method", "array"},     {"rolled", QJsonArray()},
        {"bonuses", QJsonObject()}, {"skills", QJsonArray()}, {"kit", "kit"}, {"bgKit", "kit"},
        {"spells", QJsonArray()}, {"startLevel", 1},
    };
    resetScores();
    m_lookups.clear();
    m_step = 0;
    m_spells.clear();
    m_plan.clear();
    m_fetchedFor.clear();
    m_active = true;
    emit changed();
}

void Builder::cancel() {
    if (!m_active)
        return;
    m_active = false;
    emit changed();
}

QStringList Builder::steps() const {
    QStringList out{"basics", "species", "background", "abilities"};
    if (!bonusRule().value("patterns").toList().isEmpty())
        out << "bonuses";
    out << "skills";
    // A Fighter has its fighting style from level 1.
    if (!styleChoices().isEmpty() && Character::slug(m_draft.value("className").toString()) == "fighter")
        out << "style";
    out << "equipment";
    if (!m_plan.value("spellList").toString().isEmpty() && !m_spells.isEmpty())
        out << "spells";
    out << "review";
    return out;
}

void Builder::next() {
    if (!m_active || !canGoOn())
        return;
    if (stepName() == "review") {
        create();
        return;
    }
    m_step = std::min(m_step + 1, static_cast<int>(steps().size()) - 1);
    emit changed();
}

void Builder::back() {
    if (!m_active)
        return;
    if (m_step == 0) {
        cancel();
        return;
    }
    --m_step;
    emit changed();
}

QJsonObject Builder::classData() const { return Character::classData(m_draft.value("className").toString()); }

QStringList Builder::styleChoices() const {
    QStringList out;
    const QJsonObject draft{{"className", m_draft.value("className")}, {"rules", m_draft.value("rules")}};
    for (const QJsonValue &v : Character::styleOptions(draft))
        out << v.toString();
    return out;
}

QJsonObject Builder::speciesData() const {
    const QString name = m_draft.value("species").toString();
    if (name == kCustom)
        return m_draft.value("speciesWiki").toObject();
    for (const QJsonValue &v : Character::rules().value("species").toObject().value(m_draft.value("rules").toString()).toArray())
        if (v.toObject().value("name").toString() == name)
            return v.toObject();
    return {};
}

bool Builder::ownBackground() const {
    return m_draft.value("background").toString() == kCustom && backgroundData().value("skills").toArray().isEmpty();
}

QJsonObject Builder::backgroundData() const {
    const QString name = m_draft.value("background").toString();
    if (name == kCustom)
        return m_draft.value("backgroundWiki").toObject();
    for (const QJsonValue &v : Character::rules().value("backgrounds").toObject().value(m_draft.value("rules").toString()).toArray())
        if (v.toObject().value("name").toString() == name)
            return v.toObject();
    return {};
}

QVariantList Builder::classes() const {
    QVariantList out;
    const QJsonObject all = Character::rules().value("classes").toObject();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QJsonObject c = it.value().toObject();
        if (!Character::classInRules(it.key(), m_draft.value("rules").toString()))
            continue;
        const QString name = Character::classTitle(it.key());
        out << QVariantMap{{"name", name}, {"hitDie", c.value("hitDie").toInt()},
                           {"spellcasting", c.value("spellcasting").toString()},
                           {"saves", strings(c.value("saves").toArray())},
                           {"guide", Backend::guideFor(name, m_draft.value("rules").toString())}};
    }
    return out;
}

QVariantList Builder::species() const {
    return Character::rules().value("species").toObject().value(m_draft.value("rules").toString()).toArray().toVariantList();
}

QVariantList Builder::backgrounds() const {
    return Character::rules().value("backgrounds").toObject().value(m_draft.value("rules").toString()).toArray().toVariantList();
}

void Builder::set(const QString &key, const QVariant &value) {
    if (!m_active)
        return;
    static const QStringList texts{"name", "player", "alignment", "speciesName", "backgroundName"};
    if (texts.contains(key)) {
        // Kept as typed, trailing space and all, so the field doesn't fight
        // the typing; trimmed when the character is made.
        static const QRegularExpression control("[\\x00-\\x1f\\x7f]+");
        m_draft[key] = value.toString().replace(control, " ").left(key == "alignment" ? 30 : 60);
        if (key == "speciesName" || key == "backgroundName") {
            const QString kind = key == "speciesName" ? "species" : "background";
            m_draft.remove(kind + "Ref");
            if (m_draft.contains(kind + "Wiki") || !m_lookups.value(kind).toString().isEmpty()) {
                m_draft.remove(kind + "Wiki");
                m_lookups.remove(kind);
                m_draft["bonuses"] = QJsonObject();
            }
        }
    } else if (key == "rules") {
        const QString rules = value.toString() == "2014" ? "2014" : "2024";
        if (rules == m_draft.value("rules").toString())
            return;
        // Species, backgrounds and their bonuses differ between the two.
        m_draft["rules"] = rules;
        // A class only the other rules have (Blood Hunter, the Mystic) goes.
        if (!Character::classInRules(Character::slug(m_draft.value("className").toString()), rules))
            m_draft["className"] = "";
        m_draft["species"] = "";
        m_draft["background"] = "";
        m_draft["bonuses"] = QJsonObject();
        m_draft["skills"] = QJsonArray();
        m_draft["spells"] = QJsonArray();
        m_draft.remove("style");
        fetchClass();
    } else if (key == "className") {
        if (Character::classData(value.toString()).isEmpty()
            || !Character::classInRules(Character::slug(value.toString()), m_draft.value("rules").toString()))
            return;
        m_draft["className"] = value.toString();
        m_draft["skills"] = QJsonArray();
        m_draft.remove("style");
        m_draft["spells"] = QJsonArray();
        fetchClass();
    } else if (key == "startLevel") {
        m_draft["startLevel"] = std::clamp(value.toInt(), 1, 20);
    } else if (key == "milestone") {
        m_draft["milestone"] = value.toBool();
    } else if (key == "species" || key == "background") {
        const QString name = value.toString();
        bool known = name == kCustom;
        const QJsonArray list = Character::rules().value(key == "species" ? "species" : "backgrounds").toObject()
                                    .value(m_draft.value("rules").toString()).toArray();
        for (const QJsonValue &v : list)
            known = known || v.toObject().value("name").toString() == name;
        if (!known)
            return;
        m_draft[key] = name;
        m_draft.remove(key + "Ref");
        m_draft["bonuses"] = QJsonObject();
        m_draft["skills"] = QJsonArray();
    } else if (key == "method") {
        const QString method = value.toString();
        if (method != "array" && method != "pointbuy" && method != "roll" && method != "manual")
            return;
        m_draft["method"] = method;
        resetScores();
    } else if (key == "style") {
        if (!styleChoices().contains(value.toString()))
            return;
        m_draft["style"] = value.toString();
    } else if (key == "kit" || key == "bgKit") {
        m_draft[key] = value.toString() == "gold" ? "gold" : "kit";
    } else {
        return;
    }
    emit changed();
}

void Builder::resetScores() {
    const QString method = m_draft.value("method").toString();
    QJsonObject base;
    if (method == "manual") {
        // Scores rolled at the table, typed in: each starts at 10.
        for (const QString &a : kAbilities)
            base[a] = 10;
    } else if (method == "pointbuy") {
        for (const QString &a : kAbilities)
            base[a] = 8;
    } else {
        const QJsonArray pool = method == "roll" ? m_draft.value("rolled").toArray()
                                                 : Character::rules().value("standardArray").toArray();
        for (int i = 0; i < kAbilities.size(); ++i)
            base[kAbilities[i]] = pool.size() == 6 ? pool[i].toInt() : 10;
    }
    m_draft["base"] = base;
}

int Builder::rollsUsed() const {
    // A draft from before rerolls counts its roll as one.
    const int used = m_draft.value("rolls").toInt();
    return used ? used : (m_draft.value("rolled").toArray().size() == 6 ? 1 : 0);
}

void Builder::roll() {
    // Up to kMaxRolls rolls; each replaces the last, which is gone.
    if (!m_active || rollsUsed() >= kMaxRolls)
        return;
    const int used = rollsUsed();
    QJsonArray rolled;
    auto *random = QRandomGenerator::system();
    for (int i = 0; i < 6; ++i) {
        QList<int> dice;
        for (int d = 0; d < 4; ++d)
            dice << static_cast<int>(random->bounded(1, 7));
        std::sort(dice.begin(), dice.end());
        rolled.append(dice[1] + dice[2] + dice[3]);
    }
    m_draft["rolled"] = rolled;
    m_draft["rolls"] = used + 1;
    m_draft["method"] = "roll";
    resetScores();
    emit changed();
}

int Builder::pointsLeft() const {
    if (m_draft.value("method").toString() != "pointbuy")
        return 0;
    const QJsonObject cost = Character::rules().value("pointBuy").toObject().value("cost").toObject();
    int spent = 0;
    for (const QString &a : kAbilities)
        spent += cost.value(QString::number(m_draft.value("base").toObject().value(a).toInt())).toInt();
    return Character::rules().value("pointBuy").toObject().value("budget").toInt() - spent;
}

void Builder::setScore(const QString &ability, const QString &value) {
    if (!m_active || !kAbilities.contains(ability) || m_draft.value("method").toString() != "manual")
        return;
    bool ok = false;
    const int n = value.trimmed().toInt(&ok);
    if (!ok)
        return;
    QJsonObject base = m_draft.value("base").toObject();
    base[ability] = std::clamp(n, kManualLow, kManualHigh);
    m_draft["base"] = base;
    emit changed();
}

void Builder::changeScore(const QString &ability, int delta) {
    if (!m_active || !kAbilities.contains(ability) || delta == 0)
        return;
    QJsonObject base = m_draft.value("base").toObject();
    if (m_draft.value("method").toString() == "manual") {
        base[ability] = std::clamp(base.value(ability).toInt() + (delta > 0 ? 1 : -1), kManualLow, kManualHigh);
        m_draft["base"] = base;
        emit changed();
        return;
    }
    if (m_draft.value("method").toString() == "pointbuy") {
        const int now = base.value(ability).toInt();
        const int to = std::clamp(now + (delta > 0 ? 1 : -1), 8, 15);
        if (to == now)
            return;
        base[ability] = to;
        m_draft["base"] = base;
        if (pointsLeft() < 0) {
            base[ability] = now;
            m_draft["base"] = base;
            return;
        }
    } else {
        // An array or a roll keeps its six numbers: raising one swaps it
        // with the next higher number (lowering, the next lower), past any
        // equal to it, so a tie never swallows a press. Of two that hold
        // that number, the first in the abilities' order.
        const int mine = base.value(ability).toInt();
        QString with;
        for (const QString &a : kAbilities) {
            if (a == ability)
                continue;
            const int n = base.value(a).toInt();
            if (delta > 0 ? n <= mine : n >= mine)
                continue;
            if (with.isEmpty())
                with = a;
            else if (delta > 0 ? n < base.value(with).toInt() : n > base.value(with).toInt())
                with = a;
        }
        if (with.isEmpty())
            return;
        const QJsonValue mineValue = base.value(ability);
        base[ability] = base.value(with);
        base[with] = mineValue;
        m_draft["base"] = base;
    }
    emit changed();
}

QVariantMap Builder::bonusRule() const {
    const QString rules = m_draft.value("rules").toString();
    QJsonObject fixed;
    QStringList allowed;
    QVariantList patterns;
    const QVariantList twoOne{QVariantList{2, 1}, QVariantList{1, 1, 1}};
    if (rules == "2024") {
        // The 2024 rules put the increases on the background: its three, or
        // any for one of the player's own.
        allowed = strings(backgroundData().value("abilities").toArray());
        if (allowed.size() != 3 && m_draft.value("background").toString() == kCustom)
            allowed = kAbilities;
        if (!m_draft.value("background").toString().isEmpty())
            patterns = twoOne;
    } else if (m_draft.value("species").toString() == kCustom && !speciesData().contains("bonus")) {
        // One's own species, or one the wiki says raises any scores.
        allowed = kAbilities;
        patterns = twoOne;
    } else {
        const QJsonObject s = speciesData();
        fixed = s.value("bonus").toObject();
        const QJsonArray points = s.value("choose").toObject().value("points").toArray();
        if (!points.isEmpty()) {
            for (const QString &a : kAbilities)
                if (!fixed.contains(a))
                    allowed << a;
            patterns << points.toVariantList();
        }
    }
    const QJsonObject chosen = m_draft.value("bonuses").toObject();
    const QList<int> now = shape(chosen);
    bool valid = patterns.isEmpty();
    for (const QVariant &p : patterns) {
        QList<int> want;
        for (const QVariant &n : p.toList())
            want << n.toInt();
        valid = valid || want == now;
    }
    return {{"fixed", fixed.toVariantMap()}, {"allowed", allowed}, {"patterns", patterns},
            {"chosen", chosen.toVariantMap()}, {"valid", valid}};
}

void Builder::changeBonus(const QString &ability, int delta) {
    const QVariantMap rule = bonusRule();
    if (!m_active || !rule.value("allowed").toStringList().contains(ability))
        return;
    int most = 0, total = 0, count = 0;
    for (const QVariant &p : rule.value("patterns").toList()) {
        int sum = 0;
        for (const QVariant &n : p.toList()) {
            most = std::max(most, n.toInt());
            sum += n.toInt();
        }
        total = std::max(total, sum);
        count = std::max(count, static_cast<int>(p.toList().size()));
    }
    QJsonObject bonuses = m_draft.value("bonuses").toObject();
    const int to = std::clamp(bonuses.value(ability).toInt() + (delta > 0 ? 1 : -1), 0, most);
    QJsonObject trial = bonuses;
    if (to == 0)
        trial.remove(ability);
    else
        trial[ability] = to;
    int sum = 0;
    for (const QString &a : kAbilities)
        sum += trial.value(a).toInt();
    if (sum > total || shape(trial).size() > count || trial == bonuses)
        return;
    m_draft["bonuses"] = trial;
    emit changed();
}

QVariantMap Builder::scores() const {
    const QVariantMap rule = bonusRule();
    const QVariantMap fixed = rule.value("fixed").toMap();
    const QJsonObject chosen = m_draft.value("bonuses").toObject();
    QVariantMap out;
    for (const QString &a : kAbilities) {
        const int base = m_draft.value("base").toObject().value(a).toInt(10);
        const int bonus = fixed.value(a).toInt() + chosen.value(a).toInt();
        const int score = std::min(20, base + bonus);
        out[a] = QVariantMap{{"base", base}, {"bonus", bonus}, {"score", score}, {"mod", Character::modifier(score)}};
    }
    return out;
}

QStringList Builder::fixedSkills() const {
    QStringList out;
    if (!ownBackground())
        out << strings(backgroundData().value("skills").toArray());
    out << strings(speciesData().value("skills").toArray());
    out.removeDuplicates();
    return out;
}

QVariantMap Builder::skillRule() const {
    const QJsonObject cls = classData();
    const bool is2024 = m_draft.value("rules").toString() == "2024";
    QStringList classList = strings(cls.value(is2024 && cls.contains("skills2024") ? "skills2024" : "skills").toArray());
    const int classCount = cls.value("skillCount").toInt();
    const QJsonObject choose = speciesData().value("choose").toObject();
    int extraCount = choose.value("skills").toInt();
    QStringList extraList = strings(choose.value("skillsFrom").toArray());
    if (extraCount > 0 && extraList.isEmpty())
        extraList = strings(QJsonArray::fromStringList(Character::rules().value("skills").toObject().keys()));
    // A background of one's own brings two skills of any kind.
    if (ownBackground()) {
        extraCount += 2;
        extraList = Character::rules().value("skills").toObject().keys();
    }
    const QStringList fixed = fixedSkills();
    classList.removeIf([&](const QString &s) { return fixed.contains(s); });
    extraList.removeIf([&](const QString &s) { return fixed.contains(s); });
    return {{"fixed", fixed},
            {"classList", classList},
            {"classCount", classCount},
            {"extraList", extraList},
            {"extraCount", extraCount},
            {"chosen", strings(m_draft.value("skills").toArray())},
            {"required", classCount + extraCount}};
}

void Builder::toggleSkill(const QString &skill) {
    if (!m_active)
        return;
    const QVariantMap rule = skillRule();
    const QStringList classList = rule.value("classList").toStringList();
    const QStringList extraList = rule.value("extraList").toStringList();
    QStringList chosen = rule.value("chosen").toStringList();
    if (chosen.contains(skill)) {
        chosen.removeAll(skill);
    } else {
        if (!classList.contains(skill) && !extraList.contains(skill))
            return;
        QStringList trial = chosen;
        trial << skill;
        // Every pick has to fit a slot: the class's from its list, the
        // species' or background's from theirs.
        int onlyClass = 0, onlyExtra = 0;
        for (const QString &s : trial) {
            const bool c = classList.contains(s), e = extraList.contains(s);
            onlyClass += c && !e;
            onlyExtra += e && !c;
        }
        if (trial.size() > rule.value("required").toInt() || onlyClass > rule.value("classCount").toInt()
            || onlyExtra > rule.value("extraCount").toInt())
            return;
        chosen = trial;
    }
    m_draft["skills"] = QJsonArray::fromStringList(chosen);
    emit changed();
}

void Builder::toggleSpell(const QVariantMap &spell) {
    const QString name = cleanText(spell.value("name").toString());
    const int level = spell.value("level").toInt();
    if (!m_active || name.isEmpty() || level > std::max(1, m_plan.value("spellMax").toInt()))
        return;
    QJsonArray chosen = m_draft.value("spells").toArray();
    for (int i = 0; i < chosen.size(); ++i) {
        if (chosen[i].toObject().value("name").toString() == name) {
            chosen.removeAt(i);
            m_draft["spells"] = chosen;
            emit changed();
            return;
        }
    }
    if (chosen.size() >= 20)
        return;
    QJsonObject entry{{"name", name}, {"level", level}};
    for (const char *key : {"time", "range", "duration", "components"})
        entry[key] = cleanText(spell.value(key).toString(), 40);
    chosen.append(entry);
    m_draft["spells"] = chosen;
    emit changed();
}

bool Builder::canGoOn() const {
    const QString step = stepName();
    if (step == "basics")
        return !m_draft.value("name").toString().trimmed().isEmpty() && !classData().isEmpty();
    if (step == "species")
        return m_draft.value("species").toString() == kCustom ? !m_draft.value("speciesName").toString().trimmed().isEmpty()
                                                              : !speciesData().isEmpty();
    if (step == "background")
        return m_draft.value("background").toString() == kCustom
                   ? !m_draft.value("backgroundName").toString().trimmed().isEmpty()
                   : !backgroundData().isEmpty();
    if (step == "abilities")
        return m_draft.value("method").toString() != "roll" || m_draft.value("rolled").toArray().size() == 6;
    if (step == "bonuses")
        return bonusRule().value("valid").toBool();
    if (step == "style")
        return styleChoices().contains(m_draft.value("style").toString());
    if (step == "skills") {
        const QVariantMap rule = skillRule();
        QStringList pickable = rule.value("classList").toStringList() + rule.value("extraList").toStringList();
        pickable.removeDuplicates();
        const int available = static_cast<int>(pickable.size());
        return rule.value("chosen").toStringList().size() >= std::min(rule.value("required").toInt(), available);
    }
    return true;
}

int Builder::hp() const {
    const int die = classData().value("hitDie").toInt(8);
    const int con = scores().value("con").toMap().value("mod").toInt();
    const QString feat = backgroundData().value("feat").toString();
    const int tough = feat.isEmpty() ? 0 : Character::hpPerLevelOfFeat(feat, m_draft.value("rules").toString());
    return std::max(1, die + con + speciesData().value("hpPerLevel").toInt() + tough);
}

void Builder::fetchClass() {
    const QString className = m_draft.value("className").toString();
    const QString rules = m_draft.value("rules").toString();
    if (className.isEmpty() || m_fetchedFor == className + rules)
        return;
    m_fetchedFor = className + rules;
    m_plan.clear();
    m_spells.clear();
    const QString key = m_fetchedFor;
    m_backend->runHelper("builder-plan", {"plan", "-", "--class", className, "--rules", rules, "--from", "0", "--to", "1"},
                         [this, key, rules](const QJsonObject &reply) {
                             if (key != m_fetchedFor)
                                 return;
                             m_plan = reply.value("plan").toObject().toVariantMap();
                             emit changed();
                             const QString list = m_plan.value("spellList").toString();
                             if (list.isEmpty())
                                 return;
                             m_backend->runHelper("builder-spells", {"spells", list, "--rules", rules},
                                                  [this, key](const QJsonObject &spells) {
                                                      if (key != m_fetchedFor)
                                                          return;
                                                      m_spells = spells.value("spells").toArray().toVariantList();
                                                      emit changed();
                                                  });
                         });
}

QJsonObject Builder::character() const {
    const QString rules = m_draft.value("rules").toString();
    const QString className = m_draft.value("className").toString();
    const QJsonObject cls = classData();
    const QJsonObject sp = speciesData();
    const QJsonObject bg = backgroundData();
    // Of one's own, and not found on the wiki either.
    const bool customSpecies = m_draft.value("species").toString() == kCustom && sp.isEmpty();
    const bool customBackground = m_draft.value("background").toString() == kCustom && bg.isEmpty();

    QJsonObject abilities;
    const QVariantMap s = scores();
    for (const QString &a : kAbilities)
        abilities[a] = s.value(a).toMap().value("score").toInt();

    QJsonArray skills = QJsonArray::fromStringList(fixedSkills());
    for (const QJsonValue &v : m_draft.value("skills").toArray())
        if (!skills.contains(v))
            skills.append(v);

    QJsonArray features;
    for (const QVariant &level : m_plan.value("levels").toList())
        for (const QVariant &f : level.toMap().value("features").toList())
            features.append(QStringLiteral("%1: %2").arg(className, f.toString()));
    const QString speciesName = customSpecies ? cleanText(m_draft.value("speciesName").toString()) : sp.value("name").toString();
    for (const QJsonValue &t : sp.value("traits").toArray())
        features.append(QStringLiteral("%1: %2").arg(speciesName, t.toString()));
    for (const QJsonValue &v : sp.value("speeds").toArray())
        features.append(QStringLiteral("%1: %2 ft. %3 speed").arg(speciesName, v.toString().section(' ', 1),
                                                                   v.toString().section(' ', 0, 0)));

    QJsonArray feats;
    if (!customBackground && !bg.value("feat").toString().isEmpty())
        feats.append(bg.value("feat"));

    QJsonArray slotList;
    for (const QVariant &n : m_plan.value("slots").toList())
        slotList.append(n.toInt());

    QJsonObject build{
        {"species", speciesName},
        {"background", customBackground ? cleanText(m_draft.value("backgroundName").toString()) : bg.value("name").toString()},
        {"alignment", cleanText(m_draft.value("alignment").toString(), 30)},
        {"player", cleanText(m_draft.value("player").toString())},
        {"speed", sp.value("speed").toInt(30)},
        {"size", sp.value("size").toString("Medium")},
        {"carryLarger", sp.value("name").toString() == "Goliath" || sp.value("carryLarger").toBool()},
        {"ignoresLoading", sp.value("ignoresLoading").toBool()},
        {"abilities", abilities},
        {"saves", cls.value("saves")},
        {"skills", skills},
        {"expertise", QJsonArray()},
        {"tools", customBackground ? QString() : bg.value("tool").toString()},
        {"languages", bg.value("languages").toString().isEmpty() ? QStringLiteral("Common")
                                                                  : "Common; " + bg.value("languages").toString()},
        {"features", features},
        {"feats", feats},
        {"styles", styleChoices().contains(m_draft.value("style").toString()) && steps().contains("style")
                       ? QJsonArray{m_draft.value("style").toString()} : QJsonArray()},
        {"slots", slotList},
        {"spells", m_draft.value("spells")},
    };
    // What a species from the wiki trains, which the rules' list doesn't
    // know it by, and where it and the background were read.
    if (m_draft.value("species").toString() == kCustom && !sp.isEmpty()) {
        build["weapons"] = sp.value("weapons");
        build["armor"] = sp.value("armor");
        if (sp.value("hpPerLevel").toInt() > 0)
            build["hpPerLevel"] = sp.value("hpPerLevel").toInt();
    }
    QJsonObject sources;
    // Where a species or background from a wiki was read, to go back to.
    const auto linkable = [](const QString &url) {
        return url.size() < 300 && (url.startsWith("https://dnd-5e.fandom.com/") || url.startsWith("https://dnd2024.wikidot.com/"));
    };
    if (linkable(sp.value("url").toString()))
        sources["species"] = sp.value("url");
    if (linkable(bg.value("url").toString()))
        sources["background"] = bg.value("url");
    if (!sources.isEmpty())
        build["sources"] = sources;

    QJsonObject equipment;
    if (m_draft.value("kit").toString() == "kit") {
        equipment = Character::kit(className, rules);
    } else {
        equipment["coins"] = QJsonObject{{"gp", cls.value("startingGold").toInt()}};
    }
    // The background's belongings where the SRD lists them, or its gold.
    QJsonObject coins = equipment.value("coins").toObject();
    const bool bgKit = !customBackground && !bg.value("kit").toArray().isEmpty() && m_draft.value("bgKit").toString() != "gold";
    if (bgKit) {
        const QJsonObject extra = Character::kitOf(bg.value("kit").toArray(), rules);
        QJsonArray weapons = equipment.value("weapons").toArray();
        for (const QJsonValue &w : extra.value("weapons").toArray()) {
            bool stacked = false;
            for (int i = 0; i < weapons.size() && !stacked; ++i) {
                QJsonObject held = weapons[i].toObject();
                if (held.value("name") == w.toObject().value("name")) {
                    held["qty"] = held.value("qty").toInt(1) + w.toObject().value("qty").toInt(1);
                    weapons[i] = held;
                    stacked = true;
                }
            }
            if (!stacked)
                weapons.append(w);
        }
        equipment["weapons"] = weapons;
        QJsonArray items = equipment.value("items").toArray();
        for (const QJsonValue &it : extra.value("items").toArray()) {
            bool merged = false;
            for (int i = 0; i < items.size() && !merged; ++i) {
                QJsonObject have = items[i].toObject();
                if (have.value("name") == it.toObject().value("name")) {
                    have["qty"] = have.value("qty").toInt() + it.toObject().value("qty").toInt();
                    items[i] = have;
                    merged = true;
                }
            }
            if (!merged)
                items.append(it);
        }
        equipment["items"] = items;
        coins["gp"] = coins.value("gp").toInt() + bg.value("kitGold").toInt();
    } else {
        coins["gp"] = coins.value("gp").toInt() + (rules == "2024" ? 50 : 10);
    }
    equipment["coins"] = coins;

    return QJsonObject{{"name", cleanText(m_draft.value("name").toString())},
                       {"className", className},
                       {"rules", rules},
                       {"milestone", m_draft.value("milestone").toBool()},
                       {"level", 1},
                       {"sheetLevel", 1},
                       {"xp", 0},
                       {"hp", QJsonObject{{"max", hp()}, {"current", hp()}}},
                       {"build", build},
                       {"equipment", equipment}};
}

QVariantMap Builder::preview() const {
    if (!m_active || classData().isEmpty())
        return {};
    return Character::derive(character()).toVariantMap();
}

QString Builder::create() {
    if (!m_active)
        return {};
    QVariantMap c = character().toVariantMap();
    c["hp"] = hp();
    c["startLevel"] = m_draft.value("startLevel").toInt(1);
    const QString id = m_backend->addCharacter(c);
    if (!id.isEmpty()) {
        m_active = false;
        emit changed();
    }
    return id;
}
