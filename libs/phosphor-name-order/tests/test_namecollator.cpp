// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorNameOrder/NameCollator.h>

#include <QTest>

#include <algorithm>

using namespace Qt::StringLiterals;

class TestNameCollator : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theOrderOfTheNames_data()
    {
        QTest::addColumn<QLocale>("locale");
        QTest::newRow("no locale") << QLocale::c();
        QTest::newRow("English") << QLocale(QLocale::English);
        QTest::newRow("French") << QLocale(QLocale::French);
    }

    void theOrderOfTheNames()
    {
        QFETCH(QLocale, locale);
        QLocale::setDefault(locale);
        const QStringList expected{u"alpha"_s,   u"Beta"_s,   u"Écran"_s,   u"files"_s,
                                   u"Firefox"_s, u"Tool 2"_s, u"Tool 10"_s, u"zebra"_s};
        QStringList names = expected;
        std::ranges::reverse(names);
        std::ranges::sort(names, [collator = PhosphorNameOrder::nameCollator()](const QString& a, const QString& b) {
            return PhosphorNameOrder::compareNames(collator, a, b) < 0;
        });
        QCOMPARE(names, expected);
    }

    /// In Swedish, this letter comes after z.
    void theLocaleOfTheUserDecides()
    {
        QLocale::setDefault(QLocale(QLocale::Swedish));
        QVERIFY(PhosphorNameOrder::compareNames(PhosphorNameOrder::nameCollator(), u"Ö", u"Z") > 0);
        QLocale::setDefault(QLocale(QLocale::English));
        QVERIFY(PhosphorNameOrder::compareNames(PhosphorNameOrder::nameCollator(), u"Ö", u"Z") < 0);
    }

    /// The collator does not see the zeros.
    void onlyEqualNamesAreEqual()
    {
        const QCollator collator = PhosphorNameOrder::nameCollator();
        QCOMPARE(collator.compare(u"Tool 02", u"Tool 2"), 0);
        QVERIFY(PhosphorNameOrder::compareNames(collator, u"Tool 02", u"Tool 2") < 0);
        QVERIFY(PhosphorNameOrder::compareNames(collator, u"Tool 2", u"Tool 02") > 0);
        QCOMPARE(PhosphorNameOrder::compareNames(collator, u"Tool 2", u"Tool 2"), 0);
    }

    void cleanup()
    {
        QLocale::setDefault(QLocale::system());
    }
};

QTEST_GUILESS_MAIN(TestNameCollator)
#include "test_namecollator.moc"
