// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// PlacementMapScreen's verbs: everything the miniature can ask
// the engine to do, plus the drop proxy and the right-click menu. Every
// action goes to the placement host, so it does the same as the shortcut
// for it. The map shows the result when the host tells the change.

#include <PhosphorShell/PlacementMap.h>

#include "placementmap_p.h"

#include <PhosphorShell/Workspaces.h>

#include <QJsonArray>
#include <QJsonObject>

namespace {
// The kinds of layouts.list().
constexpr QLatin1String WireZones("zones");
constexpr QLatin1String WireAlgorithm("algorithm");
constexpr QLatin1String WireTemplate("template");
// The window with the focus of the host.
constexpr QLatin1String ActiveWindow("active");

// menuModel entry keys and kinds.
constexpr QLatin1String KeyKind("kind");
constexpr QLatin1String KeyId("id");
constexpr QLatin1String KeyName("name");
constexpr QLatin1String KeyIcon("icon");
constexpr QLatin1String KeyCurrent("current");
constexpr QLatin1String KindLayout("layout");
constexpr QLatin1String KindAlgorithm("algorithm");
constexpr QLatin1String KindTemplate("template");
constexpr QLatin1String KindPreset("preset");
constexpr QLatin1String KindVerb("verb");
constexpr QLatin1String KindModeAction("modeAction");

// Verb ids, labeled by the QML that shows them.
constexpr QLatin1String VerbEditLayout("editLayout");
constexpr QLatin1String VerbSnapAll("snapAll");
constexpr QLatin1String VerbRetile("retile");
constexpr QLatin1String VerbPromoteToMaster("promoteToMaster");
constexpr QLatin1String VerbToggleMaximizeColumn("toggleMaximizeColumn");

QVariantMap choice(QLatin1String kind, const QString& id, const QString& name, bool current)
{
    QVariantMap m;
    m.insert(KeyKind, kind);
    m.insert(KeyId, id);
    m.insert(KeyName, name);
    m.insert(KeyCurrent, current);
    return m;
}

QVariantMap verb(QLatin1String id)
{
    QVariantMap m;
    m.insert(KeyKind, KindVerb);
    m.insert(KeyId, id);
    return m;
}

QVariantMap modeAction(const QString& id, const QString& label, const QString& icon)
{
    QVariantMap m;
    m.insert(KeyKind, KindModeAction);
    m.insert(KeyId, id);
    m.insert(KeyName, label.isEmpty() ? id : label);
    if (!icon.isEmpty()) {
        m.insert(KeyIcon, icon);
    }
    return m;
}
} // namespace

namespace PhosphorShell {

using namespace PlacementMapParser;

// ─── Click, wheel, desktops ───────────────────────────────────────────

void PlacementMapScreen::activate(const QString& id)
{
    const Cell* cell = cellById(id);
    if (!cell || !m_map->isAvailable()) {
        return;
    }
    if (m_mode == Snapping) {
        if (cell->occupied) {
            activateWindow(cell->windowId);
            return;
        }
        if (cell->zoneNumber > 0) {
            act(PlacementMapWire::Placement, QStringLiteral("moveToZone"), {ActiveWindow, cell->id, m_screenId});
        }
    } else if (m_mode == Scrolling) {
        if (cell->focused) {
            return;
        }
        if (cell->columnIndex >= 0) {
            act(PlacementMapWire::Strip, QStringLiteral("focus"), {cell->columnIndex, m_screenId});
        }
    } else if (!m_modeId.isEmpty()) {
        activateWindow(cell->windowId);
    }
}

void PlacementMapScreen::activateNavigationWindow(const QString& windowId)
{
    if (!m_map->isAvailable()) {
        return;
    }
    for (const Cell& cell : std::as_const(m_resolvedWindows)) {
        if (cell.windowId == windowId) {
            if (isPinned()) {
                switchDesktop(m_pinnedDesktop);
            }
            // Activating the exact window also selects inactive tabs and
            // lets the scrolling engine bring an offscreen column into view.
            activateWindow(windowId);
            return;
        }
    }
}

void PlacementMapScreen::act(QLatin1StringView target, const QString& function, const QJsonArray& args)
{
    m_map->m_bus->call(this, target, function, args, [](const QJsonValue&) { });
}

void PlacementMapScreen::activateWindow(const QString& windowId)
{
    if (!windowId.isEmpty()) {
        act(PlacementMapWire::Placement, QStringLiteral("activate"), {windowId});
    }
}

void PlacementMapScreen::scrollViewByPx(int px)
{
    if (m_map->isAvailable() && m_mode == Scrolling && px != 0) {
        act(PlacementMapWire::Strip, QStringLiteral("scrollPixels"), {px, m_screenId});
    }
}

void PlacementMapScreen::scrollView(int delta)
{
    if (!m_map->isAvailable() || delta == 0) {
        return;
    }
    const int step = delta > 0 ? 1 : -1;
    if (m_mode == Scrolling) {
        act(PlacementMapWire::Strip, QStringLiteral("scroll"), {step, m_screenId});
    } else if (m_mode == Snapping) {
        act(PlacementMapWire::Placement, QStringLiteral("focusDirection"),
            {step > 0 ? QStringLiteral("right") : QStringLiteral("left"), m_screenId});
    } else if (!m_modeId.isEmpty()) {
        act(PlacementMapWire::Placement, QStringLiteral("focusDirection"),
            {step > 0 ? QStringLiteral("next") : QStringLiteral("previous"), m_screenId});
    }
}

void PlacementMapScreen::switchDesktop(int index)
{
    Workspaces* ws = m_map->workspaces();
    if (!ws || index < 0) {
        return;
    }
    const QModelIndex mi = ws->model()->index(index, 0);
    if (!mi.isValid()) {
        return;
    }
    ws->switchTo(ws->model()->data(mi, WorkspaceListModel::IdRole).toString());
}

int PlacementMapScreen::wireDesktop() const
{
    // A pinned screen IS its desktop.
    if (isPinned()) {
        return m_pinnedDesktop + 1;
    }
    // The desktop that the host shows on this screen (assignments.states())
    // is the context an assignment must land on; the workspace row is the
    // fallback before the states have answered.
    if (m_state.virtualDesktop > 0) {
        return m_state.virtualDesktop;
    }
    return m_currentDesktop >= 0 ? m_currentDesktop + 1 : 0;
}

// ─── Drag, float, desktop move ────────────────────────────────────────

void PlacementMapScreen::moveCell(const QString& fromId, const QString& toId)
{
    const Cell* from = cellById(fromId);
    const Cell* to = cellById(toId);
    if (!from || !to || from == to || !m_map->isAvailable()) {
        return;
    }
    if (m_mode == Snapping) {
        if (!from->occupied || from->windowId.isEmpty()) {
            return;
        }
        if (to->occupied && !to->windowId.isEmpty()) {
            act(PlacementMapWire::Placement, QStringLiteral("swap"), {from->windowId, to->windowId});
        } else {
            act(PlacementMapWire::Placement, QStringLiteral("moveToZone"), {from->windowId, to->id, m_screenId});
        }
    } else if (m_mode == Scrolling) {
        if (from->columnIndex >= 0 && to->columnIndex >= 0 && from->columnIndex != to->columnIndex) {
            act(PlacementMapWire::Strip, QStringLiteral("moveColumn"),
                {from->columnIndex, to->columnIndex, m_screenId});
        }
    } else if (!m_modeId.isEmpty()) {
        act(PlacementMapWire::Placement, QStringLiteral("swap"), {from->id, to->id});
    }
}

void PlacementMapScreen::tabCell(const QString& fromId, const QString& toId)
{
    if (m_mode != Scrolling || fromId.isEmpty() || toId.isEmpty() || !m_map->isAvailable() || m_screenId.isEmpty()) {
        return;
    }
    const auto resolveScrollingCell = [this](const QString& id) -> const Cell* {
        if (const Cell* cell = cellById(id)) {
            return cell;
        }
        for (const Cell& candidate : std::as_const(m_resolvedWindows)) {
            if (candidate.windowId == id) {
                return &candidate;
            }
        }
        return nullptr;
    };
    const Cell* from = resolveScrollingCell(fromId);
    const Cell* to = resolveScrollingCell(toId);
    if (!from || !to || from == to) {
        return;
    }
    if (from->windowId.isEmpty() || to->columnIndex < 0) {
        return;
    }
    if (from->columnIndex >= 0 && from->columnIndex == to->columnIndex) {
        return;
    }
    act(PlacementMapWire::Strip, QStringLiteral("moveToTab"), {from->windowId, to->columnIndex});
}

void PlacementMapScreen::toggleFloat(const QString& id)
{
    const Cell* cell = cellById(id);
    if (!cell || !cell->occupied || cell->windowId.isEmpty() || !m_map->isAvailable()) {
        return;
    }
    if (m_mode == Snapping) {
        act(PlacementMapWire::Placement, QStringLiteral("toggleFloating"), {cell->windowId});
    } else if (!m_modeId.isEmpty()) {
        // The map draws no floating tile, so the window of a cell always starts to float.
        act(PlacementMapWire::Placement, QStringLiteral("setFloating"), {cell->windowId, true});
    }
}

void PlacementMapScreen::sendMoveWindowToDesktop(const QString& windowId, int index)
{
    if (windowId.isEmpty() || index < 0 || index >= m_desktopCount || !m_map->isAvailable()) {
        return;
    }
    const int currentDesktop = wireDesktop();
    if (currentDesktop > 0 && index + 1 == currentDesktop) {
        return;
    }
    // The row starts at 0, and the desktop of the host at 1.
    act(PlacementMapWire::Placement, QStringLiteral("moveToDesktop"), {windowId, index + 1});
}

void PlacementMapScreen::moveToDesktop(const QString& id, int index)
{
    if (id.isEmpty()) {
        return;
    }
    const Cell* cell = cellById(id);
    QString windowId;
    if (cell) {
        windowId = cell->windowId;
    } else {
        for (const Cell& candidate : std::as_const(m_resolvedWindows)) {
            if (candidate.windowId == id) {
                windowId = candidate.windowId;
                break;
            }
        }
    }
    sendMoveWindowToDesktop(windowId, index);
}

void PlacementMapScreen::moveNavigationWindowToDesktop(const QString& windowId, int index)
{
    if (windowId.isEmpty()) {
        return;
    }
    for (const Cell& cell : std::as_const(m_resolvedWindows)) {
        if (cell.windowId == windowId) {
            sendMoveWindowToDesktop(windowId, index);
            return;
        }
    }
}

void PlacementMapScreen::placeNavigationWindowInZone(const QString& windowId, const QString& zoneId)
{
    const Cell* zone = cellById(zoneId);
    if (m_mode != Snapping || !zone || windowId.isEmpty() || !m_map->isAvailable()) {
        return;
    }
    for (const Cell& cell : std::as_const(m_resolvedWindows)) {
        if (cell.windowId == windowId) {
            act(PlacementMapWire::Placement, QStringLiteral("moveToZone"), {windowId, zoneId, m_screenId});
            return;
        }
    }
}

// ─── Drop proxy ───────────────────────────────────────────────────────

void PlacementMapScreen::registerDropProxy(const QRect& miniatureScreenRect, const QVariantList& cellScreenRects)
{
    // Active across placement modes on live screens unless the mode opts out (`dragModel == "none"`).
    // An empty miniature withdraws any standing registration.
    if (!supportsDropProxy() || !m_map->isAvailable() || m_screenId.isEmpty()) {
        return;
    }
    if (miniatureScreenRect.isEmpty()) {
        unregisterDropProxy();
        return;
    }
    const QJsonObject proxy = dropProxy(miniatureScreenRect, cellScreenRects);
    if (proxy != m_dropProxy) {
        sendDropProxy(proxy);
    }
}

void PlacementMapScreen::sendDropProxy(const QJsonObject& proxy)
{
    m_dropProxy = proxy;
    m_map->m_bus->call(
        this, PlacementMapWire::Placement, QStringLiteral("setDropProxy"), {m_screenId, proxy},
        [](const QJsonValue&) { },
        [this, proxy](const PhosphorIpc::IpcReply&) {
            // The same picture can go again.
            if (m_dropProxy == proxy) {
                m_dropProxy = QJsonObject();
            }
        });
}

void PlacementMapScreen::unregisterDropProxy()
{
    if (m_dropProxy.isEmpty()) {
        return;
    }
    m_dropProxy = QJsonObject();
    if (m_map->isAvailable() && !m_screenId.isEmpty()) {
        act(PlacementMapWire::Placement, QStringLiteral("clearDropProxy"), {m_screenId});
    }
}

// ─── Right-click menu ─────────────────────────────────────────────────

void PlacementMapScreen::setMenu(const QVariantList& menu)
{
    if (menu == m_menu) {
        return;
    }
    m_menu = menu;
    Q_EMIT menuModelChanged();
}

void PlacementMapScreen::refreshMenu()
{
    ++m_menuGeneration;
    m_isMenuInUse = true;
    if (!m_map->isAvailable() || m_screenId.isEmpty()) {
        setMenu({});
        return;
    }
    if (m_mode == Snapping) {
        fetchMenu(WireZones);
    } else if (m_mode == Tiling) {
        fetchMenu(WireAlgorithm);
    } else if (m_mode == Scrolling) {
        fetchMenu(WireTemplate);
    } else if (!m_modeId.isEmpty()) {
        fetchCustomModeMenu();
    } else {
        setMenu({});
    }
}

void PlacementMapScreen::fetchCustomModeMenu()
{
    if (!m_map->m_modesFromTarget) {
        setMenu({});
        return;
    }
    const int generation = m_generation;
    const int menuGeneration = m_menuGeneration;
    const QString activeModeId = m_modeId;
    m_map->m_bus->call(
        this, PlacementMapWire::Modes, QStringLiteral("state"), {m_screenId, activeModeId},
        [this, generation, menuGeneration, activeModeId](const QJsonValue& result) {
            if (generation != m_generation || menuGeneration != m_menuGeneration || m_modeId != activeModeId) {
                return;
            }
            const QJsonObject obj = result.toObject();
            const QJsonObject stateObj = obj[QLatin1String("state")].toObject();
            QString activePreset = stateObj[QLatin1String("presetId")].toString();
            if (activePreset.isEmpty()) {
                activePreset = stateObj[QLatin1String("activePresetId")].toString();
            }
            if (activePreset.isEmpty()) {
                activePreset = stateObj[QLatin1String("preset")].toString();
            }
            const QString prefix = m_modeDescriptor.value(QLatin1String("layoutIdPrefix")).toString();

            QVariantList menu;
            const QJsonArray presets = obj[QLatin1String("presets")].toArray();
            for (const QJsonValue& value : presets) {
                const QJsonObject preset = value.toObject();
                const QString id = preset[KeyId].toString();
                if (id.isEmpty()) {
                    continue;
                }
                const QString name = preset[KeyName].toString();
                const bool isCurrent = !activePreset.isEmpty()
                    && (id == activePreset
                        || (!prefix.isEmpty() && id.startsWith(prefix) && id.mid(prefix.size()) == activePreset));
                menu.append(choice(KindPreset, id, name.isEmpty() ? id : name, isCurrent));
            }
            const QJsonArray actions = obj[QLatin1String("overviewActions")].toArray();
            for (const QJsonValue& value : actions) {
                const QJsonObject action = value.toObject();
                const QString id = action[KeyId].toString();
                if (!id.isEmpty()) {
                    menu.append(modeAction(id, action[QLatin1String("label")].toString(), action[KeyIcon].toString()));
                }
            }
            setMenu(menu);
        },
        [this, generation, menuGeneration, activeModeId](const PhosphorIpc::IpcReply&) {
            if (generation == m_generation && menuGeneration == m_menuGeneration && m_modeId == activeModeId) {
                setMenu({});
            }
        });
}

void PlacementMapScreen::fetchMenu(QLatin1StringView wireKind)
{
    const int generation = m_generation;
    const int menuGeneration = m_menuGeneration;
    m_map->m_bus->call(this, PlacementMapWire::Layouts, QStringLiteral("list"), {wireKind},
                       [this, generation, menuGeneration, wireKind](const QJsonValue& result) {
                           if (generation != m_generation || menuGeneration != m_menuGeneration) {
                               return;
                           }
                           const bool isZones = wireKind == WireZones;
                           const bool isAlgorithm = wireKind == WireAlgorithm;
                           const QLatin1String kind = isZones ? KindLayout : isAlgorithm ? KindAlgorithm : KindTemplate;
                           const QString current = isZones ? m_state.layoutId
                               : isAlgorithm               ? m_state.algorithmId
                                                           : m_state.scrollingTemplateId;
                           QVariantList menu;
                           const QJsonArray layouts = result.toArray();
                           for (const QJsonValue& layout : layouts) {
                               QString id = layout[KeyId].toString();
                               if (isAlgorithm && id.startsWith(PlacementMapWire::AlgorithmPrefix)) {
                                   id.remove(0, PlacementMapWire::AlgorithmPrefix.size());
                               }
                               if (!id.isEmpty()) {
                                   menu.append(choice(kind, id, layout[KeyName].toString(), id == current));
                               }
                           }
                           if (isZones) {
                               menu.append(verb(VerbEditLayout));
                               menu.append(verb(VerbSnapAll));
                           } else if (isAlgorithm) {
                               menu.append(verb(VerbRetile));
                               menu.append(verb(VerbPromoteToMaster));
                           } else {
                               menu.append(verb(VerbToggleMaximizeColumn));
                           }
                           setMenu(menu);
                       });
}

void PlacementMapScreen::setPlacementMode(int mode)
{
    const QString id = modeIdFromLegacy(mode);
    if (!id.isEmpty()) {
        setPlacementModeId(id);
    }
}

void PlacementMapScreen::setPlacementModeId(const QString& modeId)
{
    const QString canonical = canonicalModeId(modeId);
    if (canonical.isEmpty()) {
        return;
    }
    const int desktop = wireDesktop();
    if (!m_map->isAvailable() || m_screenId.isEmpty() || desktop <= 0) {
        return;
    }
    if (!m_map->m_modesFromTarget) {
        const int legacy = legacyModeFromId(canonical);
        if (legacy >= Snapping && legacy <= Scrolling) {
            chooseMode(legacy, QString(), m_map->currentActivity());
        } else {
            const int choice = ++m_modeChoice;
            m_choiceDesktop = desktop;
            m_choiceActivity = m_map->currentActivity();
            const QPointer<PlacementMapScreen> self(this);
            setModeFault(QString(), QString());
            if (self && choice == m_modeChoice) {
                setModeFault(QStringLiteral("mode_unavailable"), canonical);
            }
        }
        return;
    }
    const int choice = ++m_modeChoice;
    m_choiceDesktop = desktop;
    m_choiceActivity = m_map->currentActivity();
    const auto answered = [this, choice, canonical](const QString& fault) {
        const QPointer<PlacementMapScreen> self(this);
        forgetOldModeFault();
        if (self && choice == m_modeChoice) {
            setModeFault(QString(), QString());
            if (self && choice == m_modeChoice) {
                setModeFault(fault, canonical);
            }
        }
    };
    m_map->m_bus->call(
        this, PlacementMapWire::Modes, QStringLiteral("setScreenMode"),
        {m_screenId, canonical, desktop, m_map->currentActivity(), false},
        [answered](const QJsonValue&) {
            answered(QString());
        },
        [answered](const PhosphorIpc::IpcReply& reply) {
            const QString reason = reply.errorDetail[QLatin1StringView("reason")].toString();
            const bool isUnavailable = reply.errorCode == PlacementMapWire::ModeUnavailable;
            const bool isWrongValue =
                reply.errorCode == QLatin1StringView("INVALID_ARG") || reply.errorCode == PlacementMapWire::NoScreen;
            answered(!reason.isEmpty()   ? reason
                         : isUnavailable ? QStringLiteral("mode_unavailable")
                         : isWrongValue  ? QStringLiteral("wrong_value")
                                         : QStringLiteral("not_saved"));
        },
        5000);
}

void PlacementMapScreen::invokeModeAction(const QString& actionId, const QVariantMap& params)
{
    if (!m_map->isAvailable() || !m_map->m_modesFromTarget || m_screenId.isEmpty() || m_modeId.isEmpty()
        || actionId.isEmpty()) {
        return;
    }
    act(PlacementMapWire::Modes, QStringLiteral("invoke"),
        {actionId, QJsonObject::fromVariantMap(params), m_modeId, m_screenId});
}

void PlacementMapScreen::chooseMode(int mode, const QString& layoutId, const QString& activity)
{
    const int desktop = wireDesktop();
    if (!m_map->isAvailable() || m_screenId.isEmpty() || desktop <= 0) {
        return;
    }
    // The answer to an earlier choice does not count after this one.
    const int choice = ++m_modeChoice;
    m_choiceDesktop = desktop;
    m_choiceActivity = m_map->currentActivity();
    const QString modeId = modeIdFromLegacy(mode);
    const auto answered = [this, choice, modeId](const QString& fault) {
        const QPointer<PlacementMapScreen> self(this);
        forgetOldModeFault();
        if (self && choice == m_modeChoice) {
            // The same refusal again is a new one, so the shell tells it again.
            setModeFault(QString(), QString());
            if (self && choice == m_modeChoice) {
                setModeFault(fault, modeId);
            }
        }
    };
    // The host names an algorithm as in its list of layouts.
    const QString wireId =
        mode == Tiling && !layoutId.isEmpty() ? PlacementMapWire::AlgorithmPrefix + layoutId : layoutId;
    m_map->m_bus->call(
        this, PlacementMapWire::Assignments, QStringLiteral("choose"),
        {m_screenId, desktop, activity, nameOfMode(mode), wireId},
        [answered](const QJsonValue&) {
            answered(QString());
        },
        [answered](const PhosphorIpc::IpcReply& reply) {
            const QString reason = reply.errorDetail[QLatin1StringView("reason")].toString();
            const bool isWrongValue = reply.errorCode == QLatin1StringView("INVALID_ARG")
                || reply.errorCode == QLatin1StringView("NO_SCREEN");
            answered(!reason.isEmpty()  ? reason
                         : isWrongValue ? QStringLiteral("wrong_value")
                                        : QStringLiteral("not_saved"));
        },
        // The user waits for the result.
        5000);
}

void PlacementMapScreen::clearModeFault()
{
    ++m_modeChoice;
    setModeFault(QString(), QString());
}

void PlacementMapScreen::forgetOldModeFault()
{
    if (m_choiceDesktop != wireDesktop() || m_choiceActivity != m_map->currentActivity()) {
        clearModeFault();
    }
}

void PlacementMapScreen::setModeFault(const QString& fault, const QString& modeId)
{
    const QString refusedId = fault.isEmpty() ? QString() : canonicalModeId(modeId);
    const int refused = legacyModeFromId(refusedId);
    if (m_modeFault != fault || m_refusedModeId != refusedId || m_refusedMode != refused) {
        m_modeFault = fault;
        m_refusedModeId = refusedId;
        m_refusedMode = refused;
        Q_EMIT modeFaultChanged();
    }
}

void PlacementMapScreen::applyMenuChoice(const QString& kind, const QString& id)
{
    if (!m_map->isAvailable() || m_screenId.isEmpty() || id.isEmpty()) {
        return;
    }
    if (kind == KindVerb) {
        runVerb(id);
    } else if (kind == KindModeAction) {
        invokeModeAction(id);
    } else if (kind == KindPreset) {
        invokeModeAction(QStringLiteral("applyPreset"), {{QStringLiteral("presetId"), id}});
    } else if (kind == KindLayout) {
        // The zones of a desktop are for all activities, except where one has its own.
        chooseMode(Snapping, id, QString());
    } else if (kind == KindAlgorithm) {
        chooseMode(Tiling, id, m_map->currentActivity());
    } else if (kind == KindTemplate) {
        chooseMode(Scrolling, id, m_map->currentActivity());
    }
}

QString PlacementMapScreen::verbTargetWindowId() const
{
    // Only this screen's own focus, never the map-wide fallback. The
    // fallback is the focused window that the host reports,
    // which can sit on another screen, and the engine acts on a named
    // window's own context, so a verb would act on a screen the user was
    // not looking at. A pinned screen has none for the same reason: the
    // relayed focus is the current desktop's, not the pinned desktop the map
    // shows (rebuildFromSource draws no focus there either).
    if (isPinned()) {
        return QString();
    }
    return m_focusedWindowId;
}

void PlacementMapScreen::runVerb(const QString& id)
{
    // The window verbs act on verbTargetWindowId(). With none the click does
    // nothing, and a successful verb's only feedback is the map's redraw.
    if (id == VerbEditLayout) {
        if (!m_state.layoutId.isEmpty()) {
            act(PlacementMapWire::Layouts, QStringLiteral("edit"), {m_state.layoutId, m_screenId});
        }
    } else if (id == VerbSnapAll) {
        act(PlacementMapWire::Placement, QStringLiteral("snapAll"), {m_screenId});
    } else if (id == VerbRetile) {
        act(PlacementMapWire::Placement, QStringLiteral("retile"), {m_screenId});
    } else if (id == VerbPromoteToMaster) {
        const QString target = verbTargetWindowId();
        if (!target.isEmpty()) {
            act(PlacementMapWire::Placement, QStringLiteral("promote"), {target});
        }
    } else if (id == VerbToggleMaximizeColumn) {
        const QString target = verbTargetWindowId();
        if (!target.isEmpty()) {
            act(PlacementMapWire::Strip, QStringLiteral("toggleMaximizeColumn"), {target});
        }
    }
}

} // namespace PhosphorShell
