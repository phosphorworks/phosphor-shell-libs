// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The key of a drag for browsers in a sandbox. The offscreen platform starts no real drag, so the tests send its
// events.

#include "dragshare.h"
#include "fakeshare.h"
#include "foreigndrag.h"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QRegularExpression>
#include <QTest>
#include <QWindow>

#include <memory>
#include <vector>

using namespace PhosphorShellDesktop;
using namespace Qt::StringLiterals;

namespace {

const QString kPortal = u"application/vnd.portal.files"_s;
const QString kList = u"text/uri-list"_s;
const QStringList kBefore{u"application/x-desktop-icons"_s, kList};
constexpr quint64 kFirst = 0x1'0000'0001;

/// A drag that runs. This program has two windows, and the drag comes first above one of them.
struct Drag
{
    explicit Drag(QObject* service, bool hasEntered = true)
        : share(std::make_unique<DragShare>(service, &drag, &data))
    {
        if (hasEntered) {
            enter(first);
        }
    }

    void enter(QWindow& window)
    {
        QDragEnterEvent event(EventPoint(), Qt::CopyAction, &data, Qt::LeftButton, {});
        QCoreApplication::sendEvent(&window, &event);
    }
    static void leave(QObject& from)
    {
        QDragLeaveEvent event;
        QCoreApplication::sendEvent(&from, &event);
    }

    /// The list never changes, and Qt programs read nothing else.
    [[nodiscard]] bool hasExactList() const
    {
        return data.data(kList) == list && data.formats().first(2) == kBefore && !data.hasUrls();
    }

    const QByteArray list = "file:///d/a.txt\r\nfile:///d/b.txt\r\n";
    IconDragData data{{{"a.txt", u"1"_s}, {"b.txt", u"2"_s}}, 0, list};
    QDrag drag{qGuiApp};
    std::unique_ptr<DragShare> share;
    QWindow first;
    QWindow second;
};

} // namespace

class OtherKind : public QObject
{
    Q_OBJECT

public:
    Q_INVOKABLE QString prepare(const QByteArrayList&, const QStringList&)
    {
        return QStringLiteral("7");
    }
};

class DragShareTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aDragToAnotherProgram()
    {
        FakeShare service;
        Drag drag(&service);
        QCOMPARE(service.calls, QStringList{u"prepare"_s});
        QCOMPARE(service.names, (QByteArrayList{"a.txt", "b.txt"}));
        QCOMPARE(service.ids, (QStringList{u"1"_s, u"2"_s}));
        // The exact list is the first offer. The format is there before its key.
        QCOMPARE(drag.data.formats(), kBefore + QStringList{kPortal});
        QVERIFY(drag.hasExactList());
        QCoreApplication::processEvents();
        QCOMPARE(service.calls.size(), 1);

        Drag::leave(drag.first);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls, (QStringList{u"prepare"_s, u"share %1"_s.arg(kFirst)}));
        // The list never waits for the key.
        QVERIFY(drag.hasExactList());
        QCOMPARE(service.calls.size(), 2);
        Q_EMIT service.keyReady(kFirst, "the key");
        QCOMPARE(drag.data.data(kPortal), "the key"_ba);
        QCOMPARE(drag.data.formats(), kBefore + QStringList{kPortal});
        QVERIFY(drag.hasExactList());

        // Back and away again.
        drag.enter(drag.first);
        Drag::leave(drag.first);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls.size(), 2);
        drag.share.reset();
        QCOMPARE(service.calls.last(), u"end %1"_s.arg(kFirst));
        QCOMPARE(service.calls.size(), 3);
        // The leave after the end belongs to no drag.
        Drag::leave(drag.first);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls.size(), 3);
    }

    // Another monitor, the bar or a menu. Nobody else can ask there.
    void toAnotherWindowOfThisProgram()
    {
        FakeShare service;
        Drag drag(&service);
        Drag::leave(drag.first);
        drag.enter(drag.second);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls, QStringList{u"prepare"_s});
        Drag::leave(drag.second);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls.last(), u"share %1"_s.arg(kFirst));
    }

    // The files are on their way to the portal, and another program asks for the key.
    void theQuestionComesBeforeTheKey()
    {
        FakeShare service;
        Drag drag(&service);
        Drag::leave(drag.first);
        service.keyInTime = "the key";
        // The question can also come before the next pass of the event loop.
        QCOMPARE(drag.data.data(kPortal), "the key"_ba);
        const QStringList calls{u"prepare"_s, u"share %1"_s.arg(kFirst), u"wait %1 for 20 ms"_s.arg(kFirst)};
        QCOMPARE(service.calls, calls);
        QCoreApplication::processEvents();
        QCOMPARE(drag.data.data(kPortal), "the key"_ba);
        Q_EMIT service.keyReady(kFirst, "the key");
        QCOMPARE(drag.data.data(kPortal), "the key"_ba);
        QCOMPARE(service.calls, calls);
    }

    // After one wait that was too long, the drag has no key any more. The next drag waits again.
    void theKeyIsTooLate()
    {
        FakeShare service;
        {
            Drag drag(&service);
            Drag::leave(drag.first);
            QCoreApplication::processEvents();
            QCOMPARE(drag.data.data(kPortal), QByteArray());
            QCOMPARE(service.calls.size(), 3);
            Q_EMIT service.keyReady(kFirst, "late");
            drag.enter(drag.first);
            Drag::leave(drag.first);
            QCoreApplication::processEvents();
            QCOMPARE(drag.data.data(kPortal), QByteArray());
            QCOMPARE(service.calls.size(), 3);
            QVERIFY(drag.hasExactList());
        }
        service.keyInTime = "next";
        Drag next(&service);
        Drag::leave(next.first);
        QCOMPARE(next.data.data(kPortal), "next"_ba);
    }

    // A program that gets no key takes the list, with each file of the drag.
    void theListStaysWholeWithoutAKey_data()
    {
        QTest::addColumn<QByteArray>("what");
        for (const char* const what : {"late", "refused", "empty", "no service any more"}) {
            QTest::newRow(what) << QByteArray(what);
        }
    }
    void theListStaysWholeWithoutAKey()
    {
        QFETCH(const QByteArray, what);
        std::vector<DraggedIcon> icons;
        QByteArray list;
        for (int i = 0; i < 200; ++i) {
            const QByteArray name = "file " + QByteArray::number(i) + ".txt";
            icons.push_back({name, QString::number(i)});
            list += "file:///d/" + name.toPercentEncoding() + "\r\n";
        }
        auto service = std::make_unique<FakeShare>();
        const bool goes = what == "no service any more";
        IconDragData data(icons, 0, list);
        QDrag drag{qGuiApp};
        auto share = std::make_unique<DragShare>(service.get(), &drag, &data);
        const auto isWhole = [&] {
            return data.data(kList) == list && data.formats() == kBefore + QStringList{kPortal};
        };
        QVERIFY(isWhole());
        if (goes) {
            service.reset();
        } else if (what == "empty") {
            Q_EMIT service->keyReady(kFirst, {});
        }
        // Programs ask for the two formats in any order, and more than one time.
        for (int i = 0; i < 2; ++i) {
            QCOMPARE(data.data(kPortal), QByteArray());
            QVERIFY(isWhole());
            if (what == "late") {
                Q_EMIT service->keyReady(kFirst, "late");
            }
        }
        share.reset();
        QVERIFY(goes || service->calls.filter(u"wait"_s).size() == 1);
        QCOMPARE(data.data(kList), list);
        QCOMPARE(data.data(kPortal), QByteArray());
    }

    // Qt sends no leave for a window that goes away, for example a message above another program.
    void theWindowGoesDuringTheDrag()
    {
        FakeShare service;
        service.keyInTime = "the key";
        Drag drag(&service, false);
        auto message = std::make_unique<QWindow>();
        drag.enter(*message);
        Q_EMIT drag.drag.actionChanged(Qt::CopyAction);
        QCOMPARE(service.calls, QStringList{u"prepare"_s});
        message.reset();
        Q_EMIT drag.drag.actionChanged(Qt::MoveAction);
        QCOMPARE(service.calls, (QStringList{u"prepare"_s, u"share %1"_s.arg(kFirst)}));
        QCOMPARE(drag.data.data(kPortal), "the key"_ba);
    }

    // Only another program asks for the key. So a question counts also when Qt sent no leave.
    void aQuestionWithNoLeave()
    {
        FakeShare service;
        service.keyInTime = "the key";
        const Drag drag(&service);
        QCOMPARE(drag.data.data(kPortal), "the key"_ba);
        QCOMPARE(service.calls.size(), 3);
    }

    // Some compositors send a leave after the drop too.
    void theDropOnThisProgram()
    {
        FakeShare service;
        Drag drag(&service);
        QDropEvent drop(QPointF(), Qt::CopyAction, &drag.data, Qt::LeftButton, {});
        QCoreApplication::sendEvent(&drag.first, &drop);
        Drag::leave(drag.first);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls, QStringList{u"prepare"_s});
    }

    // The pointer is so fast that the drag is above another program before the first event for a window of this one. So
    // no leave comes. The other program shows that it has the drag.
    void aDragThatWasNeverAboveThisProgram_data()
    {
        QTest::addColumn<bool>("asks");
        QTest::newRow("it asks for the key") << true;
        QTest::newRow("it accepts the drag") << false;
    }
    void aDragThatWasNeverAboveThisProgram()
    {
        QFETCH(const bool, asks);
        FakeShare service;
        service.keyInTime = "the key";
        Drag drag(&service, false);
        // Qt can tell this at the start.
        Q_EMIT drag.drag.actionChanged(Qt::IgnoreAction);
        QVERIFY(drag.hasExactList());
        QCoreApplication::processEvents();
        QCOMPARE(service.calls, QStringList{u"prepare"_s});
        if (!asks) {
            Q_EMIT drag.drag.actionChanged(Qt::CopyAction);
            Q_EMIT drag.drag.actionChanged(Qt::MoveAction);
            QCOMPARE(service.calls, (QStringList{u"prepare"_s, u"share %1"_s.arg(kFirst)}));
        }
        QCOMPARE(drag.data.data(kPortal), "the key"_ba);
        QCOMPARE(service.calls,
                 (QStringList{u"prepare"_s, u"share %1"_s.arg(kFirst), u"wait %1 for 20 ms"_s.arg(kFirst)}));
    }

    // A window of this program accepts the drag too.
    void theOwnWindowAccepts()
    {
        FakeShare service;
        Drag drag(&service);
        Q_EMIT drag.drag.actionChanged(Qt::MoveAction);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls, QStringList{u"prepare"_s});
    }

    // An item in a window gets events of its own.
    void aLeaveInsideTheWindow()
    {
        FakeShare service;
        const Drag drag(&service);
        QObject item;
        Drag::leave(item);
        QCoreApplication::processEvents();
        QCOMPARE(service.calls, QStringList{u"prepare"_s});
    }

    void theDragEndsOnTheWayOut()
    {
        FakeShare service;
        Drag drag(&service);
        Drag::leave(drag.first);
        drag.share.reset();
        QCoreApplication::processEvents();
        QCOMPARE(service.calls, (QStringList{u"prepare"_s, u"end %1"_s.arg(kFirst)}));
    }

    void theKeyOfAnotherDrag()
    {
        FakeShare service;
        Drag drag(&service);
        Q_EMIT service.keyReady(kFirst - 1, "old");
        Q_EMIT service.keyReady(kFirst & 0xffffffff, "short");
        QCOMPARE(drag.data.data(kPortal), QByteArray());
        drag.share.reset();
        Q_EMIT service.keyReady(kFirst, "late");
        QCOMPARE(drag.data.data(kPortal), QByteArray());
        QVERIFY(drag.hasExactList());
    }

    void nothingToShare_data()
    {
        QTest::addColumn<bool>("hasService");
        QTest::newRow("no service") << false;
        QTest::newRow("the service refuses") << true;
    }
    void nothingToShare()
    {
        QFETCH(const bool, hasService);
        FakeShare service;
        service.refuses = true;
        Drag drag(hasService ? &service : nullptr);
        QCOMPARE(drag.data.formats(), kBefore);
        Drag::leave(drag.first);
        QCoreApplication::processEvents();
        Q_EMIT service.keyReady(0, "key");
        drag.share.reset();
        QCOMPARE(service.calls, hasService ? QStringList{u"prepare"_s} : QStringList());
        QCOMPARE(drag.data.formats(), kBefore);
    }

    // The app gave an object that has other methods, or none. The drag goes on without the format.
    void anObjectOfAnotherKind_data()
    {
        QTest::addColumn<bool>("hasPrepare");
        QTest::newRow("no method") << false;
        QTest::newRow("another result") << true;
    }
    void anObjectOfAnotherKind()
    {
        QFETCH(const bool, hasPrepare);
        QObject plain;
        OtherKind other;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"prepare"_s));
        Drag drag(hasPrepare ? &other : &plain);
        QCOMPARE(drag.data.formats(), kBefore);
        Drag::leave(drag.first);
        QCoreApplication::processEvents();
        drag.share.reset();
        QVERIFY(drag.hasExactList());
    }

    void theServiceGoesDuringTheDrag()
    {
        auto service = std::make_unique<FakeShare>();
        Drag drag(service.get());
        service.reset();
        Drag::leave(drag.first);
        QCoreApplication::processEvents();
        QCOMPARE(drag.data.data(kPortal), QByteArray());
        drag.share.reset();
        QVERIFY(drag.hasExactList());
    }
};

QTEST_MAIN(DragShareTest)

#include "test_dragshare.moc"
