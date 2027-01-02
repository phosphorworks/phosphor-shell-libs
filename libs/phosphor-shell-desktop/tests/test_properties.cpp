// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dialogscene.h"
#include "testhome.h"

#include <PhosphorShellDesktop/IconKind.h>

#include <QDateTime>
#include <QImage>
#include <QTest>

namespace IconKind = PhosphorShellDesktop::IconKind;

namespace {

constexpr auto kProperties = R"(
    PropertiesDialog {
        objectName: "dialog"
        _calmTime: 0
        onAccepted: root.note("closed")
        onRejected: root.note("rejected")
        onLaunchingRequested: allow => root.note("launching", allow)
    }
)";

const QString kFolder = u"/home/maya/Desktop"_s;

QVariantMap picture()
{
    return {{u"label"_s, u"North coast.png"_s},
            {u"kind"_s, IconKind::Picture},
            {u"typeText"_s, u"PNG picture"_s},
            {u"folder"_s, kFolder},
            {u"size"_s, 2'400'000},
            {u"pictureWidth"_s, 3840},
            {u"pictureHeight"_s, 2160},
            {u"modified"_s, QDateTime(QDate(2026, 12, 10), QTime(8, 31)).toMSecsSinceEpoch() * 1'000'000},
            {u"canRead"_s, true},
            {u"canChange"_s, true}};
}

QVariantMap app(bool mayLaunch, const QString& command = u"browser --new-window"_s)
{
    return {{u"label"_s, u"Browser"_s},
            {u"kind"_s, IconKind::AppLink},
            {u"commandText"_s, command},
            {u"path"_s, u"/home/maya/Desktop/browser.desktop"_s},
            {u"mayLaunch"_s, mayLaunch}};
}

} // namespace

class TestProperties : public QObject
{
    Q_OBJECT

    const TestHome m_home;

private Q_SLOTS:
    void theRows_data()
    {
        QTest::addColumn<QVariantMap>("facts");
        QTest::addColumn<QString>("texts");
        const auto row = [](const char* name, const QVariantMap& facts, const char* texts) {
            QTest::newRow(name) << facts << QString::fromUtf8(texts);
        };
        row("picture", picture(),
            "North coast.png|Kind|PNG picture|Folder|/home/maya/Desktop|Size|2.4 MB|Dimensions|3840 × 2160|Changed|"
            "2026-12-10 08:31|Access|Read and change");
        const QVariantMap several{{u"count"_s, 3}, {u"folders"_s, 1}, {u"files"_s, 2}, {u"folder"_s, kFolder}};
        QVariantMap sized = several;
        sized[u"size"_s] = 148'000'000;
        row("several", sized, "3 selected|Content|1 folder, 2 files|Folder|/home/maya/Desktop|Size|148 MB");
        row("several with no known size", several, "3 selected|Content|1 folder, 2 files|Folder|/home/maya/Desktop");
        row("more folders", {{u"count"_s, 5}, {u"folders"_s, 4}, {u"files"_s, 1}},
            "5 selected|Content|4 folders, 1 file");
        row("only files", {{u"count"_s, 2}, {u"files"_s, 2}}, "2 selected|Content|2 files");
        row("app", app(true),
            "Browser|Kind|Link to an app|Command|browser --new-window|File|/home/maya/Desktop/browser.desktop|"
            "Allow launching");
        row("location",
            {{u"label"_s, u"Studio server"_s},
             {u"kind"_s, IconKind::LocationLink},
             {u"url"_s, u"https://studio.example/files"_s},
             {u"path"_s, u"/home/maya/Desktop/studio.desktop"_s}},
            "Studio server|Kind|Link to a location|Address|https://studio.example/files|File|"
            "/home/maya/Desktop/studio.desktop");
        row("folder",
            {{u"label"_s, u"Projects"_s}, {u"kind"_s, IconKind::Folder}, {u"canRead"_s, true}, {u"canChange"_s, false}},
            "Projects|Kind|Folder|Access|Read only");
        row("link",
            {{u"label"_s, u"Work"_s},
             {u"kind"_s, IconKind::Folder},
             {u"linkTarget"_s, u"/home/maya/Work"_s},
             {u"canRead"_s, false}},
            "Work|Kind|Link|Original|/home/maya/Work|Access|No access");
        row("trash", {{u"label"_s, u"Trash"_s}, {u"kind"_s, IconKind::Trash}, {u"items"_s, 0}, {u"size"_s, 0}},
            "Trash|Kind|Trash|Content|0 items|Size|0 B");
        // A null is no value.
        const QVariant null = QVariant::fromValue(nullptr);
        row("nothing known",
            {{u"label"_s, u"Trash"_s},
             {u"kind"_s, IconKind::Trash},
             {u"items"_s, null},
             {u"size"_s, null},
             {u"modified"_s, null},
             {u"pictureWidth"_s, null},
             {u"canRead"_s, null},
             {u"canChange"_s, null}},
            "Trash|Kind|Trash");
        row("access that is not known", {{u"label"_s, u"data"_s}, {u"kind"_s, IconKind::File}, {u"canRead"_s, true}},
            "data|Kind|File");
        row("a file that is only for writing",
            {{u"label"_s, u"data"_s}, {u"kind"_s, IconKind::File}, {u"canRead"_s, false}, {u"canChange"_s, true}},
            "data|Kind|File");
        row("app with no answer", {{u"label"_s, u"Browser"_s}, {u"kind"_s, IconKind::AppLink}, {u"mayLaunch"_s, null}},
            "Browser|Kind|Link to an app");
        row("unknown type", {{u"label"_s, u"data"_s}, {u"kind"_s, IconKind::File}}, "data|Kind|File");
    }

    void theRows()
    {
        QFETCH(const QVariantMap, facts);
        QFETCH(const QString, texts);
        DialogScene s(kProperties);
        s.set("facts", facts);
        QCOMPARE(s.texts().join(u'|'), texts);
        QVERIFY(s.button(u"Close"_s));
        QVERIFY(!s.named(u"preview"_s));
        QCOMPARE(s.named(u"switch"_s) != nullptr, facts.value(u"mayLaunch"_s).typeId() == QMetaType::Bool);
        QCOMPARE(s.warnings, QStringList());
    }

    /// The name of the file is data, also in the address of its picture.
    void thePictureOfAFile()
    {
        const QString path = m_home.path(u"50% #1? ü.png"_s);
        QImage image(1200, 900, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(path));
        DialogScene s(kProperties);
        s.set("facts", picture());
        const qreal without = s.dialog->height();
        s.set("previewPath", path);
        const QQuickItem* const preview = s.named(u"preview"_s);
        QVERIFY(preview);
        QTRY_VERIFY(preview->property("ready").toBool());
        const qreal height = s.dialog->height();
        QVERIFY(height > without);
        QCOMPARE(preview->height(), 150.0);
        // Only a path loads.
        s.set("previewPath", u"file:example.com/a.png"_s);
        QVERIFY(!s.named(u"preview"_s));
        QCOMPARE(preview->property("source").toUrl(), QUrl());
    }

    /// The switch only asks, and it shows what is true.
    void theSwitchOnlyAsks()
    {
        DialogScene s(kProperties);
        s.set("facts", app(false));
        QQuickItem* const toggle = s.named(u"switch"_s);
        QVERIFY(!toggle->property("checked").toBool());
        s.click(toggle);
        QCOMPARE(s.asked(), QStringList{u"launching true"_s});
        QVERIFY(!toggle->property("checked").toBool());
        s.set("facts", app(true));
        QVERIFY(toggle->property("checked").toBool());
        toggle->forceActiveFocus(Qt::TabFocusReason);
        s.key(Qt::Key_Space);
        QCOMPARE(s.asked(), (QStringList{u"launching true"_s, u"launching false"_s}));
        QVERIFY(toggle->property("checked").toBool());
        s.set("facts", app(false));
        QVERIFY(!toggle->property("checked").toBool());
        // Return on the switch closes the card, and asks for nothing.
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked().last(), u"closed"_s);
        QCOMPARE(s.asked().size(), 3);
        QCOMPARE(s.warnings, QStringList());
    }

    /// The second click of a double click does not ask for the opposite.
    void aDoubleClickAsksOneTime()
    {
        DialogScene s(kProperties);
        s.set("facts", app(true));
        s.dialog->setProperty("_calmTime", 60'000);
        const QQuickItem* const toggle = s.named(u"switch"_s);
        s.click(toggle);
        s.dialog->setProperty("facts", app(false));
        s.settle();
        s.click(toggle);
        s.click(toggle);
        QCOMPARE(s.asked(), QStringList{u"launching false"_s});
        QVERIFY(!toggle->property("checked").toBool());
    }

    /// A switch that nobody sees gets no key.
    void theSwitchGoes()
    {
        DialogScene s(kProperties);
        s.set("facts", app(false));
        s.focus();
        QVERIFY(s.tabTo(s.named(u"switch"_s)));
        QVariantMap facts = app(false);
        facts.remove(u"mayLaunch"_s);
        s.set("facts", facts);
        s.key(Qt::Key_Space);
        QCOMPARE(s.asked(), QStringList());
        QVERIFY(s.dialog->hasActiveFocus());
        // The switch showed the focus ring, so the card shows it.
        QVERIFY(s.dialog->property("visualFocus").toBool());

        s.set("facts", app(false));
        s.named(u"switch"_s)->forceActiveFocus(Qt::MouseFocusReason);
        s.set("facts", facts);
        QVERIFY(s.dialog->hasActiveFocus());
        QVERIFY(!s.dialog->property("visualFocus").toBool());
    }

    void theKeysCloseIt()
    {
        DialogScene s(kProperties);
        s.set("facts", picture());
        s.focus();
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Escape);
        s.click(u"Close"_s);
        QCOMPARE(s.asked(), (QStringList{u"closed"_s, u"closed"_s, u"closed"_s}));
        s.set("facts", QVariant());
        QCOMPARE(s.warnings, QStringList());
    }

    /// Only the rows scroll. The switch at their end shows when it gets the keyboard.
    void aLongCommand()
    {
        DialogScene s(kProperties);
        s.set("maximumHeight", 400);
        s.set("facts", app(true, QString(u"/bin/a --word "_s).repeated(200)));
        QVERIFY(s.dialog->height() <= 400);
        const QQuickItem* const rows = s.named(u"rows"_s);
        QCOMPARE(rows->property("contentY").toReal(), 0.0);
        s.focus();
        QVERIFY(s.tabTo(rows));
        const QQuickItem* const toggle = s.named(u"switch"_s);
        QVERIFY(s.tabTo(toggle));
        QVERIFY(rows->boundingRect().contains(toggle->mapRectToItem(rows, toggle->boundingRect())));
    }

    /// Space would change a switch that the user cannot see.
    void theSwitchWithTheKeyboardStaysInView()
    {
        DialogScene s(kProperties);
        s.set("maximumHeight", 700);
        s.set("facts", app(true));
        const QQuickItem* const rows = s.named(u"rows"_s);
        const QQuickItem* const toggle = s.named(u"switch"_s);
        const auto isInView = [&] {
            return rows->boundingRect().contains(toggle->mapRectToItem(rows, toggle->boundingRect()));
        };
        s.focus();
        QVERIFY(s.tabTo(toggle));
        QVERIFY(isInView());
        // The rows get their new height in a frame, and the view follows after it.
        s.set("maximumHeight", 250);
        QTRY_VERIFY(isInView());
        s.set("facts", app(true, QString(u"/bin/a --word "_s).repeated(200)));
        QVERIFY(toggle->hasActiveFocus());
        QTRY_VERIFY(isInView());
    }

    /// The name in an app link has no limit.
    void aLongName()
    {
        DialogScene s(kProperties);
        s.set("maximumHeight", 536);
        QVariantMap facts = app(true);
        facts[u"label"_s] = QString(u"Safe app "_s).repeated(400);
        s.set("facts", facts);
        QVERIFY(s.dialog->height() <= 536);
        QVERIFY(s.texts().first().size() < 130);
        QVERIFY(s.texts().first().endsWith(u'\u2026'));
        const QQuickItem* const close = s.button(u"Close"_s);
        QVERIFY(s.dialog->contains(s.dialog->mapFromItem(close, QPointF(1, close->height()))));
    }

    /// The rows are more important than the picture.
    void aLowMonitor()
    {
        DialogScene s(kProperties);
        s.set("facts", picture());
        s.set("previewPath", u"/a.png"_s);
        QVERIFY(s.named(u"preview"_s));
        s.set("maximumHeight", 260);
        QVERIFY(!s.named(u"preview"_s));
        QVERIFY(s.dialog->height() <= 260);
    }
};

QTEST_MAIN(TestProperties)
#include "test_properties.moc"
