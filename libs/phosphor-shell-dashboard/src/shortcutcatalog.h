// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

namespace PhosphorIpc {
class IpcReconnectingClient;
}

namespace PhosphorShellDashboard {

/**
 * @brief The shortcuts of the placement host, for the cheatsheet.
 *
 *     import Phosphor.Dashboard
 *     ShortcutCatalog { id: chords }
 *     Cheatsheet { catalog: chords.rows }
 *
 * Reads `placement.shortcuts()` from the socket `phosphor-placement` when the host is there, and again on its event
 * `placement.shortcutsChanged`. So a new key of the user reaches an open sheet at once. `rows` has one map for each
 * action, in the order of the host: `id, label, description, templatesDescription, category, mode, assigned,
 * triggers (string list)`. It is empty while no host runs.
 */
class ShortcutCatalog : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    /// Whether a placement host answers now.
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit ShortcutCatalog(QObject* parent = nullptr);
    ~ShortcutCatalog() override;

    [[nodiscard]] bool isAvailable() const;
    [[nodiscard]] QVariantList rows() const;
    [[nodiscard]] bool isLoading() const
    {
        return m_loading;
    }
    [[nodiscard]] QString error() const
    {
        return m_error;
    }
    Q_INVOKABLE void retry();

    /// Reads the shortcuts again. `rowsChanged` comes when they differ.
    Q_INVOKABLE void refresh();

    /// The answer of `placement.shortcuts()` as `rows`. Nothing when an entry is wrong or two have the same id.
    [[nodiscard]] static std::optional<QVariantList> readRows(const QJsonValue& answer);

Q_SIGNALS:
    void availableChanged();
    void rowsChanged();
    void loadingChanged();
    void errorChanged();

private:
    struct State
    {
        QVariantList rows;
        bool available = false;
        bool loading = false;
        QString error;
    };
    /// Takes all of @p state, and then tells what changed.
    void publish(const State& state);

    QVariantList m_rows;
    bool m_available = false;
    bool m_loading = false;
    QString m_error;
    // Each read has a new one, and an answer to an older read does not count.
    quint64 m_generation = 0;
    // Last, so no callback of it finds a member gone. Nothing without a runtime directory.
    std::unique_ptr<PhosphorIpc::IpcReconnectingClient> m_client;
};

} // namespace PhosphorShellDashboard
