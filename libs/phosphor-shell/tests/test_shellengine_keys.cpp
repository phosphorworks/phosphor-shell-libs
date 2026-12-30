// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The rule of the engine for a held Escape: one hold is one press, in each window of the program.

#include "../../../tests/HeldKey.h"

#include <PhosphorShell/ShellEngine.h>

#include <QKeyEvent>
#include <QObject>
#include <QQuickWindow>
#include <QStringList>
#include <QTest>
#include <QWindow>

#include <memory>

using namespace PhosphorShell;

namespace {

/// Notes the keys that come to the window or the item it watches.
class KeyLog : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
            const auto* key = static_cast<QKeyEvent*>(event);
            entries << (event->type() == QEvent::KeyPress ? QStringLiteral("press") : QStringLiteral("release"))
                    + (key->isAutoRepeat() ? QStringLiteral(" again") : QString());
        }
        return QObject::eventFilter(watched, event);
    }

    QStringList entries;
};

const QStringList kOnce{QStringLiteral("press"), QStringLiteral("release")};
const QStringList kEachRepeat{QStringLiteral("press"),       QStringLiteral("release again"),
                              QStringLiteral("press again"), QStringLiteral("release again"),
                              QStringLiteral("press again"), QStringLiteral("release again"),
                              QStringLiteral("press again"), QStringLiteral("release again"),
                              QStringLiteral("press again"), QStringLiteral("release")};

} // namespace

class TestShellEngineKeys : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aHeldEscapeIsOnePress()
    {
        const ShellEngine engine({});
        QQuickWindow window;
        KeyLog log;
        window.installEventFilter(&log);
        HeldKey key;
        key.hold(window.contentItem(), Qt::Key_Escape);
        QCOMPARE(log.entries.count(QStringLiteral("press")), 1);
        QCOMPARE(log.entries.count(QStringLiteral("press again")), 0);
        // The release passes, also the ones between the repeats.
        QCOMPARE(log.entries.count(QStringLiteral("release")), 1);
        QCOMPARE(log.entries.count(QStringLiteral("release again")), 4);

        // The next press is a press of its own.
        log.entries.clear();
        key.press(window.contentItem(), Qt::Key_Escape);
        key.release(window.contentItem(), Qt::Key_Escape);
        QCOMPARE(log.entries, kOnce);
    }

    void eachOtherKeyRepeats_data()
    {
        QTest::addColumn<int>("key");
        QTest::newRow("Backspace") << int(Qt::Key_Backspace);
        QTest::newRow("Down") << int(Qt::Key_Down);
        QTest::newRow("Tab") << int(Qt::Key_Tab);
        QTest::newRow("Space") << int(Qt::Key_Space);
        QTest::newRow("Return") << int(Qt::Key_Return);
        QTest::newRow("A") << int(Qt::Key_A);
    }

    void eachOtherKeyRepeats()
    {
        QFETCH(const int, key);
        const ShellEngine engine({});
        QQuickWindow window;
        KeyLog log;
        window.installEventFilter(&log);
        HeldKey().hold(window.contentItem(), key);
        QCOMPARE(log.entries, kEachRepeat);
    }

    // A window that is not one of Qt Quick is not a surface of the shell.
    void anotherKindOfWindowGetsEachRepeat()
    {
        const ShellEngine engine({});
        QWindow window;
        KeyLog log;
        window.installEventFilter(&log);
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier, {}, true);
        QCoreApplication::sendEvent(&window, &repeat);
        QCOMPARE(log.entries, QStringList{QStringLiteral("press again")});
    }

    void theRuleEndsWithTheEngine()
    {
        auto engine = std::make_unique<ShellEngine>(ShellEngine::Deps{});
        engine.reset();
        QQuickWindow window;
        KeyLog log;
        window.installEventFilter(&log);
        HeldKey().hold(window.contentItem(), Qt::Key_Escape);
        QCOMPARE(log.entries, kEachRepeat);
    }
};

QTEST_MAIN(TestShellEngineKeys)
#include "test_shellengine_keys.moc"
