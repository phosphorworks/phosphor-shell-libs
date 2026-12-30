// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "hidings.h"

#include <QTest>

#include <optional>

using namespace PhosphorServiceFiles;

class HidingsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void watchSeesEachTime()
    {
        const HidingWatch before("a");
        QVERIFY(!before.wasHidden());
        std::optional<Hiding> hiding(std::in_place, "a");
        QVERIFY(before.wasHidden());
        const HidingWatch during("a");
        QVERIFY(during.wasHidden());
        hiding.reset();
        // It was hidden, also when it is not now.
        QVERIFY(before.wasHidden() && during.wasHidden());
        QVERIFY(!HidingWatch("a").wasHidden());
    }

    void twoHidingsOfOneName()
    {
        std::optional<Hiding> first(std::in_place, "a");
        std::optional<Hiding> second(std::in_place, "a");
        first.reset();
        QVERIFY(HidingWatch("a").wasHidden());
        second.reset();
        QVERIFY(!HidingWatch("a").wasHidden());
    }

    void names_data()
    {
        QTest::addColumn<QByteArray>("hidden");
        QTest::addColumn<QByteArray>("watched");
        QTest::addColumn<bool>("isOne");
        QTest::newRow("other name") << QByteArray("a") << QByteArray("b") << false;
        QTest::newRow("other number") << QByteArray("a") << QByteArray("a 2") << false;
        QTest::newRow("case") << QByteArray("a.TXT") << QByteArray("A.txt") << true;
        QTest::newRow("form of a letter") << QByteArray("\xC3\xA9") << QByteArray("e\xCC\x81") << true;
        QTest::newRow("no UTF-8") << QByteArray("a\xFF") << QByteArray("a\xFF") << true;
    }

    /// Some disks take two spellings as one name. Then the hidden entry is the watched one.
    void names()
    {
        QFETCH(QByteArray, hidden);
        QFETCH(QByteArray, watched);
        QFETCH(bool, isOne);
        const HidingWatch before(watched);
        const Hiding hiding(hidden);
        const HidingWatch during(watched);
        QCOMPARE(before.wasHidden(), isOne);
        QCOMPARE(during.wasHidden(), isOne);
    }
};

QTEST_GUILESS_MAIN(HidingsTest)

#include "test_hidings.moc"
