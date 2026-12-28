// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "filetestguard.h"

#include <PhosphorServiceFiles/FileActions.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QList>

#include <memory>

#include <sys/stat.h>

/// What the tests of the trash share. Each function works with an absolute
/// path, follows no link at its end, and ends the program when the path is
/// outside of the folder of the guard. They are plain calls, so a hook can use
/// them.
namespace TrashTest {

void setGuard(const FileTestGuard* guard);

[[nodiscard]] QByteArray root();
[[nodiscard]] QByteArray desktop();
/// The trash of the home.
[[nodiscard]] QByteArray trash();

bool put(const QByteArray& path, const QByteArray& content = {});
/// Makes the folders above it too.
bool putFolder(const QByteArray& path, mode_t mode = 0700);
bool putLink(const QByteArray& path, const QByteArray& target);
/// An entry of a trash with its info file.
bool putTrashed(const QByteArray& trash, const QByteArray& name, const QByteArray& content = "text");
/// Gives the folders of the user their rights back and removes the tree.
void clear(const QByteArray& path);

[[nodiscard]] QByteArray content(const QByteArray& path);
[[nodiscard]] QByteArray linkText(const QByteArray& path);
[[nodiscard]] mode_t modeOf(const QByteArray& path);
[[nodiscard]] bool exists(const QByteArray& path);
/// The names in a folder in the order of bytes.
[[nodiscard]] QByteArrayList names(const QByteArray& folder);
/// The numbers of the open descriptors of this process.
[[nodiscard]] QByteArrayList descriptors();
/// Each entry of a trash that has no info file.
[[nodiscard]] QByteArrayList entriesWithNoInfo(const QByteArray& trash);

/// The actions on the desktop folder, and the results that came.
class Actions : public QObject
{
    Q_OBJECT

public:
    Actions();

    [[nodiscard]] PhosphorServiceFiles::FileActions& operator*() const
    {
        return *m_actions;
    }
    [[nodiscard]] PhosphorServiceFiles::FileActions* operator->() const
    {
        return m_actions.get();
    }
    /// Waits for the end of the action with this id.
    [[nodiscard]] PhosphorServiceFiles::FileActionResult wait(quint64 id) const;
    [[nodiscard]] bool hasEnded(quint64 id) const;
    /// Lists the trash, and then begins to empty what is in the list.
    quint64 startEmpty() const;
    /// Waits for the end too.
    [[nodiscard]] PhosphorServiceFiles::FileActionResult empty() const;
    void end();

private:
    std::unique_ptr<PhosphorServiceFiles::FileActions> m_actions;
    QList<PhosphorServiceFiles::FileActionResult> m_results;
};

} // namespace TrashTest

#define SUCCEEDS(call)                                                                                                 \
    do {                                                                                                               \
        const PhosphorServiceFiles::FileActionResult r = m_actions->wait(call);                                        \
        QVERIFY2(r.error == PhosphorServiceFiles::FileActionError::NoError, qPrintable(r.reason));                     \
    } while (false)

#define FAILS(call, expected)                                                                                          \
    do {                                                                                                               \
        const PhosphorServiceFiles::FileActionResult r = m_actions->wait(call);                                        \
        QVERIFY2(r.error == PhosphorServiceFiles::FileActionError::expected, qPrintable(r.reason));                    \
        QVERIFY(!r.reason.isEmpty());                                                                                  \
    } while (false)
