// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
// Which lock service drives the one session lock of the process. No compositor:
// SessionLock then answers each lock() with `finished`.

#include "waylandsessionlock.h"

#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

#include <memory>

using namespace PhosphorServiceLock;

class TestWaylandSessionLock : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral("SessionLock already exists")));
    }

    void onlyTheDriverHearsTheLock()
    {
        WaylandSessionLock driver;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Another lock service exists")));
        WaylandSessionLock other;
        QSignalSpy driverFinished(&driver, &ISessionLock::finished);
        QSignalSpy otherFinished(&other, &ISessionLock::finished);

        // The second one gets its own answer, and the driver gets none.
        other.lock();
        QCOMPARE(otherFinished.count(), 0);
        QTRY_COMPARE(otherFinished.count(), 1);
        QCOMPARE(driverFinished.count(), 0);
        QVERIFY(!other.isHeld());
        QVERIFY(!other.isLocked());

        driver.lock();
        QTRY_COMPARE(driverFinished.count(), 1);
        QCOMPARE(otherFinished.count(), 1);
        QVERIFY(!driver.isHeld());
    }

    // As in a hot reload: the old service goes, then the new one starts.
    void theNextServiceDrivesTheLock()
    {
        auto first = std::make_unique<WaylandSessionLock>();
        first.reset();
        QTest::failOnWarning(QRegularExpression(QStringLiteral("Another lock service exists")));
        WaylandSessionLock second;
        QSignalSpy finished(&second, &ISessionLock::finished);
        second.lock();
        QTRY_COMPARE(finished.count(), 1);
    }
};

QTEST_MAIN(TestWaylandSessionLock)
#include "test_waylandsessionlock.moc"
