// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dialogscene.h"
#include "testhome.h"

#include <PhosphorServiceFiles/AppLinks.h>
#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/FileOpener.h>
#include <PhosphorServiceFiles/FileTransfer.h>

#include <QDateTime>
#include <QJSValue>
#include <QTest>

using namespace PhosphorServiceFiles;

/// The dialogs with the types of phosphor-service-files, as an app passes them.
class TestRealData : public QObject
{
    Q_OBJECT

    const TestHome m_home;

    QVariant m_token;

public Q_SLOTS:
    void takeToken(const QVariant& token)
    {
        m_token = token.metaType() == QMetaType::fromType<QJSValue>() ? token.value<QJSValue>().toVariant() : token;
    }

private Q_SLOTS:
    /// The token is bytes, and allow() takes only the exact ones.
    void theTokenOfTheInspection()
    {
        DialogScene s(R"(
            AllowLaunchDialog {
                objectName: "dialog"
                homeFolder: "/home/maya"
                _calmTime: 0
            }
        )");
        QVERIFY(connect(s.dialog, SIGNAL(allowRequested(QVariant)), this, SLOT(takeToken(QVariant))));
        AppLinkInfo info;
        info.displayName = u"New game"_s;
        info.commandText = u"/home/maya/start.sh"_s;
        info.workingFolder = u"/home/maya"_s;
        info.token = QByteArray("\x00\xff t", 4);
        AppLinkAction action;
        action.name = u"Level editor"_s;
        action.commandText = u"/home/maya/start.sh --editor"_s;
        action.hasFaultyLine = true;
        info.actions = {action};
        s.set("info", QVariant::fromValue(info));
        QCOMPARE(s.texts().sliced(2),
                 (QStringList{u"The command in this file has a mistake. Exactly the text below starts."_s, u"Command"_s,
                              info.commandText, u"Action \"Level editor\""_s, action.commandText}));
        QTRY_VERIFY(s.isCalm());
        s.click(u"Allow and start"_s);
        QCOMPARE(m_token.toByteArray(), info.token);
        QCOMPARE(s.warnings, QStringList());
    }

    /// The kinds, the time in nanoseconds and the number of the question.
    void theQuestionOfACopy()
    {
        DialogScene s(R"(
            NameConflictDialog {
                objectName: "dialog"
                canReplace: true
                _calmTime: 0
                onReplaceRequested: (question, forAll) => root.note(question, forAll)
            }
        )");
        const qint64 second = 1'000'000'000;
        FileConflict conflict;
        conflict.question = 7;
        conflict.label = u"Projects"_s;
        conflict.existing.place = u"Desktop"_s;
        conflict.existing.kind = EntryKind::Folder;
        conflict.existing.modified = QDateTime(QDate(2026, 12, 10), QTime(8, 31)).toSecsSinceEpoch() * second;
        conflict.incoming.place = u"Documents"_s;
        conflict.incoming.size = 702;
        conflict.incoming.modified = QDateTime(QDate(2026, 12, 10), QTime(9, 15)).toSecsSinceEpoch() * second;
        conflict.incoming.isNewer = true;
        s.set("conflict", QVariant::fromValue(conflict));
        QCOMPARE(s.texts(),
                 (QStringList{u"Projects is already on the desktop"_s, u"Desktop"_s, u"Folder"_s, u"2026-12-10 08:31"_s,
                              u"Documents"_s, u"Newer"_s, u"702 B"_s, u"2026-12-10 09:15"_s}));
        QTRY_VERIFY(s.isCalm());
        s.click(u"Replace"_s);
        QCOMPARE(s.asked(), QStringList{u"7 false"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    /// The name of a file cannot change the sentence, also with a line break or a mark that turns the text.
    void theNameOfAnUndoThatChangedNothing_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("shown");
        QTest::newRow("line break and bell") << u"Pro\njects\a"_s << u"Pro\uFFFDjects\uFFFD"_s;
        QTest::newRow("override") << u"evil\u202Egnp.exe"_s << u"evil\uFFFDgnp.exe"_s;
        QTest::newRow("isolates") << u"\u2067a\u2069\u2069b"_s << u"\uFFFDa\uFFFD\uFFFDb"_s;
        // The letters keep their direction, and the card keeps that inside the name.
        QTest::newRow("from right to left") << u"\u05D0\u05D1.\u200F OK"_s << u"\u2068\u05D0\u05D1.\uFFFD OK\u2069"_s;
        QTest::newRow("places") << u"%1 %2 <b>$&"_s << u"%1 %2 <b>$&"_s;
    }

    void theNameOfAnUndoThatChangedNothing()
    {
        QFETCH(const QString, name);
        QFETCH(const QString, shown);
        const QString label = displayText(name);
        for (const QString& undo : {u"copy"_s, u"move"_s}) {
            DialogScene s(R"(
                FileTasks {
                    objectName: "dialog"
                    _calmTime: 0
                }
            )");
            const QVariantMap failure{{u"label"_s, label}, {u"cause"_s, u"oldMissing"_s}, {u"oldInTrash"_s, u"gone"_s}};
            s.set("tasks",
                  QVariantList{QVariantMap{{u"id"_s, 1},
                                           {u"undo"_s, undo},
                                           {u"label"_s, label},
                                           {u"cause"_s, u"oldMissing"_s},
                                           {u"failures"_s, QVariantList{failure}}}});
            QStringList details;
            for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
                if (const QVariant detail = item->property("detail"); detail.isValid()) {
                    details.append(detail.toString());
                }
            }
            QCOMPARE(details,
                     QStringList{u"The "_s + undo + u" of "_s + shown + u" is not undone. The old "_s + shown
                                 + u" is not in the trash any more."_s});
            QCOMPARE(s.warnings, QStringList());
        }
    }

    void theListOfTheApps()
    {
        DialogScene s(R"(
            OpenWithDialog {
                objectName: "dialog"
                label: "Notes.txt"
                _calmTime: 0
                onPicked: (id, always) => root.note(id, always)
            }
        )");
        FileOpenApp files;
        files.id = u"org.example.files.desktop"_s;
        files.name = u"Files"_s;
        FileOpenApp browser;
        browser.id = u"org.example.browser.desktop"_s;
        browser.name = u"Browser"_s;
        s.set("apps", QVariant::fromValue(QList<FileOpenApp>{files, browser}));
        s.focus();
        s.key(Qt::Key_Return);
        s.click(u"Files"_s);
        s.click(u"Open"_s);
        QCOMPARE(s.asked(), (QStringList{browser.id + u" false"_s, files.id + u" false"_s}));
        QCOMPARE(s.warnings, QStringList());
    }
};

QTEST_MAIN(TestRealData)
#include "test_realdata.moc"
