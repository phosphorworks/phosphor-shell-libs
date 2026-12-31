// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "transfertest.h"

#include <memory>

/// What the tests of "Replace" share. The old entry and the new one have the name "a".
namespace ReplaceTest {

using namespace TransferTest;

/// The call that takes the old entry away from its name.
inline bool takesTheOld(const FileCalls::Call& call)
{
    return call.function == "renameat2" && call.from == "a" && call.folder == TrashTest::desktop();
}

/// The call that gives the new entry its name.
inline bool givesTheName(const FileCalls::Call& call)
{
    return call.function == "renameat2" && call.to == "a" && !call.folder.startsWith(TrashTest::trash())
        && !TrashTest::exists(at("a"));
}

/// The call that brings an entry back from the trash.
inline bool bringsBack(const FileCalls::Call& call)
{
    return call.function == "renameat2" && call.to == "a" && call.folder.startsWith(TrashTest::trash());
}

/// The folders and the actions of one test.
class Desk
{
public:
    void begin(const FileTestGuard& guard)
    {
        guard.checkEnvironment();
        FileCalls::reset();
        guard.setDisks({});
        TrashTest::clear(TrashTest::trash());
        TrashTest::clear(from());
        guard.resetDesktop();
        TrashTest::putFolder(from());
        m_session = std::make_unique<Session>();
    }
    /// The end of the program. The files stay.
    void stop()
    {
        m_session.reset();
        QVERIFY(FileCalls::waitForThreads());
    }
    /// The same, and another object goes on.
    void leave()
    {
        m_session.reset();
    }
    void end()
    {
        m_session.reset();
        FileCalls::end();
        TrashTest::clear(TrashTest::trash());
        TrashTest::clear(from());
        TrashTest::clear(TrashTest::desktop()); // also what a test locked before it failed
    }

    [[nodiscard]] Session& session() const
    {
        return *m_session;
    }
    PhosphorServiceFiles::FileActions* operator->() const
    {
        return m_session->operator->();
    }
    [[nodiscard]] PhosphorServiceFiles::FileActionResult wait(quint64 id) const
    {
        return m_session->actions.wait(id);
    }
    [[nodiscard]] PhosphorServiceFiles::FileConflict conflict(quint64 id) const
    {
        return m_session->conflict(id);
    }

    [[nodiscard]] quint64 start(bool isMove, const List& names = {"a"}) const
    {
        return isMove ? m_session->actions->moveHere(pathsOf(names)) : m_session->actions->copyHere(pathsOf(names));
    }
    /// Answers the question for "a" with "Replace".
    [[nodiscard]] quint64 replace(bool isMove) const
    {
        const quint64 id = start(isMove);
        m_session->actions->answer(conflict(id).question, PhosphorServiceFiles::FileConflictAnswer::Replace);
        return id;
    }

private:
    std::unique_ptr<Session> m_session;
};

} // namespace ReplaceTest
