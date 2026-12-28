// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QObject>

#include <memory>

namespace PhosphorServiceFiles {

/// How many entries the trash of the user has, for its icon. It counts the
/// trash of the home and that of each other disk that is mounted, and follows
/// the changes of all programs. It reads the disk in a thread of its own.
///
/// An entry with no info file counts. An info file with no entry does not.
class PHOSPHORSERVICEFILES_EXPORT TrashState : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(TrashState)
    /// 0 until the first count has ended.
    Q_PROPERTY(qint64 count READ count NOTIFY countChanged)
    Q_PROPERTY(bool isEmpty READ isEmpty NOTIFY isEmptyChanged)

public:
    explicit TrashState(QObject* parent = nullptr);
    ~TrashState() override;

    [[nodiscard]] qint64 count() const;
    [[nodiscard]] bool isEmpty() const;

Q_SIGNALS:
    void countChanged();
    void isEmptyChanged();

private:
    struct Watch;

    void setCount(qint64 count);

    std::unique_ptr<Watch> m_watch;
    qint64 m_count = 0;
};

} // namespace PhosphorServiceFiles
