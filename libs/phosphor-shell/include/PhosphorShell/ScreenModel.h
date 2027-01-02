// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/phosphorshell_export.h>

#include <QAbstractListModel>
#include <QList>
#include <QPointer>
#include <QScreen>
#include <QSize>

namespace PhosphorLayer {
class IScreenProvider;
} // namespace PhosphorLayer

namespace PhosphorShell {

// Not registered with QML directly — exposed via `PhosphorShell.screens`
// (the ShellGlobal context-property). Construction is internal to
// ShellEngine; QML can read it as a model but cannot instantiate it.
class PHOSPHORSHELL_EXPORT ScreenModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        ScreenRole = Qt::UserRole + 1,
        NameRole,
        WidthRole,
        HeightRole,
        IsPrimaryRole,
    };
    Q_ENUM(Role)

    explicit ScreenModel(PhosphorLayer::IScreenProvider* provider, QObject* parent = nullptr);
    ~ScreenModel() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private Q_SLOTS:
    void onScreensChanged();
    void onPrimaryScreenChanged();

private:
    PhosphorLayer::IScreenProvider* m_provider;
    /// Qt deletes the screen of an output that goes away before the provider tells about it. Such a row has no data.
    QList<QPointer<QScreen>> m_screens;
    /// The size of each row's screen when the model last reported it. Index-aligned with m_screens.
    QList<QSize> m_sizes;
    [[nodiscard]] QList<QSize> currentSizes() const;
    void setScreens(const QList<QScreen*>& screens);
};

} // namespace PhosphorShell
