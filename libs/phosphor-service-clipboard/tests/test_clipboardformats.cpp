// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// ClipboardFormats with a fake clipboard. No test reads or writes a real one.

#include <PhosphorServiceClipboard/ClipboardFormats.h>

#include "fakeclipboardsource.h"

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTest>

#include <memory>
#include <utility>

namespace PhosphorServiceClipboard {

namespace {

const QString Uris = QStringLiteral("text/uri-list");
const QString Marks = QStringLiteral("application/x-cut");
const QString Text = QStringLiteral("text/plain");

using Data = QMap<QString, QByteArray>;

QVariantMap map(const Data& data)
{
    QVariantMap contents;
    for (auto it = data.cbegin(); it != data.cend(); ++it) {
        contents.insert(it.key(), *it);
    }
    return contents;
}

} // namespace

class ClipboardFormatsTest : public QObject
{
    Q_OBJECT

private:
    using Changes = QList<std::pair<quint64, QVariantMap>>;

    std::unique_ptr<ClipboardFormats> m_clipboard;
    FakeClipboardSource* m_source = nullptr;
    Changes m_changes;

private Q_SLOTS:
    void init()
    {
        auto source = std::make_unique<FakeClipboardSource>();
        m_source = source.get();
        m_clipboard.reset(new ClipboardFormats(std::move(source), nullptr));
        m_clipboard->setFormats({Uris, Marks});
        m_changes.clear();
        connect(m_clipboard.get(), &ClipboardFormats::contentsChanged, this,
                [this](quint64 number, const QVariantMap& contents) {
                    m_changes.append({number, contents});
                });
    }

    void theContentsComeTogether()
    {
        m_source->pushSelection({Text, Uris, Marks}, {{Text, "a"}, {Uris, "file:///a"}, {Marks, "1"}});
        QCOMPARE(m_changes, (Changes{{1, {}}}));
        // It reads nothing that nobody wants, and no more than the limit.
        QCOMPARE(m_source->reads.size(), 2);
        for (const FakeClipboardSource::Read& read : std::as_const(m_source->reads)) {
            QVERIFY(read.type != Text);
            QCOMPARE(read.maxBytes, ClipboardFormats::MaxFormatBytes);
        }
        QVERIFY(m_source->answer(1));
        QCOMPARE(m_changes.size(), 1);
        QVERIFY(m_source->answer());
        QCOMPARE(m_changes, (Changes{{1, {}}, {1, map({{Uris, "file:///a"}, {Marks, "1"}})}}));
    }

    void aContentWithoutTheFormats()
    {
        m_source->pushSelection({Text}, {{Text, "a"}});
        m_source->pushSelection({}, {});
        QCOMPARE(m_changes, (Changes{{1, {}}, {2, {}}}));
        QCOMPARE(m_source->lastId, quint64(0));
    }

    void aSecretIsNotRead()
    {
        m_source->pushSelection({Uris, QStringLiteral("x-kde-passwordManagerHint")}, {{Uris, "file:///a"}});
        QCOMPARE(m_changes, (Changes{{1, {}}}));
        QCOMPARE(m_source->lastId, quint64(0));
    }

    /// The bytes of the old content come late, or never. Its mark must not come with the
    /// new files.
    void aNextContentStopsTheReads()
    {
        m_source->pushSelection({Uris, Marks}, {{Uris, "file:///old"}, {Marks, "1"}});
        QVERIFY(m_source->answer(1));
        const quint64 stuck = m_source->reads.first().id;
        m_source->pushSelection({Uris}, {{Uris, "file:///new"}});
        QCOMPARE(m_source->canceled, QList<quint64>{stuck});
        QCOMPARE(m_changes, (Changes{{1, {}}, {2, {}}}));
        QVERIFY(m_source->answer());
        Q_EMIT m_source->readFinished(stuck, true, "file:///old");
        QCOMPARE(m_changes.last(), std::pair(quint64(2), map({{Uris, "file:///new"}})));
        QCOMPARE(m_changes.size(), 3);
    }

    /// Without one format, a cut could look like a copy.
    void aFormatThatFails_data()
    {
        QTest::addColumn<QByteArray>("marks");
        QTest::addColumn<bool>("isRead");
        QTest::addColumn<int>("starts");
        QTest::newRow("the read fails") << QByteArray("1") << false << 2;
        QTest::newRow("too large") << QByteArray(ClipboardFormats::MaxFormatBytes + 1, 'a') << true << 2;
        QTest::newRow("the read does not start") << QByteArray("1") << true << 1;
    }

    void aFormatThatFails()
    {
        QFETCH(const QByteArray, marks);
        QFETCH(const bool, isRead);
        QFETCH(const int, starts);
        m_source->startsLeft = starts;
        // The order of the reads is the one of the formats, so the good one is open.
        m_source->pushSelection({Uris, Marks}, {{Uris, "file:///a"}, {Marks, marks}});
        if (starts > 1) {
            QVERIFY(m_source->answer(1, isRead));
        }
        QCOMPARE(m_source->canceled.size(), 1);
        QVERIFY(m_source->reads.isEmpty());
        QCOMPARE(m_changes, (Changes{{1, {}}}));
        // The next content is not mixed with this one.
        m_source->startsLeft = 9;
        m_source->pushSelection({Marks}, {{Marks, "2"}});
        m_source->answerAll();
        QCOMPARE(m_changes, (Changes{{1, {}}, {2, {}}, {2, map({{Marks, "2"}})}}));
    }

    void theLargestFormat()
    {
        const QByteArray bytes(ClipboardFormats::MaxFormatBytes, 'a');
        m_source->pushSelection({Uris}, {{Uris, bytes}});
        m_source->answerAll();
        QCOMPARE(m_changes.size(), 2);
        QCOMPARE(m_changes.last().second.value(Uris).toByteArray().size(), bytes.size());
    }

    /// The other program ended before it gave the bytes, or it gives none.
    void aFormatWithNoBytes()
    {
        m_source->pushSelection({Uris, Marks}, {{Uris, "file:///a"}, {Marks, ""}});
        m_source->answerAll();
        m_source->pushSelection({Uris, Marks}, {{Uris, ""}, {Marks, "1"}});
        m_source->answerAll();
        QCOMPARE(m_changes, (Changes{{1, {}}, {2, {}}}));
    }

    void otherFormats()
    {
        QSignalSpy changed(m_clipboard.get(), &ClipboardFormats::formatsChanged);
        m_clipboard->setFormats({Text}); // no content yet
        QCOMPARE(changed.count(), 1);
        QVERIFY(m_changes.isEmpty());
        m_source->pushSelection({Text, Uris}, {{Text, "a"}, {Uris, "file:///a"}});
        m_clipboard->setFormats({Uris});
        QCOMPARE(changed.count(), 2);
        QCOMPARE(m_source->canceled.size(), 1);
        m_source->answerAll();
        QCOMPARE(m_changes, (Changes{{1, {}}, {2, {}}, {2, map({{Uris, "file:///a"}})}}));
        m_clipboard->setFormats({Uris});
        QCOMPARE(changed.count(), 2);
        QCOMPARE(m_changes.size(), 3);
    }

    void aFormatNamedTwice()
    {
        m_clipboard->setFormats({Uris, Uris});
        m_source->pushSelection({Uris}, {{Uris, "file:///a"}});
        m_source->answerAll();
        QCOMPARE(m_changes, (Changes{{1, {}}, {1, map({{Uris, "file:///a"}})}}));
    }

    void theOwnContents()
    {
        const Data data{{Uris, "file:///a"}, {Marks, "1"}};
        QVERIFY(m_clipboard->write(map(data)));
        QCOMPARE(m_source->own, data);
        m_source->pushOwn();
        m_source->answerAll();
        QCOMPARE(m_changes, (Changes{{1, {}}, {1, map(data)}}));

        QVERIFY(m_clipboard->replaceOwn(map({{Uris, "file:///b"}})));
        QCOMPARE(m_source->own, (Data{{Uris, "file:///b"}}));
        QVERIFY(m_clipboard->replaceOwn({}));
        QVERIFY(!m_source->own);
        QCOMPARE(m_source->clears, 1);
    }

    void theContentOfAnotherProgramStays()
    {
        QVERIFY(!m_clipboard->replaceOwn(map({{Uris, "file:///b"}})));
        QVERIFY(!m_source->own);
        QVERIFY(m_clipboard->write(map({{Uris, "file:///a"}})));
        m_source->pushSelection({Text}, {{Text, "a"}});
        QVERIFY(!m_clipboard->replaceOwn(map({{Uris, "file:///b"}})));
        QVERIFY(!m_clipboard->replaceOwn({}));
        QVERIFY(m_clipboard->write({}));
        QCOMPARE(m_source->clears, 0);
        QVERIFY(!m_source->own);
        // But a new content of this program replaces it.
        QVERIFY(m_clipboard->write(map({{Uris, "file:///b"}})));
        QVERIFY(m_source->own);
    }

    void aClipboardThatTakesNothing()
    {
        m_source->isBroken = true;
        QVERIFY(!m_clipboard->write(map({{Uris, "file:///a"}})));
    }

    /// The news of the write can come inside of it or later. The reads belong to the
    /// next content in both cases.
    void aSlotThatWrites_data()
    {
        QTest::addColumn<bool>("isLater");
        QTest::newRow("at once") << false;
        QTest::newRow("later") << true;
    }

    void aSlotThatWrites()
    {
        QFETCH(const bool, isLater);
        connect(m_clipboard.get(), &ClipboardFormats::contentsChanged, this, [this, isLater](quint64 number) {
            if (number == 1 && !m_source->own) {
                m_clipboard->write(map({{Uris, "file:///mine"}}));
                if (!isLater) {
                    m_source->pushOwn();
                }
            }
        });
        m_source->pushSelection({Uris}, {{Uris, "file:///other"}});
        if (isLater) {
            m_source->pushOwn();
        }
        QCOMPARE(m_source->reads.size(), 1);
        QCOMPARE(m_source->canceled.size(), isLater ? 1 : 0);
        m_source->answerAll();
        QCOMPARE(m_changes, (Changes{{1, {}}, {2, {}}, {2, map({{Uris, "file:///mine"}})}}));
    }

    void aSlotThatDeletes_data()
    {
        QTest::addColumn<int>("signal");
        QTest::newRow("no contents") << 1;
        QTest::newRow("the contents") << 2;
        QTest::newRow("other formats") << 3;
    }

    void aSlotThatDeletes()
    {
        QFETCH(const int, signal);
        connect(m_clipboard.get(), &ClipboardFormats::contentsChanged, this, [this, signal] {
            if (m_changes.size() == signal) {
                m_clipboard.reset();
            }
        });
        m_source->pushSelection({Uris}, {{Uris, "file:///a"}});
        if (m_clipboard) {
            QVERIFY(m_source->answer()); // the source goes with the clipboard
        }
        if (m_clipboard) {
            m_clipboard->setFormats({Marks});
        }
        QVERIFY(!m_clipboard);
        QCOMPARE(m_changes.size(), signal);
    }

    /// An app wires two objects in QML, so the bytes go through JavaScript and back.
    void theBytesInQml()
    {
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("clipboard"), m_clipboard.get());
        QQmlComponent component(&engine);
        component.setData(R"(
import QtQml

QtObject {
    id: root
    property int calls: 0
    property double number: 0
    property bool isTaken: false
    readonly property Connections connections: Connections {
        target: clipboard
        function onContentsChanged(number, contents) {
            root.calls += 1;
            root.number = number;
            if (Object.keys(contents).length > 0 && !root.isTaken) {
                root.isTaken = clipboard.write(contents);
            }
        }
    }
}
)",
                          QUrl(QStringLiteral("qrc:/test_formats.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QByteArray bytes("file:///a%20b\r\n");
        bytes.append('\0').append('\xff');
        const Data data{{Uris, bytes}, {Marks, "1"}};
        m_source->pushSelection({Uris, Marks}, data);
        m_source->answerAll();
        QCOMPARE(root->property("calls").toInt(), 2);
        QCOMPARE(root->property("number").toDouble(), 1.0);
        QVERIFY(root->property("isTaken").toBool());
        QCOMPARE(m_source->own, data);
    }

    void withoutACompositor()
    {
        ClipboardFormats clipboard;
        QVERIFY(!clipboard.isSupported());
        QSignalSpy changed(&clipboard, &ClipboardFormats::contentsChanged);
        clipboard.setFormats({Uris});
        QVERIFY(!clipboard.write(map({{Uris, "file:///a"}})));
        QVERIFY(!clipboard.replaceOwn({}));
        QVERIFY(clipboard.write({}));
        QCOMPARE(changed.count(), 0);
    }
};

} // namespace PhosphorServiceClipboard

QTEST_GUILESS_MAIN(PhosphorServiceClipboard::ClipboardFormatsTest)
#include "test_clipboardformats.moc"
