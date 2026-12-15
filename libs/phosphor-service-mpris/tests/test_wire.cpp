// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Wire test: a real MPRIS service on the bus, read by a real MprisHost.
//
// The suite had only a smoke test, so nothing ever checked that the
// metadata a player publishes actually reaches MprisPlayer. That gap
// showed up the first time a player was put in front of the shell in the
// nested harness: the host logged "Player added" and the bar's media chip
// stayed hidden, because the chip is gated on there being a track title
// and the title was empty.
//
// The fake publishes exactly what the spec says and nothing more, through
// org.freedesktop.DBus.Properties.GetAll, which is how MprisPlayer fetches
// its initial state.

#include <PhosphorServiceMpris/MprisHost.h>
#include <PhosphorServiceMpris/MprisPlayer.h>
#include <PhosphorServiceMpris/MprisPlayerModel.h>

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDeadlineTimer>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

#include <memory>

namespace {
constexpr auto kService = "org.mpris.MediaPlayer2.phosphorwiretest";
constexpr auto kPath = "/org/mpris/MediaPlayer2";
constexpr auto kPlayerIface = "org.mpris.MediaPlayer2.Player";
constexpr auto kRootIface = "org.mpris.MediaPlayer2";

} // namespace

// Serves org.freedesktop.DBus.Properties for the object below. MprisPlayer
// pulls its whole initial state through GetAll, so that is the one method
// this has to answer correctly.
//
// Outside the anonymous namespace on purpose: both of these are members of
// MprisWireTest, which has external linkage, and a member whose type has
// internal linkage is -Wsubobject-linkage.
class PropertiesAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.DBus.Properties")

public:
    explicit PropertiesAdaptor(QObject* parent)
        : QDBusAbstractAdaptor(parent)
    {
    }

public Q_SLOTS:
    QVariantMap GetAll(const QString& iface)
    {
        QVariantMap props;
        if (iface == QLatin1String(kPlayerIface)) {
            QVariantMap metadata;
            metadata.insert(QStringLiteral("mpris:trackid"),
                            QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/mpris/track/1"))));
            metadata.insert(QStringLiteral("mpris:length"), QVariant::fromValue(qlonglong(215000000)));
            metadata.insert(QStringLiteral("xesam:title"), QStringLiteral("Dayvan Cowboy"));
            metadata.insert(QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Boards of Canada")});
            metadata.insert(QStringLiteral("xesam:album"), QStringLiteral("The Campfire Headphase"));

            props.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
            props.insert(QStringLiteral("CanControl"), true);
            props.insert(QStringLiteral("CanPlay"), true);
            props.insert(QStringLiteral("CanPause"), true);
            props.insert(QStringLiteral("CanGoNext"), true);
            props.insert(QStringLiteral("CanGoPrevious"), true);
            props.insert(QStringLiteral("Metadata"), metadata);
            return props;
        }
        if (iface == QLatin1String(kRootIface)) {
            props.insert(QStringLiteral("Identity"), QStringLiteral("Wire Test Player"));
            props.insert(QStringLiteral("CanRaise"), true);
        }
        return props;
    }

    QDBusVariant Get(const QString& iface, const QString& name)
    {
        return QDBusVariant(GetAll(iface).value(name));
    }

    void Set(const QString&, const QString&, const QDBusVariant&)
    {
    }
};

class FakePlayerObject : public QObject
{
    Q_OBJECT
};

class MprisWireTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void hostSeesThePlayer();
    void metadataReachesThePlayer();
    void capabilitiesReachThePlayer();
    void livePropertiesChangedAndSeekedUpdateModelAndPlayer();
    void standalonePlayerReadsBusMetadata();
    void rowsAboutToBeRemovedAndPlayerRemovedPreserveData();
    void siblingModelHostSwitchAndReentrantHostDeleteAreSafe();

private:
    /// Spin the event loop until `predicate` holds or the deadline passes.
    /// Every property here arrives through an async D-Bus reply, so a bare
    /// assertion after construction races the reply.
    template<typename Predicate>
    static bool waitFor(Predicate predicate, int timeoutMs = 5000)
    {
        QDeadlineTimer deadline(timeoutMs);
        while (!predicate() && !deadline.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return predicate();
    }

    std::unique_ptr<FakePlayerObject> m_object;
    std::unique_ptr<PhosphorServiceMpris::MprisHost> m_host;
};

void MprisWireTest::initTestCase()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY2(bus.isConnected(), "no session bus; the test harness should provide a private one");

    m_object = std::make_unique<FakePlayerObject>();
    new PropertiesAdaptor(m_object.get());
    QVERIFY2(bus.registerObject(QLatin1String(kPath), m_object.get()), "could not export the fake player object");
    QVERIFY2(bus.registerService(QLatin1String(kService)), "could not take the fake player's bus name");

    // Constructed AFTER the fake is on the bus, which is the case a user
    // hits most: a player already running when the shell starts.
    m_host = std::make_unique<PhosphorServiceMpris::MprisHost>();
}

void MprisWireTest::hostSeesThePlayer()
{
    QVERIFY2(waitFor([this] {
                 return m_host->playerCount() > 0;
             }),
             "MprisHost never saw the player on the bus");
}

void MprisWireTest::metadataReachesThePlayer()
{
    QVERIFY(waitFor([this] {
        return m_host->playerCount() > 0;
    }));
    PhosphorServiceMpris::MprisPlayer* player = m_host->playerAt(0);
    QVERIFY(player);

    // THE case this file exists for. The host seeing the name is not the
    // same as the track reaching the player, and the bar's media chip is
    // gated on the title, so an empty one hides the chip entirely.
    QVERIFY2(waitFor([player] {
                 return !player->trackTitle().isEmpty();
             }),
             "the player's metadata never arrived: trackTitle is still empty");
    QCOMPARE(player->trackTitle(), QStringLiteral("Dayvan Cowboy"));
    QCOMPARE(player->trackArtist(), QStringLiteral("Boards of Canada"));
    QCOMPARE(player->trackAlbum(), QStringLiteral("The Campfire Headphase"));
}

void MprisWireTest::capabilitiesReachThePlayer()
{
    QVERIFY(waitFor([this] {
        return m_host->playerCount() > 0;
    }));
    PhosphorServiceMpris::MprisPlayer* player = m_host->playerAt(0);
    QVERIFY(player);

    // The media panel's transport buttons are each gated on one of these,
    // so a player whose capabilities never arrive renders every control
    // disabled while it plays.
    QVERIFY2(waitFor([player] {
                 return player->canControl();
             }),
             "canControl never arrived");
    QVERIFY(player->isPlaying());
    QVERIFY(player->canGoNext());
    QVERIFY(player->canGoPrevious());
}

void MprisWireTest::livePropertiesChangedAndSeekedUpdateModelAndPlayer()
{
    QVERIFY(waitFor([this] {
        if (m_host->playerCount() == 0)
            return false;
        const auto* cold = m_host->store().cold(m_host->store().handleAtRow(0));
        return cold && !cold->busOwner.isEmpty() && !cold->trackTitle.isEmpty();
    }));

    PhosphorServiceMpris::MprisPlayerModel model;
    QAbstractItemModelTester tester(&model);
    model.setHost(m_host.get());
    QCOMPARE(model.rowCount(), 1);
    const QString initialTitle =
        model.data(model.index(0), PhosphorServiceMpris::MprisPlayerModel::TrackTitleRole).toString();
    QVERIFY(!initialTitle.isEmpty());

    PhosphorServiceMpris::MprisPlayer* player = m_host->playerAt(0);
    QVERIFY(player);
    QSignalSpy metaSpy(player, &PhosphorServiceMpris::MprisPlayer::metadataChanged);
    QSignalSpy posSpy(player, &PhosphorServiceMpris::MprisPlayer::positionChanged);
    QSignalSpy dataSpy(&model, &QAbstractListModel::dataChanged);

    // Emit live org.freedesktop.DBus.Properties.PropertiesChanged on the private bus.
    QVariantMap nextMeta;
    nextMeta.insert(QStringLiteral("mpris:trackid"),
                    QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/mpris/track/2"))));
    nextMeta.insert(QStringLiteral("xesam:title"), QStringLiteral("Roygbiv"));
    nextMeta.insert(QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Boards of Canada")});

    QVariantMap changed;
    changed.insert(QStringLiteral("Metadata"), nextMeta);
    QDBusMessage propSig = QDBusMessage::createSignal(
        QLatin1String(kPath), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    propSig << QLatin1String(kPlayerIface) << changed << QStringList{};
    QVERIFY(QDBusConnection::sessionBus().send(propSig));

    QVERIFY2(waitFor([player] {
                 return player->trackTitle() == QStringLiteral("Roygbiv");
             }),
             "live PropertiesChanged did not reach MprisPlayer");
    QVERIFY(metaSpy.count() >= 1);
    QVERIFY(dataSpy.count() >= 1);
    QCOMPARE(model.data(model.index(0), PhosphorServiceMpris::MprisPlayerModel::TrackTitleRole).toString(),
             QStringLiteral("Roygbiv"));

    // Emit live org.mpris.MediaPlayer2.Player.Seeked on the private bus.
    QDBusMessage seekSig =
        QDBusMessage::createSignal(QLatin1String(kPath), QLatin1String(kPlayerIface), QStringLiteral("Seeked"));
    seekSig << qlonglong(12500000);
    QVERIFY(QDBusConnection::sessionBus().send(seekSig));

    QVERIFY2(waitFor([&posSpy] {
                 return posSpy.count() >= 1;
             }),
             "live Seeked signal did not reach MprisPlayer");
    QCOMPARE(player->position(), 12.5);
}

void MprisWireTest::standalonePlayerReadsBusMetadata()
{
    PhosphorServiceMpris::MprisPlayer standalone{QString::fromLatin1(kService)};
    QVERIFY2(waitFor([&standalone] {
                 return !standalone.identity().isEmpty() && standalone.trackTitle() == QStringLiteral("Dayvan Cowboy");
             }),
             "standalone MprisPlayer did not receive initial GetAll root and player metadata");
    QCOMPARE(standalone.identity(), QStringLiteral("Wire Test Player"));
    QVERIFY(standalone.isPlaying());
}

void MprisWireTest::rowsAboutToBeRemovedAndPlayerRemovedPreserveData()
{
    // Register a dedicated second bus name so this slot is independent of kService.
    const QString tempService = QStringLiteral("org.mpris.MediaPlayer2.phosphorwiretest.remove");
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY(bus.registerService(tempService));

    PhosphorServiceMpris::MprisHost localHost;
    PhosphorServiceMpris::MprisPlayerModel model;
    QAbstractItemModelTester tester(&model);
    model.setHost(&localHost);

    QVERIFY2(waitFor([&localHost, &tempService] {
                 const auto h = localHost.store().findByService(tempService);
                 const auto* c = localHost.store().cold(h);
                 return c && c->identity == QStringLiteral("Wire Test Player")
                     && c->trackTitle == QStringLiteral("Dayvan Cowboy");
             }),
             "localHost never populated metadata for dedicated service");

    // Verify rowsAboutToBeRemoved serves custom roles and PlayerRole lazily even before playerAt() is called.
    QString aboutToRemoveIdentity;
    QString aboutToRemoveTitle;
    int aboutToRemoveState = -1;
    QString aboutToRemovePlayerService;
    QObject localContext;
    connect(&model, &QAbstractListModel::rowsAboutToBeRemoved, &localContext, [&](const QModelIndex&, int first, int) {
        const QModelIndex idx = model.index(first);
        aboutToRemoveIdentity = model.data(idx, PhosphorServiceMpris::MprisPlayerModel::IdentityRole).toString();
        aboutToRemoveTitle = model.data(idx, PhosphorServiceMpris::MprisPlayerModel::TrackTitleRole).toString();
        aboutToRemoveState = model.data(idx, PhosphorServiceMpris::MprisPlayerModel::PlaybackStateRole).toInt();
        auto* obj = model.data(idx, PhosphorServiceMpris::MprisPlayerModel::PlayerRole).value<QObject*>();
        if (auto* p = qobject_cast<PhosphorServiceMpris::MprisPlayer*>(obj))
            aboutToRemovePlayerService = p->serviceName();
    });

    bool sawNonNullRemoved = false;
    QString removedIdentity;
    QString removedTitle;
    int hostCountDuringSignal = -1;
    connect(&localHost, &PhosphorServiceMpris::MprisHost::playerRemoved, &localContext,
            [&](PhosphorServiceMpris::MprisPlayer* removed) {
                if (removed && removed->serviceName() == tempService) {
                    sawNonNullRemoved = true;
                    removedIdentity = removed->identity();
                    removedTitle = removed->trackTitle();
                    hostCountDuringSignal = localHost.playerCount();
                }
            });

    QVERIFY(bus.unregisterService(tempService));
    QVERIFY2(waitFor([&localHost, &tempService] {
                 return !localHost.store().findByService(tempService).isValid();
             }),
             "localHost did not observe dedicated service removal");

    QCOMPARE(aboutToRemoveIdentity, QStringLiteral("Wire Test Player"));
    QCOMPARE(aboutToRemoveTitle, QStringLiteral("Dayvan Cowboy"));
    QCOMPARE(aboutToRemoveState, static_cast<int>(PhosphorServiceMpris::MprisPlayer::Playing));
    QCOMPARE(aboutToRemovePlayerService, tempService);
    QVERIFY(sawNonNullRemoved);
    QCOMPARE(removedIdentity, QStringLiteral("Wire Test Player"));
    QCOMPARE(removedTitle, QStringLiteral("Dayvan Cowboy"));
    QCOMPARE(hostCountDuringSignal, localHost.playerCount());
}

void MprisWireTest::siblingModelHostSwitchAndReentrantHostDeleteAreSafe()
{
    // Verify switching a sibling model to another host during rowsInserted does not corrupt it.
    auto host1 = std::make_unique<PhosphorServiceMpris::MprisHost>();
    auto host2 = std::make_unique<PhosphorServiceMpris::MprisHost>();
    PhosphorServiceMpris::MprisPlayerModel model1;
    PhosphorServiceMpris::MprisPlayerModel model2;
    model1.setHost(host1.get());
    model2.setHost(host1.get());

    const int host2Initial = host2->playerCount();
    QObject ctx;
    connect(&model1, &QAbstractListModel::rowsInserted, &ctx, [&]() {
        model2.setHost(host2.get());
    });

    const QString svc = QStringLiteral("org.mpris.MediaPlayer2.siblingtest");
    QVERIFY(QMetaObject::invokeMethod(host1.get(), "_q_nameOwnerChanged", Qt::DirectConnection, Q_ARG(QString, svc),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral(":1.999"))));
    QCOMPARE(model2.host(), host2.get());
    QCOMPARE(model2.rowCount(), host2Initial);

    // Deleting host1 must not clear model2 (which is now attached to host2).
    host1.reset();
    QCOMPARE(model2.host(), host2.get());
    QCOMPARE(model1.host(), nullptr);

    // Verify re-entrant deletion of MprisHost and MprisPlayerModel inside rowsRemoved / playerRemoved is ASan-clean.
    auto doomedHost = std::make_unique<PhosphorServiceMpris::MprisHost>();
    auto doomedModel = std::make_unique<PhosphorServiceMpris::MprisPlayerModel>();
    doomedModel->setHost(doomedHost.get());
    QVERIFY(QMetaObject::invokeMethod(doomedHost.get(), "_q_nameOwnerChanged", Qt::DirectConnection,
                                      Q_ARG(QString, svc), Q_ARG(QString, QString()),
                                      Q_ARG(QString, QStringLiteral(":1.998"))));

    QObject deleteCtx;
    connect(doomedModel.get(), &QAbstractListModel::rowsRemoved, &deleteCtx, [&]() {
        doomedModel.reset();
        doomedHost.reset();
    });

    QVERIFY(QMetaObject::invokeMethod(doomedHost.get(), "_q_nameOwnerChanged", Qt::DirectConnection,
                                      Q_ARG(QString, svc), Q_ARG(QString, QStringLiteral(":1.998")),
                                      Q_ARG(QString, QString())));
    QCOMPARE(doomedHost.get(), nullptr);
    QCOMPARE(doomedModel.get(), nullptr);
}

QTEST_MAIN(MprisWireTest)

#include "test_wire.moc"
