// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Smoke test for phosphor-service-clipboard. Pins the deterministic plumbing
// contract: QML-registration idempotency and inert construction. With no live
// compositor (offscreen QPA) the data-control protocol is unavailable, so the
// service constructs, reports unsupported, and never crashes. The live clipboard
// watch / read / write needs a real compositor and is exercised via the CLI
// demo; the history model and persistence logic are unit-tested separately.

#include <PhosphorServiceClipboard/ClipboardService.h>
#include <PhosphorServiceClipboard/QmlRegistration.h>

#include <PhosphorPaths/SuiteDirectories.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTest>

using namespace PhosphorServiceClipboard;

class ClipboardSmokeTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void registerQmlTypesIsIdempotent();
    void constructsInert();
    void supportedIsQueryableWithoutCompositor();
    void aRemovalTellsAFailure();
};

void ClipboardSmokeTest::registerQmlTypesIsIdempotent()
{
    // The std::call_once guard must make a second call a no-op (no crash, no
    // duplicate-registration fault). A hot-reloading shell relies on this.
    registerQmlTypes();
    registerQmlTypes();
}

void ClipboardSmokeTest::constructsInert()
{
    // Constructing without a live compositor must not crash; the service simply
    // has nothing to watch.
    ClipboardService service;
    Q_UNUSED(service);
}

void ClipboardSmokeTest::supportedIsQueryableWithoutCompositor()
{
    // Under the offscreen platform there is no Wayland session, so the
    // data-control protocol is unavailable and the query reports false.
    ClipboardService service;
    QVERIFY(!service.isSupported());
    QVERIFY(!service.copyText(QString()));
    QVERIFY(!service.copyText(QStringLiteral("🔥")));
}

// The history on the disk is the one of the sandbox of the test.
void ClipboardSmokeTest::aRemovalTellsAFailure()
{
    QVERIFY(!qEnvironmentVariable("XDG_DATA_HOME").isEmpty());
    const QDir store(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QLatin1Char('/')
                     + PhosphorPaths::commonDataSubdir(QStringLiteral("clipboard")));
    const QByteArray text("copied text");
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex());
    const auto write = [&store](const QString& name, const QByteArray& bytes) {
        QFile file(store.filePath(name));
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    const QString index = QStringLiteral("index.json");
    const QString blob = QStringLiteral("blobs/") + hash;
    const auto writeHistory = [&] {
        const QJsonObject entry{{QStringLiteral("mime"), QStringLiteral("text/plain")},
                                {QStringLiteral("preview"), QString::fromLatin1(text)},
                                {QStringLiteral("blob"), hash}};
        return store.mkpath(QStringLiteral("blobs")) && write(blob, text)
            && write(index, QJsonDocument(QJsonArray{entry}).toJson());
    };
    QVERIFY(writeHistory());
    ClipboardService service;
    QCOMPARE(service.count(), 1);

    // A directory in the place of the file refuses the write.
    QVERIFY(QFile::remove(store.filePath(index)));
    QVERIFY(store.mkpath(index));
    QVERIFY(!service.clear());
    QVERIFY(!service.remove(0));
    QCOMPARE(service.count(), 1);
    QVERIFY(store.rmdir(index));
    QVERIFY(service.remove(0));
    QCOMPARE(service.count(), 0);
    QVERIFY(!store.exists(blob));

    QVERIFY(writeHistory());
    ClipboardService next;
    QCOMPARE(next.count(), 1);
    QVERIFY(next.clear());
    QCOMPARE(next.count(), 0);
    QVERIFY(!store.exists(blob));
}

QTEST_GUILESS_MAIN(ClipboardSmokeTest)
#include "test_smoke.moc"
