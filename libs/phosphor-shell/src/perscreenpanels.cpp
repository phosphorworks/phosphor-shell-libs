// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PerScreenPanels.h>

#include <PhosphorShell/PanelWindow.h>

#include <QAbstractListModel>
#include <QLoggingCategory>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScreen>
#include <QVariantMap>

#include <utility>

namespace PhosphorShell {

namespace {
Q_LOGGING_CATEGORY(lcPerScreenPanels, "phosphorshell.perscreenpanels")
} // namespace

PerScreenPanels::PerScreenPanels(QQuickItem* parent)
    : QQuickItem(parent)
{
}

PerScreenPanels::~PerScreenPanels() = default;

QAbstractListModel* PerScreenPanels::model() const
{
    return m_model.data();
}

void PerScreenPanels::setModel(QAbstractListModel* model)
{
    if (m_model.data() == model) {
        return;
    }
    m_model = model;
    warnIfAlreadyBuilt("model");
    Q_EMIT modelChanged();
}

QQmlComponent* PerScreenPanels::delegate() const
{
    return m_delegate.data();
}

void PerScreenPanels::setDelegate(QQmlComponent* delegate)
{
    if (m_delegate.data() == delegate) {
        return;
    }
    m_delegate = delegate;
    warnIfAlreadyBuilt("delegate");
    Q_EMIT delegateChanged();
}

int PerScreenPanels::count() const
{
    return static_cast<int>(m_instances.size());
}

void PerScreenPanels::warnIfAlreadyBuilt(const char* property) const
{
    if (!m_built) {
        return;
    }
    // The model and the delegate are read once, so a late write changes nothing. Silence
    // would leave a QML author staring at a component that simply never
    // appears, with the assignment looking perfectly correct.
    qCWarning(lcPerScreenPanels) << "'" << property << "' was assigned after the panels were built;"
                                 << "PerScreenPanels follows the model it was built with and will not rebuild";
}

void PerScreenPanels::componentComplete()
{
    QQuickItem::componentComplete();
    // Build only after the QML tree is complete, so `model` and `delegate`
    // have their assigned values. Building in the constructor would see
    // both null. ShellEngine runs materializePanels() after
    // QQmlComponent::create() returns, which is after every
    // componentComplete in the tree, so the instances exist by the time
    // discovery walks the children.
    build();
}

void PerScreenPanels::build()
{
    // Latch unconditionally, before any early return. Keying the guard on
    // whether instances exist would fail to latch in exactly the cases it
    // was written for — an empty model, a null delegate, no engine, or every
    // create() failing — leaving a second componentComplete free to rebuild.
    if (m_built) {
        return;
    }
    m_built = true;
    if (!m_delegate) {
        qCWarning(lcPerScreenPanels) << "No delegate set — no per-screen panels will be created";
        return;
    }
    if (!m_model) {
        qCWarning(lcPerScreenPanels) << "No model set — no per-screen panels will be created";
        return;
    }
    if (!qmlEngine(this)) {
        qCWarning(lcPerScreenPanels) << "No QML engine — no per-screen panels will be created";
        return;
    }

    const int rows = m_model->rowCount();
    for (int row = 0; row < rows; ++row) {
        // The output of this row went away, and the model tells it in a moment. A panel with no output would go to the
        // primary one, as a second panel there.
        if (const RowData data = readRow(row); data.hasScreenRole && !data.screen) {
            continue;
        }
        createRow(row);
    }

    qCDebug(lcPerScreenPanels) << "Created" << m_instances.size() << "panel(s) across" << rows << "screen(s)";
    // Change-gated per "only emit signals when value actually changes":
    // `count` starts at 0, so a build that produced nothing left it at 0
    // and owes no notification. The early returns above emit nothing for
    // the same reason.
    if (!m_instances.isEmpty()) {
        Q_EMIT countChanged();
    }

    // Follow the model from here on: an output that arrives gets a panel, an
    // output that leaves loses the panel that nobody adopted, and a row whose
    // data changed refreshes its `modelData`. One slot for every shape of
    // change, because ScreenModel resets for a topology change and reports a
    // mode change as dataChanged.
    QAbstractListModel* const model = m_model.data();
    connect(model, &QAbstractItemModel::modelReset, this, &PerScreenPanels::syncWithModel);
    connect(model, &QAbstractItemModel::rowsInserted, this, &PerScreenPanels::syncWithModel);
    connect(model, &QAbstractItemModel::rowsRemoved, this, &PerScreenPanels::syncWithModel);
    connect(model, &QAbstractItemModel::dataChanged, this, &PerScreenPanels::syncWithModel);
}

PerScreenPanels::RowData PerScreenPanels::readRow(int row) const
{
    RowData out;
    const QModelIndex idx = m_model->index(row, 0);
    const QHash<int, QByteArray> roles = m_model->roleNames();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        const QString roleName = QString::fromUtf8(it.value());
        // The `screen` role is deliberately NOT exposed through
        // modelData: the map snapshots a raw QScreen*, and on monitor
        // hot-unplug that pointer dangles until the row goes away — a
        // delegate binding reading `modelData.screen.name` would
        // dereference a freed QScreen. Delegates that need the output
        // read the PanelWindow.screen property instead, which is
        // QPointer-backed and reads null once the screen dies. The
        // value is still used to point the panel at its output and to
        // tell which row an instance belongs to.
        if (roleName == QLatin1String("screen")) {
            out.screen = m_model->data(idx, it.key()).value<QScreen*>();
            out.hasScreenRole = true;
            continue;
        }
        out.modelData.insert(roleName, m_model->data(idx, it.key()));
    }
    return out;
}

bool PerScreenPanels::createRow(int row)
{
    const RowData data = readRow(row);

    // Context parented to `this` so it dies with us. The instance is
    // parented to `this` too, but ShellEngine detaches it later, and a
    // context owned by the instance would then be destroyed by the
    // Surface at an unrelated time.
    auto* context = new QQmlContext(qmlContext(this), this);
    context->setContextProperty(QStringLiteral("modelData"), data.modelData);

    QObject* obj = m_delegate->create(context);
    if (!obj) {
        qCWarning(lcPerScreenPanels) << "Failed to create panel for screen row" << row << "—"
                                     << m_delegate->errorString();
        // deleteLater, not delete: a failed create() may have run
        // partial construction that still references this context while
        // QML unwinds, and the project rule is never to manually delete
        // a QObject. It is parented to `this`, so it is reclaimed either
        // way.
        context->deleteLater();
        return false;
    }

    // Parent so ShellEngine's findChildren walk reaches it. This is the
    // whole point of the type; without it the panel is created, never
    // materialized, and silently renders nothing. Deliberately NOT
    // setParentItem: the panel is not a visual child of this item, and
    // materialization clears the visual parent anyway.
    obj->setParent(this);
    // The engine must not decide this is garbage. It has a QObject
    // parent, so C++ ownership is what Qt would infer, but the object
    // came out of QQmlComponent::create() where the default is JS
    // ownership until a parent is seen. State it outright rather than
    // depending on the order above surviving a future edit.
    QQmlEngine::setObjectOwnership(obj, QQmlEngine::CppOwnership);

    // Point the panel at its output. Only when the delegate left it
    // unset — assigning over an explicit `screen:` binding in the
    // delegate would sever that binding.
    if (auto* panel = qobject_cast<PanelWindow*>(obj)) {
        if (!panel->screen()) {
            panel->setScreen(data.screen);
        }
    } else {
        // Not fatal — a non-panel delegate still gets created and
        // parented — but it is almost certainly a mistake, and the
        // symptom (nothing appears) gives no clue on its own.
        qCWarning(lcPerScreenPanels) << "Delegate for screen row" << row
                                     << "is not a PanelWindow; it will never be materialized";
    }

    // An adopted instance dies with its Surface, at a time of the engine's
    // choosing. Queued: the rows are pruned after the object is gone.
    connect(obj, &QObject::destroyed, this, &PerScreenPanels::pruneDeadInstances, Qt::QueuedConnection);

    m_instances.append(QPointer<QObject>(obj));
    m_instanceScreens.append(QPointer<QScreen>(data.screen));
    m_instanceContexts.append(QPointer<QQmlContext>(context));
    m_instanceData.append(data.modelData);
    return true;
}

void PerScreenPanels::pruneDeadInstances()
{
    const int before = count();
    for (qsizetype i = m_instances.size(); i-- > 0;) {
        if (m_instances.at(i)) {
            continue;
        }
        if (QQmlContext* const context = m_instanceContexts.at(i).data()) {
            context->deleteLater();
        }
        m_instances.removeAt(i);
        m_instanceScreens.removeAt(i);
        m_instanceContexts.removeAt(i);
        m_instanceData.removeAt(i);
    }
    if (count() != before) {
        Q_EMIT countChanged();
    }
}

void PerScreenPanels::syncWithModel()
{
    if (!m_built || !m_model || !m_delegate || !qmlEngine(this)) {
        return;
    }
    const int before = count();
    const int rows = m_model->rowCount();

    // Rows are matched to instances by their output. A model with no
    // `screen` role gives no identity to match on, so its instances stay
    // as build() made them: a second pass would only duplicate them.
    QList<RowData> rowData;
    rowData.reserve(rows);
    bool keyed = rows > 0;
    for (int row = 0; row < rows; ++row) {
        rowData.append(readRow(row));
        keyed = keyed && rowData.constLast().hasScreenRole && rowData.constLast().screen;
    }
    if (rows > 0 && !keyed) {
        return;
    }

    // 1. Drop what is gone. An instance that the engine adopted belongs to
    //    its Surface: the engine removes it with the output, and the pointer
    //    here then reads null. An instance that is still our child was never
    //    adopted, so nobody else will free it.
    for (qsizetype i = m_instances.size(); i-- > 0;) {
        QObject* const obj = m_instances.at(i).data();
        QScreen* const screen = m_instanceScreens.at(i).data();
        bool inModel = false;
        for (const RowData& data : std::as_const(rowData)) {
            inModel = inModel || (screen && data.screen == screen);
        }
        if (obj && inModel) {
            continue;
        }
        if (obj && obj->parent() == this) {
            obj->deleteLater();
        }
        if (!obj || obj->parent() == this) {
            if (QQmlContext* const context = m_instanceContexts.at(i).data()) {
                context->deleteLater();
            }
            m_instances.removeAt(i);
            m_instanceScreens.removeAt(i);
            m_instanceContexts.removeAt(i);
            m_instanceData.removeAt(i);
        }
    }

    // 2. Refresh the rows that stay, and create the rows that are new.
    for (int row = 0; row < rows; ++row) {
        const RowData& data = rowData.at(row);
        const qsizetype at = m_instanceScreens.indexOf(QPointer<QScreen>(data.screen));
        if (at < 0) {
            createRow(row);
            continue;
        }
        if (m_instanceData.at(at) != data.modelData) {
            m_instanceData[at] = data.modelData;
            if (QQmlContext* const context = m_instanceContexts.at(at).data()) {
                context->setContextProperty(QStringLiteral("modelData"), data.modelData);
            }
        }
    }

    if (count() != before) {
        Q_EMIT countChanged();
    }
}

} // namespace PhosphorShell
