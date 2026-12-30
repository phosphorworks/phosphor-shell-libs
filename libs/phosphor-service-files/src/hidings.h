// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QString>

namespace PhosphorServiceFiles {

// While empty gives an entry of a trash a hidden name and looks at it, the name in the trash looks
// free. A move to the trash in another thread must know that. The names count for each trash of the
// process, and spellings that some disks take as one name count as one. That can only make a move
// more careful.

/// Empty hides the entry with this name, as long as the object is there.
class Hiding
{
public:
    explicit Hiding(const QByteArray& name);
    ~Hiding();
    Q_DISABLE_COPY_MOVE(Hiding)

private:
    const QString m_key;
};

/// Sees each `Hiding` of this name that is there at some time since the object was made.
class HidingWatch
{
public:
    explicit HidingWatch(const QByteArray& name);
    ~HidingWatch();
    Q_DISABLE_COPY_MOVE(HidingWatch)

    [[nodiscard]] bool wasHidden() const;

private:
    friend class Hiding;

    const QString m_key;
    bool m_wasHidden = false;
};

} // namespace PhosphorServiceFiles
