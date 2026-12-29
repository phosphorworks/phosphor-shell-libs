// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "shortcutreferencestore.h"

#include <QCoreApplication>
#include <QHash>
#include <QKeySequence>
#include <QMetaType>
#include <QSet>
#include <QVarLengthArray>

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

namespace PhosphorShellDashboard {
namespace {

struct GroupSpec
{
    const char* id;
    const char* label;
    const char* icon;
};

constexpr std::array<GroupSpec, ShortcutReferenceStore::kGroupCount> kGroups{{
    {"focus", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Focus"), "eye"},
    {"arrange", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Arrange"), "grid"},
    {"zones", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Zones"), "grid"},
    {"columns", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Columns"), "grid"},
    {"sizing", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Sizing"), "tune"},
    {"view", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "View"), "eye"},
    {"tabs", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Tabs"), "folder"},
    {"column-size", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Column size"), "tune"},
    {"window-size", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Window size"), "tune"},
    {"layouts", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Layouts"), "grid"},
    {"general", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "General"), "keyboard"},
    {"virtual-screens", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Virtual screens"), "grid"},
    {"shell", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Shell"), "keyboard"},
}};

struct FamilySpec
{
    const char* prefix;
    const char* label;
    bool digits;
};

constexpr std::array<FamilySpec, ShortcutReferenceStore::kFamilyCount> kFamilies{{
    {"focus_zone_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Focus a window"), false},
    {"move_window_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Move a window"), false},
    {"swap_window_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Swap two windows"), false},
    {"span_window_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Extend or shrink a span"), false},
    {"swap_virtual_screen_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Swap virtual screens"), false},
    {"snap_to_zone_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Move to numbered slot"), true},
    {"quick_layout_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Quick layout / template"), true},
    {"scroll_focus_tab_", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Focus numbered tab"), true},
}};

QString translated(const char* source)
{
    return QCoreApplication::translate("PhosphorShellDashboard", source);
}

bool isValidIdentifier(QStringView value) noexcept
{
    if (value.isEmpty()) {
        return false;
    }
    const auto isAlphaNum = [](char16_t ch) constexpr noexcept {
        return (ch >= u'a' && ch <= u'z') || (ch >= u'0' && ch <= u'9');
    };
    if (!isAlphaNum(value.at(0).unicode())) {
        return false;
    }
    for (qsizetype i = 1; i < value.size(); ++i) {
        const char16_t ch = value.at(i).unicode();
        if (!isAlphaNum(ch) && ch != u'-') {
            return false;
        }
    }
    return true;
}

QString humanizeScopeId(const QString& id)
{
    if (id.isEmpty()) {
        return {};
    }
    QString out = id;
    out.replace(QLatin1Char('-'), QLatin1Char(' '));
    out[0] = out[0].toUpper();
    return out;
}

QString defaultLabelForScope(const QString& scopeId)
{
    if (scopeId == QLatin1String("tiling")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Tiling"));
    }
    if (scopeId == QLatin1String("scrolling")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Scrolling"));
    }
    if (scopeId == QLatin1String("snapping")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Snapping"));
    }
    if (scopeId == QLatin1String("general")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "General"));
    }
    if (scopeId == QLatin1String("shell")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Shell"));
    }
    return humanizeScopeId(scopeId);
}

QString sectionIconForMode(const QString& scopeId, const QString& rawIcon)
{
    const QString trimmed = rawIcon.trimmed();
    if (trimmed == QLatin1String("view-grid-symbolic")) {
        return QStringLiteral("zones");
    }
    if (trimmed == QLatin1String("view-split-left-right")) {
        return QStringLiteral("tiling");
    }
    if (trimmed == QLatin1String("view-column")) {
        return QStringLiteral("scrolling");
    }
    if (trimmed == QLatin1String("view-fullscreen")) {
        return QStringLiteral("fullscreen");
    }
    if (!trimmed.isEmpty()) {
        return trimmed;
    }
    if (scopeId == QLatin1String("tiling")) {
        return QStringLiteral("tiling");
    }
    if (scopeId == QLatin1String("scrolling")) {
        return QStringLiteral("scrolling");
    }
    if (scopeId == QLatin1String("snapping")) {
        return QStringLiteral("zones");
    }
    return QStringLiteral("grid");
}

bool isWordChar(QChar ch) noexcept
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_');
}

QStringList splitTriggerParts(const QString& trigger)
{
    // The final plus is a key, not a separator (Meta++).
    if (trigger.endsWith(QLatin1String("++"))) {
        auto result = trigger.chopped(2).split(QLatin1Char('+'), Qt::SkipEmptyParts);
        result.append(QStringLiteral("+"));
        return result;
    }
    if (trigger == QLatin1String("+")) {
        return {trigger};
    }
    auto result = trigger.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    for (auto& part : result) {
        part = part.trimmed();
    }
    return result;
}

bool isModifierToken(QStringView token) noexcept
{
    return token == QLatin1String("meta") || token == QLatin1String("ctrl") || token == QLatin1String("alt")
        || token == QLatin1String("shift") || token == QLatin1String("num");
}

bool isDirectionToken(QStringView token) noexcept
{
    return token == QLatin1String("left") || token == QLatin1String("right") || token == QLatin1String("up")
        || token == QLatin1String("down");
}

bool isNamedKeyToken(QStringView token) noexcept
{
    static constexpr std::array<QLatin1StringView, 17> kNamedKeys{{
        QLatin1StringView("enter"),
        QLatin1StringView("esc"),
        QLatin1StringView("pgup"),
        QLatin1StringView("pgdown"),
        QLatin1StringView("home"),
        QLatin1StringView("end"),
        QLatin1StringView("tab"),
        QLatin1StringView("space"),
        QLatin1StringView("+"),
        QLatin1StringView("backspace"),
        QLatin1StringView("delete"),
        QLatin1StringView("insert"),
        QLatin1StringView("backtab"),
        QLatin1StringView("capslock"),
        QLatin1StringView("numlock"),
        QLatin1StringView("pause"),
        QLatin1StringView("print"),
    }};
    return std::any_of(kNamedKeys.begin(), kNamedKeys.end(), [token](QLatin1StringView key) {
        return token == key;
    });
}

bool isFunctionKeyToken(QStringView token) noexcept
{
    if (token.size() < 2 || token.size() > 3 || token[0] != QLatin1Char('f')) {
        return false;
    }
    const QChar d1 = token[1];
    if (d1 < QLatin1Char('1') || d1 > QLatin1Char('9')) {
        return false;
    }
    if (token.size() == 2) {
        return true;
    }
    const QChar d2 = token[2];
    if (d2 < QLatin1Char('0') || d2 > QLatin1Char('9')) {
        return false;
    }
    const int num = (d1.unicode() - '0') * 10 + (d2.unicode() - '0');
    return num >= 10 && num <= 35;
}

ShortcutGroup groupFor(const QVariantMap& row, const QString& id, bool isExternal)
{
    if (isExternal) {
        return ShortcutGroup::Shell;
    }
    if (id.startsWith(QLatin1String("swap_virtual_screen_"))
        || id.startsWith(QLatin1String("rotate_virtual_screens_"))) {
        return ShortcutGroup::VirtualScreens;
    }
    if (id.startsWith(QLatin1String("scroll_focus_tab_")) || id.startsWith(QLatin1String("scroll_cycle_tab"))
        || id == QLatin1String("scroll_toggle_column_tabbed")) {
        return ShortcutGroup::Tabs;
    }
    if (id.startsWith(QLatin1String("focus_")) || id.startsWith(QLatin1String("cycle_window_"))
        || id.startsWith(QLatin1String("scroll_focus_")) || id == QLatin1String("scroll_switch_focus_float_tiling")) {
        return ShortcutGroup::Focus;
    }
    if (id.startsWith(QLatin1String("move_window_")) || id.startsWith(QLatin1String("swap_window_"))
        || id.startsWith(QLatin1String("snap_to_zone_")) || id.startsWith(QLatin1String("rotate_windows_"))
        || id == QLatin1String("swap_master") || id == QLatin1String("toggle_window_float")) {
        return ShortcutGroup::Arrange;
    }
    if (id.startsWith(QLatin1String("span_window_")) || id == QLatin1String("push_to_empty_zone")) {
        return ShortcutGroup::Zones;
    }
    if (id == QLatin1String("restore_window_size") || id == QLatin1String("retile")
        || id.contains(QLatin1String("master_ratio")) || id.contains(QLatin1String("master_count"))) {
        return ShortcutGroup::Sizing;
    }
    if (id.startsWith(QLatin1String("scroll_center_")) || id.startsWith(QLatin1String("scroll_view_"))
        || id == QLatin1String("scroll_toggle_windowed_fullscreen")) {
        return ShortcutGroup::View;
    }
    if (id.contains(QLatin1String("window_height")) || id == QLatin1String("scroll_expand_window")) {
        return ShortcutGroup::WindowSize;
    }
    if (id.contains(QLatin1String("column_width")) || id == QLatin1String("scroll_maximize_column")
        || id == QLatin1String("scroll_maximize_to_edges") || id == QLatin1String("scroll_expand_column")) {
        return ShortcutGroup::ColumnSize;
    }
    if (id.startsWith(QLatin1String("scroll_"))) {
        return ShortcutGroup::Columns;
    }
    if (row.value(QLatin1String("mode")).toString() == QLatin1String("layouts")
        || id == QLatin1String("toggle_autotile") || id == QLatin1String("resnap_to_new_layout")
        || id == QLatin1String("snap_all_windows")) {
        return ShortcutGroup::Layouts;
    }
    return ShortcutGroup::General;
}

} // namespace

// Helper definitions continue inside PhosphorShellDashboard.
namespace {

int8_t familyFor(const QString& id) noexcept
{
    for (std::size_t i = 0; i < kFamilies.size(); ++i) {
        const auto prefix = QLatin1StringView(kFamilies[i].prefix);
        if (!id.startsWith(prefix)) {
            continue;
        }
        const QStringView suffix = QStringView(id).sliced(prefix.size());
        if (kFamilies[i].digits) {
            if (suffix.size() == 1 && suffix[0] >= QLatin1Char('1') && suffix[0] <= QLatin1Char('9')) {
                return static_cast<int8_t>(i);
            }
        } else if (isDirectionToken(suffix)) {
            return static_cast<int8_t>(i);
        }
    }
    return -1;
}

int referenceOrder(const QString& id)
{
    static const QHash<QString, int> order = [] {
        QHash<QString, int> result;
        int next = 0;
        for (const auto& family : kFamilies) {
            const QString prefix = QString::fromLatin1(family.prefix);
            if (family.digits) {
                for (int number = 1; number <= 9; ++number) {
                    result.insert(prefix + QString::number(number), next++);
                }
            } else {
                for (const auto* direction : {"left", "right", "up", "down"}) {
                    result.insert(prefix + QString::fromLatin1(direction), next++);
                }
            }
        }
        constexpr const char* actions[] = {
            "focus_master",
            "swap_master",
            "increase_master_ratio",
            "decrease_master_ratio",
            "increase_master_count",
            "decrease_master_count",
            "toggle_window_float",
            "scroll_switch_focus_float_tiling",
            "restore_window_size",
            "retile",
            "push_to_empty_zone",
            "cycle_window_forward",
            "cycle_window_backward",
            "rotate_windows_clockwise",
            "rotate_windows_counterclockwise",
            "toggle_autotile",
            "layout_picker",
            "previous_layout",
            "next_layout",
            "toggle_layout_lock",
            "resnap_to_new_layout",
            "snap_all_windows",
            "open_editor",
            "open_settings",
            "toggle_cheatsheet",
            "rotate_virtual_screens_clockwise",
            "rotate_virtual_screens_counterclockwise",
            "scroll_focus_column_first",
            "scroll_focus_column_last",
            "scroll_focus_window_top",
            "scroll_focus_window_bottom",
            "scroll_focus_column_left",
            "scroll_focus_column_right",
            "scroll_focus_column_left_or_last",
            "scroll_focus_column_right_or_first",
            "scroll_move_column_to_first",
            "scroll_move_column_to_last",
            "scroll_consume_window",
            "scroll_expel_window",
            "scroll_consume_or_expel_left",
            "scroll_consume_or_expel_right",
            "scroll_move_to_floating",
            "scroll_move_to_tiling",
            "scroll_center_column",
            "scroll_center_visible_columns",
            "scroll_view_page_back",
            "scroll_view_page_forward",
            "scroll_toggle_windowed_fullscreen",
            "scroll_toggle_column_tabbed",
            "scroll_cycle_tab",
            "scroll_cycle_tab_back",
            "scroll_cycle_column_width",
            "scroll_cycle_column_width_back",
            "scroll_increase_column_width",
            "scroll_decrease_column_width",
            "scroll_maximize_column",
            "scroll_maximize_to_edges",
            "scroll_expand_column",
            "scroll_minimize_column_width",
            "scroll_equalize_column_widths",
            "scroll_cycle_window_height",
            "scroll_cycle_window_height_back",
            "scroll_increase_window_height",
            "scroll_decrease_window_height",
            "scroll_maximize_window_height",
            "scroll_expand_window",
            "scroll_minimize_window_height",
            "scroll_equalize_window_heights",
            "launcher.toggle",
            "dashboard.toggle",
            "panels.quick-settings",
            "panels.notifications",
            "panels.power",
            "panels.appearance",
            "lock.lock",
            "cheatsheet.toggle",
        };
        for (const auto* action : actions) {
            result.insert(QString::fromLatin1(action), next++);
        }
        return result;
    }();
    return order.value(id, -1);
}

QStringList extractShellTriggers(const QVariant& value)
{
    QStringList result;
    QSet<QString> seen;
    auto appendUnique = [&result, &seen](const QString& entry) {
        const QString trimmed = entry.trimmed();
        if (trimmed.isEmpty() || seen.contains(trimmed)) {
            return;
        }
        seen.insert(trimmed);
        result.append(trimmed);
    };

    const int typeId = value.typeId();
    if (typeId == QMetaType::QStringList) {
        const QStringList list = value.toStringList();
        result.reserve(list.size());
        seen.reserve(list.size());
        for (const auto& entry : list) {
            appendUnique(entry);
        }
    } else if (typeId == QMetaType::QVariantList) {
        const QVariantList list = value.toList();
        result.reserve(list.size());
        seen.reserve(list.size());
        for (const auto& item : list) {
            if (item.typeId() == QMetaType::QString) {
                appendUnique(item.toString());
            }
        }
    }
    return result;
}

QVariantList buildShellRows(const QVariantMap& shellBindings, bool overviewAvailable)
{
    constexpr std::pair<const char*, const char*> actions[] = {
        {"launcher.toggle", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Launcher")},
        {"dashboard.toggle", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Workspace overview")},
        {"panels.quick-settings", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Quick settings")},
        {"panels.notifications", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Notification center")},
        {"panels.power", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Session menu")},
        {"panels.appearance", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Appearance")},
        {"lock.lock", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Lock session")},
        {"cheatsheet.toggle", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Shell shortcut reference")},
    };
    const QString unassignedDesc = translated(QT_TRANSLATE_NOOP(
        "PhosphorShellDashboard", "Assign this shell action in your compositor’s shortcut configuration."));
    const QString assignedDesc =
        translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Configured in your compositor’s shortcut settings."));
    QVariantList rows;
    rows.reserve(static_cast<qsizetype>(std::size(actions)));
    for (const auto& [id, label] : actions) {
        const QString actionId = QString::fromLatin1(id);
        if (!overviewAvailable && actionId == QLatin1String("dashboard.toggle")) {
            continue;
        }
        const QStringList triggers = extractShellTriggers(shellBindings.value(actionId));
        rows.append(QVariantMap{
            {QStringLiteral("id"), actionId},
            {QStringLiteral("label"), translated(label)},
            {QStringLiteral("description"), triggers.isEmpty() ? unassignedDesc : assignedDesc},
            {QStringLiteral("mode"), QStringLiteral("shell")},
            {QStringLiteral("external"), true},
            {QStringLiteral("triggers"), triggers},
        });
    }
    return rows;
}

Qt::Key expectedKeyForFamilyMember(const FamilySpec& family, const QString& id) noexcept
{
    const auto prefixLen = static_cast<qsizetype>(std::strlen(family.prefix));
    const QStringView suffix = QStringView(id).sliced(prefixLen);
    if (family.digits) {
        if (suffix.size() == 1 && suffix[0] >= QLatin1Char('1') && suffix[0] <= QLatin1Char('9')) {
            return static_cast<Qt::Key>(Qt::Key_0 + (suffix[0].unicode() - '0'));
        }
        return Qt::Key_unknown;
    }
    if (suffix == QLatin1String("left")) {
        return Qt::Key_Left;
    }
    if (suffix == QLatin1String("right")) {
        return Qt::Key_Right;
    }
    if (suffix == QLatin1String("up")) {
        return Qt::Key_Up;
    }
    if (suffix == QLatin1String("down")) {
        return Qt::Key_Down;
    }
    return Qt::Key_unknown;
}

QString buildHaystack(const QString& label, const QString& id, const QString& description, const QString& mode,
                      const QString& category, const GroupSpec& group, bool unassigned)
{
    QString raw;
    raw.reserve(label.size() + id.size() + description.size() + mode.size() + category.size() + 64);
    raw += label;
    raw += QLatin1Char(' ');
    raw += id;
    raw += QLatin1Char(' ');
    raw += description;
    raw += QLatin1Char(' ');
    raw += mode;
    raw += QLatin1Char(' ');
    raw += category;
    raw += QLatin1Char(' ');
    raw += translated(group.label);
    raw += QLatin1Char(' ');
    raw += QLatin1StringView(group.id);
    if (unassigned) {
        raw += QLatin1StringView(" unassigned ");
        raw += translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Unassigned"));
    }
    return ShortcutReferenceStore::normalizeText(std::move(raw));
}

QStringView aliasReplacement(QStringView word) noexcept
{
    if (word == QLatin1String("windows") || word == QLatin1String("super") || word == QLatin1String("win")) {
        return u"meta";
    }
    if (word == QLatin1String("control")) {
        return u"ctrl";
    }
    if (word == QLatin1String("option")) {
        return u"alt";
    }
    if (word == QLatin1String("return")) {
        return u"enter";
    }
    if (word == QLatin1String("escape")) {
        return u"esc";
    }
    if (word == QLatin1String("pageup")) {
        return u"pgup";
    }
    if (word == QLatin1String("pagedown") || word == QLatin1String("pgdn")) {
        return u"pgdown";
    }
    if (word == QLatin1String("autotile")) {
        return u"tiling";
    }
    if (word == QLatin1String("plus")) {
        return u"+";
    }
    if (word == QLatin1String("del")) {
        return u"delete";
    }
    if (word == QLatin1String("ins")) {
        return u"insert";
    }
    return {};
}

} // namespace

ShortcutReferenceStore::ShortcutReferenceStore()
{
    rebuildIndex();
}

QString ShortcutReferenceStore::canonicalScopeId(const QString& scope)
{
    const QString normalized = scope.trimmed().toLower();
    if (normalized.isEmpty() || normalized == QLatin1String("all") || normalized == QLatin1String("layouts")
        || normalized == QLatin1String("managed") || normalized == QLatin1String("off")
        || normalized == QLatin1String("none")) {
        return {};
    }
    if (normalized == QLatin1String("autotile")) {
        return QStringLiteral("tiling");
    }
    return isValidIdentifier(normalized) ? normalized : QString();
}

ShortcutReferenceStore::ScopeIndex ShortcutReferenceStore::resolveScope(const QString& scope) const
{
    if (const auto it = m_scopeLookup.constFind(scope); it != m_scopeLookup.cend()) {
        return it.value();
    }
    const QString normalized = canonicalScopeId(scope);
    if (normalized.isEmpty()) {
        return kInvalidScope;
    }
    return m_scopeLookup.value(normalized, kInvalidScope);
}

uint64_t ShortcutReferenceStore::computeScopeMask(const QString& mode, ShortcutGroup group) const
{
    const uint64_t generalBit = m_generalScopeIndex < kMaxScopes ? (uint64_t{1} << m_generalScopeIndex) : 0;
    const uint64_t shellBit = m_shellScopeIndex < kMaxScopes ? (uint64_t{1} << m_shellScopeIndex) : 0;
    if (group == ShortcutGroup::Shell) {
        return shellBit;
    }
    const QString lowered = mode.trimmed().toLower();
    if (lowered == QLatin1String("all") || lowered == QLatin1String("layouts")) {
        if (group == ShortcutGroup::General || group == ShortcutGroup::VirtualScreens) {
            return generalBit;
        }
        return m_placementScopesMask;
    }
    if (lowered == QLatin1String("managed")) {
        return m_managedScopesMask;
    }
    if (lowered.isEmpty() || lowered == QLatin1String("general")) {
        return generalBit;
    }
    const ScopeIndex idx = resolveScope(lowered);
    if (idx != kInvalidScope && idx != m_generalScopeIndex && idx != m_shellScopeIndex) {
        return uint64_t{1} << idx;
    }
    return m_modesKnown ? uint64_t{0} : generalBit;
}

QString ShortcutReferenceStore::fallbackDescription(const QString& mode, ShortcutGroup group) const
{
    if (mode == QLatin1String("autotile") || mode == QLatin1String("tiling")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard",
                                            "Available with tiling algorithms that support a master area."));
    }
    if (group == ShortcutGroup::ColumnSize || group == ShortcutGroup::WindowSize) {
        return translated(
            QT_TRANSLATE_NOOP("PhosphorShellDashboard",
                              "Column size follows the strip’s axis. Window size follows the axis inside a column."));
    }
    if (mode == QLatin1String("managed")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Available in tiling and scrolling."));
    }
    if (mode == QLatin1String("snapping")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Available in snapping."));
    }
    if (mode == QLatin1String("scrolling")) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Available in scrolling."));
    }
    const ScopeIndex idx = resolveScope(mode);
    if (idx != kInvalidScope && idx != m_generalScopeIndex && idx != m_shellScopeIndex && idx < m_scopeLabels.size()) {
        return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Available in %1.")).arg(m_scopeLabels[idx]);
    }
    return translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Available in all placement modes."));
}

namespace {
struct MediaKey
{
    const char* name;
    const char* label;
};

// The names after the "XF86" prefix.
constexpr std::array kMediaKeys{
    MediaKey{"AudioRaiseVolume", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Volume up")},
    MediaKey{"AudioLowerVolume", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Volume down")},
    MediaKey{"AudioMute", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Mute")},
    MediaKey{"AudioMicMute", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Mic mute")},
    MediaKey{"AudioPlay", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Play")},
    MediaKey{"AudioPause", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Pause")},
    MediaKey{"AudioStop", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Stop")},
    MediaKey{"AudioNext", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Next")},
    MediaKey{"AudioPrev", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Previous")},
    MediaKey{"MonBrightnessUp", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Brightness up")},
    MediaKey{"MonBrightnessDown", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Brightness down")},
    MediaKey{"KbdBrightnessUp", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Keyboard light up")},
    MediaKey{"KbdBrightnessDown", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Keyboard light down")},
    MediaKey{"KbdLightOnOff", QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Keyboard light")},
};

// The words of an "XF86" key name: "Volume up" for XF86AudioRaiseVolume. A key
// that is not in the table keeps its own name, split into words.
QString mediaKeyLabel(QStringView name)
{
    for (const MediaKey& key : kMediaKeys) {
        if (name == QLatin1StringView(key.name)) {
            return translated(key.label);
        }
    }
    QString out;
    for (qsizetype i = 0; i < name.size(); ++i) {
        const QChar ch = name[i];
        const bool word = i > 0 && ch.isUpper() && name[i - 1].isLower();
        if (word) {
            out += u' ';
        }
        out += word ? ch.toLower() : ch;
    }
    return out;
}
} // namespace

QStringList ShortcutReferenceStore::keyPartsForTrigger(const QString& trigger)
{
    auto result = splitTriggerParts(trigger);
    for (auto& part : result) {
        if (part == QLatin1String("Left")) {
            part = QStringLiteral("←");
        } else if (part == QLatin1String("Right")) {
            part = QStringLiteral("→");
        } else if (part == QLatin1String("Up")) {
            part = QStringLiteral("↑");
        } else if (part == QLatin1String("Down")) {
            part = QStringLiteral("↓");
        } else if (part == QLatin1String("Return") || part == QLatin1String("Enter")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Enter"));
        } else if (part == QLatin1String("Escape")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Esc"));
        } else if (part == QLatin1String("PgDown")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "PgDn"));
        } else if (part == QLatin1String("Space")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Space"));
        } else if (part == QLatin1String("Ctrl")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Ctrl"));
        } else if (part == QLatin1String("Meta")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Meta"));
        } else if (part == QLatin1String("Alt")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Alt"));
        } else if (part == QLatin1String("Shift")) {
            part = translated(QT_TRANSLATE_NOOP("PhosphorShellDashboard", "Shift"));
        } else if (part.size() > 4 && part.startsWith(QLatin1String("XF86"))) {
            part = mediaKeyLabel(QStringView(part).sliced(4));
        }
    }
    return result;
}

QString ShortcutReferenceStore::normalizeText(QString text)
{
    const QString folded = std::move(text).toCaseFolded();
    const QStringView view(folded);
    QString out;
    out.reserve(folded.size() + 16);

    qsizetype i = 0;
    const qsizetype n = view.size();
    while (i < n) {
        const QChar ch = view[i];
        if (ch == QChar(0x2190)) {
            out += QLatin1StringView("left");
            ++i;
            continue;
        }
        if (ch == QChar(0x2192)) {
            out += QLatin1StringView("right");
            ++i;
            continue;
        }
        if (ch == QChar(0x2191)) {
            out += QLatin1StringView("up");
            ++i;
            continue;
        }
        if (ch == QChar(0x2193)) {
            out += QLatin1StringView("down");
            ++i;
            continue;
        }

        if (!isWordChar(ch)) {
            out += ch;
            ++i;
            continue;
        }

        // Scan maximal word span [i, wordEnd).
        qsizetype wordEnd = i + 1;
        while (wordEnd < n && isWordChar(view[wordEnd])) {
            ++wordEnd;
        }
        const QStringView word = view.sliced(i, wordEnd - i);

        // Two-word aliases: "windows key", "page up", "page down" (single ASCII space between words).
        if ((word == QLatin1String("windows") || word == QLatin1String("page")) && wordEnd + 1 < n
            && view[wordEnd] == QLatin1Char(' ') && isWordChar(view[wordEnd + 1])) {
            qsizetype nextEnd = wordEnd + 2;
            while (nextEnd < n && isWordChar(view[nextEnd])) {
                ++nextEnd;
            }
            const QStringView nextWord = view.sliced(wordEnd + 1, nextEnd - (wordEnd + 1));
            if (word == QLatin1String("windows") && nextWord == QLatin1String("key")) {
                out += QLatin1StringView("meta");
                i = nextEnd;
                continue;
            }
            if (word == QLatin1String("page") && nextWord == QLatin1String("up")) {
                out += QLatin1StringView("pgup");
                i = nextEnd;
                continue;
            }
            if (word == QLatin1String("page") && nextWord == QLatin1String("down")) {
                out += QLatin1StringView("pgdown");
                i = nextEnd;
                continue;
            }
        }

        const QStringView repl = aliasReplacement(word);
        out += repl.isEmpty() ? word : repl;
        i = wordEnd;
    }

    return out;
}

void ShortcutReferenceStore::parseQuery(const QString& query, ShortcutParsedQuery& out)
{
    out.clear();
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }

    const QString normalizedQuery = normalizeText(trimmed);
    if (normalizedQuery.isEmpty()) {
        return;
    }

    QVarLengthArray<QStringView, 8> tokens;
    const QStringView view(normalizedQuery);
    qsizetype i = 0;
    const qsizetype n = view.size();
    while (i < n) {
        while (i < n && (view[i].isSpace() || view[i] == QLatin1Char('+'))) {
            ++i;
        }
        const qsizetype start = i;
        while (i < n && !view[i].isSpace() && view[i] != QLatin1Char('+')) {
            ++i;
        }
        if (i > start) {
            tokens.append(view.sliced(start, i - start));
        }
    }

    static constexpr QStringView kPlusToken = u"+";
    if (normalizedQuery.endsWith(QLatin1String("++")) || normalizedQuery == QLatin1String("+")
        || normalizedQuery.endsWith(QLatin1String(" +"))) {
        tokens.append(kPlusToken);
    }

    if (tokens.isEmpty()) {
        return;
    }

    out.empty = false;
    const bool hasModifier = std::any_of(tokens.begin(), tokens.end(), [](QStringView token) {
        return isModifierToken(token);
    });

    for (const QStringView token : tokens) {
        const bool isKey = isModifierToken(token) || isNamedKeyToken(token) || isFunctionKeyToken(token)
            || (hasModifier && (token.size() == 1 || isDirectionToken(token)));
        if (isKey) {
            out.keys.push_back(token.toString());
        } else {
            out.words.push_back(token.toString());
        }
    }
}

void ShortcutReferenceStore::setSourceRows(const QVariantList& nativeRows)
{
    m_nativeRows = nativeRows;
    rebuildIndex();
}

void ShortcutReferenceStore::setShellBindings(const QVariantMap& shellBindings)
{
    m_shellBindings = shellBindings;
    rebuildIndex();
}

void ShortcutReferenceStore::setOverviewAvailable(bool available)
{
    m_overviewAvailable = available;
    rebuildIndex();
}

void ShortcutReferenceStore::setAvailableModes(const QVariantList& modes, bool modesKnown)
{
    m_availableModes = modes;
    m_modesKnown = modesKnown;
    rebuildIndex();
}

void ShortcutReferenceStore::retranslate()
{
    rebuildIndex();
}

void ShortcutReferenceStore::rebuildScopes()
{
    m_scopeIds.clear();
    m_scopeLabels.clear();
    m_scopeLookup.clear();
    m_sections.clear();
    m_scrollingScopeIndex = kInvalidScope;
    m_generalScopeIndex = kInvalidScope;
    m_shellScopeIndex = kInvalidScope;
    m_placementScopesMask = 0;
    m_managedScopesMask = 0;

    QHash<QString, ScopeIndex> primaryLookup;
    std::vector<std::pair<QString, ScopeIndex>> pendingAliases;
    const auto registerScope = [this, &primaryLookup, &pendingAliases](const QString& scopeId, const QString& label,
                                                                       const QString& icon, bool isPlacement,
                                                                       bool isManaged, const QString& alias = {}) {
        if (scopeId.isEmpty()) {
            return;
        }
        if (const auto existing = primaryLookup.constFind(scopeId); existing != primaryLookup.cend()) {
            const ScopeIndex idx = existing.value();
            if (!alias.isEmpty()) {
                pendingAliases.emplace_back(alias, idx);
            }
            if (isPlacement && isManaged) {
                m_managedScopesMask |= uint64_t{1} << idx;
            }
            return;
        }
        const std::size_t maxSlots = isPlacement ? (kMaxScopes - 2) : kMaxScopes;
        if (m_scopeIds.size() >= maxSlots) {
            return;
        }
        const auto idx = static_cast<ScopeIndex>(m_scopeIds.size());
        m_scopeIds.push_back(scopeId);
        m_scopeLabels.push_back(label);
        primaryLookup.insert(scopeId, idx);
        m_scopeLookup.insert(scopeId, idx);
        if (scopeId == QLatin1String("tiling")) {
            pendingAliases.emplace_back(QStringLiteral("autotile"), idx);
        }
        if (!alias.isEmpty()) {
            pendingAliases.emplace_back(alias, idx);
        }
        if (scopeId == QLatin1String("scrolling")) {
            m_scrollingScopeIndex = idx;
        } else if (scopeId == QLatin1String("general")) {
            m_generalScopeIndex = idx;
        } else if (scopeId == QLatin1String("shell")) {
            m_shellScopeIndex = idx;
        }
        if (isPlacement) {
            const uint64_t bit = uint64_t{1} << idx;
            m_placementScopesMask |= bit;
            if (isManaged) {
                m_managedScopesMask |= bit;
            }
        }
        m_sections.append(QVariantMap{
            {QStringLiteral("id"), scopeId},
            {QStringLiteral("label"), label},
            {QStringLiteral("icon"), icon},
        });
    };

    if (m_modesKnown) {
        for (const QVariant& entry : std::as_const(m_availableModes)) {
            const QVariantMap map = entry.toMap();
            const QString modeId = canonicalScopeId(map.value(QLatin1String("id")).toString());
            const QString rawScope = map.value(QLatin1String("shortcutScope")).toString();
            const QString scopeId = canonicalScopeId(rawScope.isEmpty() ? modeId : rawScope);
            if (scopeId.isEmpty() || scopeId == QLatin1String("general") || scopeId == QLatin1String("shell")) {
                continue;
            }
            QString label = map.value(QLatin1String("name")).toString().trimmed();
            if (label.isEmpty()) {
                label = defaultLabelForScope(scopeId);
            }
            const QString icon = sectionIconForMode(scopeId, map.value(QLatin1String("icon")).toString());
            const bool isManaged = scopeId != QLatin1String("snapping")
                && map.value(QLatin1String("dragModel")).toString() != QLatin1String("zoneOverlay");
            registerScope(scopeId, label, icon, true, isManaged, modeId != scopeId ? modeId : QString());
        }
    } else {
        registerScope(QStringLiteral("tiling"), defaultLabelForScope(QStringLiteral("tiling")),
                      QStringLiteral("tiling"), true, true, QStringLiteral("autotile"));
        registerScope(QStringLiteral("scrolling"), defaultLabelForScope(QStringLiteral("scrolling")),
                      QStringLiteral("scrolling"), true, true);
        registerScope(QStringLiteral("snapping"), defaultLabelForScope(QStringLiteral("snapping")),
                      QStringLiteral("zones"), true, false);
        for (const QVariant& entry : std::as_const(m_nativeRows)) {
            const QString rawMode = entry.toMap().value(QLatin1String("mode")).toString();
            const QString scopeId = canonicalScopeId(rawMode);
            if (scopeId.isEmpty() || scopeId == QLatin1String("general") || scopeId == QLatin1String("shell")
                || primaryLookup.contains(scopeId)) {
                continue;
            }
            registerScope(scopeId, defaultLabelForScope(scopeId), QStringLiteral("grid"), true, true);
        }
    }

    registerScope(QStringLiteral("general"), defaultLabelForScope(QStringLiteral("general")), QStringLiteral("tune"),
                  false, false);
    registerScope(QStringLiteral("shell"), defaultLabelForScope(QStringLiteral("shell")), QStringLiteral("bar"), false,
                  false);

    // Apply aliases after every primary scope is registered so an alias from an earlier mode
    // can never shadow a later mode's primary scope ID.
    for (const auto& [alias, idx] : pendingAliases) {
        if (!alias.isEmpty() && !m_scopeLookup.contains(alias)) {
            m_scopeLookup.insert(alias, idx);
        }
    }
}

void ShortcutReferenceStore::rebuildIndex()
{
    rebuildScopes();
    m_group.clear();
    m_family.clear();
    m_scopeMask.clear();
    m_flags.clear();
    m_triggerOffset.clear();
    m_triggerCount.clear();
    m_haystackDefault.clear();
    m_haystackScrolling.clear();
    m_normTrigger.clear();
    m_keyPartOffset.clear();
    m_keyPartCount.clear();
    m_normTriggerKeyParts.clear();
    m_compressMods.clear();
    m_compressPrefix.clear();
    m_rowMapDefault.clear();
    m_rowMapScrolling.clear();

    const QVariantList externalRows = buildShellRows(m_shellBindings, m_overviewAvailable);
    QSet<QString> seen;
    seen.reserve(m_nativeRows.size() + externalRows.size());
    for (const auto& row : externalRows) {
        seen.insert(row.toMap().value(QLatin1String("id")).toString());
    }

    struct RawEntry
    {
        QVariantMap rowMapDefault;
        QVariantMap rowMapScrolling;
        QString haystackDefault;
        QString haystackScrolling;
        QStringList triggers;
        int refOrder = -1;
        uint32_t compressMods = 0;
        QStringList compressPrefix;
        uint8_t group = 0;
        int8_t family = -1;
        uint64_t scopeMask = 0;
        uint8_t flags = 0;
    };

    const qsizetype totalSource = m_nativeRows.size() + externalRows.size();
    std::vector<RawEntry> staged;
    staged.reserve(static_cast<std::size_t>(totalSource));

    for (qsizetype i = 0; i < totalSource; ++i) {
        const bool isExternal = i >= m_nativeRows.size();
        QVariantMap row = (isExternal ? externalRows[i - m_nativeRows.size()] : m_nativeRows[i]).toMap();
        const QString id = row.value(QLatin1String("id")).toString();
        if (id.isEmpty() || (!isExternal && seen.contains(id))) {
            continue;
        }
        seen.insert(id);

        row.insert(QStringLiteral("external"), isExternal);
        QStringList triggers = row.value(QLatin1String("triggers")).toStringList();
        triggers.removeIf([](const QString& trigger) {
            return trigger.trimmed().isEmpty();
        });
        row.insert(QStringLiteral("triggers"), triggers);
        const bool assigned = !triggers.isEmpty();
        row.insert(QStringLiteral("assigned"), assigned);
        row.insert(QStringLiteral("family"), false);
        row.insert(QStringLiteral("children"), QVariantList{});
        row.insert(QStringLiteral("keyParts"), QStringList{});

        if (!row.contains(QLatin1String("description"))) {
            row.insert(QStringLiteral("description"), QString());
        }
        QString label = row.value(QLatin1String("label")).toString();
        if (label.isEmpty()) {
            label = id;
            row.insert(QStringLiteral("label"), label);
        }

        QVariantList bindings;
        bindings.reserve(triggers.size());
        for (const auto& trigger : triggers) {
            bindings.append(QVariant::fromValue(keyPartsForTrigger(trigger)));
        }
        row.insert(QStringLiteral("bindings"), bindings);

        const QString mode = row.value(QLatin1String("mode")).toString();
        const ShortcutGroup group = groupFor(row, id, isExternal);
        QString defaultDesc = row.value(QLatin1String("description")).toString();
        if (defaultDesc.isEmpty()) {
            defaultDesc = fallbackDescription(mode, group);
            row.insert(QStringLiteral("description"), defaultDesc);
        }

        const QString templatesDesc = row.value(QLatin1String("templatesDescription")).toString();
        const bool hasTemplatesDesc = !templatesDesc.isEmpty();
        QVariantMap scrollingRow = row;
        if (hasTemplatesDesc) {
            scrollingRow.insert(QStringLiteral("description"), templatesDesc);
        }

        const QString category = row.value(QLatin1String("category")).toString();
        const GroupSpec& groupSpec = kGroups[static_cast<std::size_t>(group)];
        const QString haystackDefault = buildHaystack(label, id, defaultDesc, mode, category, groupSpec, !assigned);
        const QString haystackScrolling = hasTemplatesDesc
            ? buildHaystack(label, id, templatesDesc, mode, category, groupSpec, !assigned)
            : haystackDefault;

        const int8_t familyIdx = familyFor(id);
        uint8_t flags = 0;
        if (assigned) {
            flags |= FlagAssigned;
        }
        if (mode == QLatin1String("layouts")) {
            flags |= FlagLayoutsMode;
        }

        uint32_t compressMods = 0;
        QStringList compressPrefix;
        if (familyIdx >= 0 && triggers.size() == 1) {
            const auto sequence = QKeySequence::fromString(triggers.first(), QKeySequence::PortableText);
            const auto expected = expectedKeyForFamilyMember(kFamilies[static_cast<std::size_t>(familyIdx)], id);
            if (sequence.count() == 1 && sequence[0].key() != Qt::Key_unknown && sequence[0].key() == expected) {
                flags |= FlagCompressible;
                compressMods = static_cast<uint32_t>(sequence[0].keyboardModifiers().toInt());
                QStringList rawPrefix = splitTriggerParts(sequence.toString(QKeySequence::PortableText));
                if (!rawPrefix.isEmpty()) {
                    rawPrefix.removeLast();
                }
                for (auto& part : rawPrefix) {
                    const auto converted = keyPartsForTrigger(part);
                    if (converted.size() == 1) {
                        part = converted.first();
                    }
                }
                compressPrefix = std::move(rawPrefix);
            }
        }

        RawEntry entry;
        entry.rowMapDefault = std::move(row);
        entry.rowMapScrolling = std::move(scrollingRow);
        entry.haystackDefault = haystackDefault;
        entry.haystackScrolling = haystackScrolling;
        entry.triggers = std::move(triggers);
        entry.refOrder = referenceOrder(id);
        entry.compressMods = compressMods;
        entry.compressPrefix = std::move(compressPrefix);
        entry.group = static_cast<uint8_t>(group);
        entry.family = familyIdx;
        entry.scopeMask = computeScopeMask(mode, group);
        entry.flags = flags;
        staged.push_back(std::move(entry));
    }

    // Sort once by (group, referenceOrder, arrivalOrder) so every
    // filter pass produces pre-sorted results with no per-query sorting.
    std::stable_sort(staged.begin(), staged.end(), [](const RawEntry& a, const RawEntry& b) {
        if (a.group != b.group) {
            return a.group < b.group;
        }
        if (a.refOrder >= 0 && b.refOrder >= 0) {
            return a.refOrder < b.refOrder;
        }
        return a.refOrder >= 0 && b.refOrder < 0;
    });

    const std::size_t count = staged.size();
    m_group.reserve(count);
    m_family.reserve(count);
    m_scopeMask.reserve(count);
    m_flags.reserve(count);
    m_triggerOffset.reserve(count);
    m_triggerCount.reserve(count);
    m_haystackDefault.reserve(count);
    m_haystackScrolling.reserve(count);
    m_compressMods.reserve(count);
    m_compressPrefix.reserve(count);
    m_rowMapDefault.reserve(count);
    m_rowMapScrolling.reserve(count);

    for (auto& entry : staged) {
        m_group.push_back(entry.group);
        m_family.push_back(entry.family);
        m_scopeMask.push_back(entry.scopeMask);
        m_flags.push_back(entry.flags);
        m_triggerOffset.push_back(static_cast<uint32_t>(m_normTrigger.size()));
        m_triggerCount.push_back(static_cast<uint32_t>(entry.triggers.size()));
        m_haystackDefault.push_back(std::move(entry.haystackDefault));
        m_haystackScrolling.push_back(std::move(entry.haystackScrolling));
        m_compressMods.push_back(entry.compressMods);
        m_compressPrefix.push_back(std::move(entry.compressPrefix));
        m_rowMapDefault.push_back(std::move(entry.rowMapDefault));
        m_rowMapScrolling.push_back(std::move(entry.rowMapScrolling));

        for (const auto& trigger : entry.triggers) {
            const QString normTrig = normalizeText(trigger);
            const QStringList trigParts = splitTriggerParts(normTrig);
            // A media key also matches the label that the list shows for it.
            const bool mediaKey = trigger.contains(QLatin1String("XF86"));
            m_normTrigger.push_back(mediaKey ? normTrig + u' ' + normalizeText(keyPartsForTrigger(trigger).join(u' '))
                                             : normTrig);
            m_keyPartOffset.push_back(static_cast<uint32_t>(m_normTriggerKeyParts.size()));
            m_keyPartCount.push_back(static_cast<uint32_t>(trigParts.size()));
            for (const auto& part : trigParts) {
                m_normTriggerKeyParts.push_back(part);
            }
        }
    }
}

bool ShortcutReferenceStore::matchesEntry(uint32_t entryIdx, const QString& haystack,
                                          const ShortcutParsedQuery& parsedQuery) const noexcept
{
    if (parsedQuery.empty) {
        return true;
    }

    if (parsedQuery.keys.empty()) {
        bool allInHaystack = true;
        for (const auto& word : parsedQuery.words) {
            if (!haystack.contains(word)) {
                allInHaystack = false;
                break;
            }
        }
        if (allInHaystack) {
            return true;
        }
    }

    const uint32_t trigBegin = m_triggerOffset[entryIdx];
    const uint32_t trigEnd = trigBegin + m_triggerCount[entryIdx];
    for (uint32_t t = trigBegin; t < trigEnd; ++t) {
        const uint32_t partBegin = m_keyPartOffset[t];
        const uint32_t partEnd = partBegin + m_keyPartCount[t];

        bool keysMatch = true;
        for (const auto& key : parsedQuery.keys) {
            bool found = false;
            for (uint32_t p = partBegin; p < partEnd; ++p) {
                if (m_normTriggerKeyParts[p] == key) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                keysMatch = false;
                break;
            }
        }
        if (!keysMatch) {
            continue;
        }

        const QString& normTrig = m_normTrigger[t];
        bool wordsMatch = true;
        for (const auto& word : parsedQuery.words) {
            if (!haystack.contains(word) && !normTrig.contains(word)) {
                wordsMatch = false;
                break;
            }
        }
        if (wordsMatch) {
            return true;
        }
    }
    return false;
}

void ShortcutReferenceStore::filterIndices(ScopeIndex scope, const ShortcutParsedQuery& parsedQuery, bool assignedOnly,
                                           bool layoutsAvailable, std::vector<uint32_t>& outIndices,
                                           bool everywhere) const
{
    outIndices.clear();
    if (!everywhere && (scope == kInvalidScope || scope >= m_scopeIds.size())) {
        return;
    }
    const uint64_t wantedScopeBit = (!everywhere && scope < kMaxScopes) ? (uint64_t{1} << scope) : 0;
    const bool scrolling = scope != kInvalidScope && scope == m_scrollingScopeIndex;
    const auto& haystacks = scrolling ? m_haystackScrolling : m_haystackDefault;
    const auto& otherHaystacks = scrolling ? m_haystackDefault : m_haystackScrolling;
    const std::size_t count = m_group.size();
    for (std::size_t i = 0; i < count; ++i) {
        const uint8_t flags = m_flags[i];
        if (!layoutsAvailable && (flags & FlagLayoutsMode) != 0) {
            continue;
        }
        const uint64_t mask = m_scopeMask[i];
        if (mask == 0) {
            continue;
        }
        if (!everywhere && (mask & wantedScopeBit) == 0) {
            continue;
        }
        if (assignedOnly && (flags & FlagAssigned) == 0) {
            continue;
        }
        const auto idx = static_cast<uint32_t>(i);
        if (!matchesEntry(idx, haystacks[i], parsedQuery)
            && !(everywhere && matchesEntry(idx, otherHaystacks[i], parsedQuery))) {
            continue;
        }
        outIndices.push_back(idx);
    }
}

void ShortcutReferenceStore::filterIndices(const QString& scope, const ShortcutParsedQuery& parsedQuery,
                                           bool assignedOnly, bool layoutsAvailable, std::vector<uint32_t>& outIndices,
                                           bool everywhere) const
{
    filterIndices(resolveScope(scope), parsedQuery, assignedOnly, layoutsAvailable, outIndices, everywhere);
}

QStringList ShortcutReferenceStore::compressedPartsForFamily(int familyIndex,
                                                             const std::vector<uint32_t>& members) const
{
    const auto& family = kFamilies[static_cast<std::size_t>(familyIndex)];
    const std::size_t expectedSize = family.digits ? std::size_t{9} : std::size_t{4};
    if (members.size() != expectedSize) {
        return {};
    }

    const uint32_t firstIdx = members[0];
    if ((m_flags[firstIdx] & FlagCompressible) == 0) {
        return {};
    }
    const uint32_t expectedMods = m_compressMods[firstIdx];
    for (std::size_t i = 1; i < members.size(); ++i) {
        const uint32_t idx = members[i];
        if ((m_flags[idx] & FlagCompressible) == 0 || m_compressMods[idx] != expectedMods) {
            return {};
        }
    }

    QStringList prefix = m_compressPrefix[firstIdx];
    prefix.append(family.digits ? QStringLiteral("1–9") : QStringLiteral("←→↑↓"));
    return prefix;
}

int ShortcutReferenceStore::buildGroups(const QString& scope, const QString& query, bool assignedOnly,
                                        bool layoutsAvailable, QVariantList& outGroups, bool everywhere)
{
    const ScopeIndex scopeIdx = resolveScope(scope);
    parseQuery(query, m_scratchQuery);
    filterIndices(scopeIdx, m_scratchQuery, assignedOnly, layoutsAvailable, m_scratchMatched, everywhere);

    for (auto& bucket : m_scratchByGroup) {
        bucket.clear();
    }
    for (const uint32_t idx : m_scratchMatched) {
        m_scratchByGroup[m_group[idx]].push_back(idx);
    }

    const bool collapseFamilies = QStringView(query).trimmed().isEmpty();
    const bool scrolling = scopeIdx != kInvalidScope && scopeIdx == m_scrollingScopeIndex;
    const auto& rowMaps = scrolling ? m_rowMapScrolling : m_rowMapDefault;
    const auto& otherRowMaps = scrolling ? m_rowMapDefault : m_rowMapScrolling;
    const auto& haystacks = scrolling ? m_haystackScrolling : m_haystackDefault;

    outGroups.clear();
    for (std::size_t groupIdx = 0; groupIdx < kGroupCount; ++groupIdx) {
        const auto& matched = m_scratchByGroup[groupIdx];
        if (matched.empty()) {
            continue;
        }

        QVariantList displayRows;
        displayRows.reserve(static_cast<qsizetype>(matched.size()));

        if (!collapseFamilies) {
            // The row shows the text that the query found.
            for (const uint32_t entryIdx : matched) {
                const bool own = matchesEntry(entryIdx, haystacks[entryIdx], m_scratchQuery);
                displayRows.append(own ? rowMaps[entryIdx] : otherRowMaps[entryIdx]);
            }
        } else {
            for (auto& members : m_scratchFamilyMembers) {
                members.clear();
            }
            for (const uint32_t entryIdx : matched) {
                const int8_t fam = m_family[entryIdx];
                if (fam >= 0) {
                    m_scratchFamilyMembers[static_cast<std::size_t>(fam)].push_back(entryIdx);
                }
            }

            static_assert(kFamilyCount <= 32, "emittedFamiliesMask must fit all shortcut families");
            uint32_t emittedFamiliesMask = 0;
            for (const uint32_t entryIdx : matched) {
                const int8_t fam = m_family[entryIdx];
                if (fam < 0) {
                    displayRows.append(rowMaps[entryIdx]);
                    continue;
                }
                const uint32_t famBit = uint32_t{1} << static_cast<uint32_t>(fam);
                if ((emittedFamiliesMask & famBit) != 0) {
                    continue;
                }
                emittedFamiliesMask |= famBit;

                const auto& members = m_scratchFamilyMembers[static_cast<std::size_t>(fam)];
                if (members.size() == 1) {
                    displayRows.append(rowMaps[members[0]]);
                    continue;
                }

                const auto& familySpec = kFamilies[static_cast<std::size_t>(fam)];
                QVariantMap summary = rowMaps[members[0]];
                const auto prefixLen = static_cast<qsizetype>(std::strlen(familySpec.prefix));
                const QString familyId =
                    QStringLiteral("family:") + QString::fromLatin1(familySpec.prefix, prefixLen - 1);

                QVariantList children;
                children.reserve(static_cast<qsizetype>(members.size()));
                bool anyAssigned = false;
                for (const uint32_t childIdx : members) {
                    children.append(rowMaps[childIdx]);
                    if ((m_flags[childIdx] & FlagAssigned) != 0) {
                        anyAssigned = true;
                    }
                }

                summary.insert(QStringLiteral("id"), familyId);
                summary.insert(QStringLiteral("label"), translated(familySpec.label));
                summary.insert(QStringLiteral("description"), QString());
                summary.insert(QStringLiteral("family"), true);
                summary.insert(QStringLiteral("children"), children);
                summary.insert(QStringLiteral("triggers"), QStringList{});
                summary.insert(QStringLiteral("bindings"), QVariantList{});
                summary.insert(QStringLiteral("keyParts"), compressedPartsForFamily(fam, members));
                summary.insert(QStringLiteral("assigned"), anyAssigned);
                displayRows.append(std::move(summary));
            }
        }

        const auto& spec = kGroups[groupIdx];
        outGroups.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(spec.id)},
            {QStringLiteral("label"), translated(spec.label)},
            {QStringLiteral("icon"), QString::fromLatin1(spec.icon)},
            {QStringLiteral("count"), static_cast<qsizetype>(matched.size())},
            {QStringLiteral("rows"), std::move(displayRows)},
        });
    }

    return static_cast<int>(m_scratchMatched.size());
}

} // namespace PhosphorShellDashboard
