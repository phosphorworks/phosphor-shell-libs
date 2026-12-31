// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <atomic>
#include <memory>
#include <vector>

namespace PhosphorServiceFiles {

/// A folder icon as the user saw it, by the roles `fileName` and `fileId` of its row.
struct FolderRow
{
    QByteArray name;
    QString id;

    [[nodiscard]] bool operator==(const FolderRow&) const = default;
};

/// Looks if folder icons are on the disk of their desktop folder, one after the other, in a thread of its own.
class DiskLooker : public QObject
{
    Q_OBJECT

public:
    /// `canceled` ends the work after the present look, whose answer still comes.
    explicit DiskLooker(std::shared_ptr<const std::atomic<bool>> canceled);

    void look(const QString& folder, const QString& home, const std::vector<FolderRow>& icons);

Q_SIGNALS:
    /// The desktop folder is open, so its disk answers.
    void opened();
    /// For each icon, in their order.
    void answered(bool isSameDisk);
    void ended();

private:
    const std::shared_ptr<const std::atomic<bool>> m_canceled;
};

} // namespace PhosphorServiceFiles
