// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// MprisHost::currentPlayer with players on a bus: which one it is at the start,
// after a selection, after a change of the playback, and after one goes away.

#include <PhosphorServiceMpris/MprisHost.h>
#include <PhosphorServiceMpris/MprisPlayer.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

#include <memory>

using PhosphorServiceMpris::MprisHost;
using PhosphorServiceMpris::MprisPlayer;

/// A player with a bus connection of its own, as each app has.
class BusPlayer final : public QDBusVirtualObject
{
public:
    explicit BusPlayer(const QString& id, bool playing = false)
        : m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, id))
        , m_id(id)
        , m_status(statusOf(playing))
    {
        m_registered = m_bus.registerVirtualObject(QStringLiteral("/org/mpris/MediaPlayer2"), this)
            && m_bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.") + id);
    }
    ~BusPlayer() override
    {
        m_bus.unregisterService(QStringLiteral("org.mpris.MediaPlayer2.") + m_id);
        m_bus.unregisterObject(QStringLiteral("/org/mpris/MediaPlayer2"));
        QDBusConnection::disconnectFromBus(m_id);
    }
    [[nodiscard]] bool isRegistered() const
    {
        return m_registered;
    }
    void setPlaying(bool playing)
    {
        m_status = statusOf(playing);
        QDBusMessage signal = QDBusMessage::createSignal(QStringLiteral("/org/mpris/MediaPlayer2"),
                                                         QStringLiteral("org.freedesktop.DBus.Properties"),
                                                         QStringLiteral("PropertiesChanged"));
        signal << QStringLiteral("org.mpris.MediaPlayer2.Player") << properties() << QStringList();
        m_bus.send(signal);
    }
    [[nodiscard]] QString introspect(const QString&) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        if (message.member() != QLatin1String("GetAll"))
            return false;
        const bool root = message.arguments().value(0) == QLatin1String("org.mpris.MediaPlayer2");
        return connection.send(
            message.createReply(root ? QVariantMap{{QStringLiteral("Identity"), m_id}} : properties()));
    }

private:
    static QString statusOf(bool playing)
    {
        return playing ? QStringLiteral("Playing") : QStringLiteral("Paused");
    }
    [[nodiscard]] QVariantMap properties() const
    {
        return {{QStringLiteral("PlaybackStatus"), m_status}};
    }

    QDBusConnection m_bus;
    QString m_id;
    QString m_status;
    bool m_registered = false;
};

class CurrentPlayerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void cleanup();
    void noPlayer();
    void thePlayerThatPlays();
    void aSelectionStays();
    void aPauseKeepsThePlayer();
    void aStartTakesOver();
    void theCurrentPlayerGoesAway();
    void anotherPlayerGoesAway();
    void aNewConnectionKeepsTheSelection();
    void theHostGoesAwayInTheSignal();

private:
    [[nodiscard]] QString current() const
    {
        return m_host->currentPlayer() ? m_host->currentPlayer()->identity() : QString();
    }
    [[nodiscard]] MprisPlayer* find(const QString& id) const
    {
        const auto players = m_host->players();
        for (MprisPlayer* player : players) {
            if (player->identity() == id)
                return player;
        }
        return nullptr;
    }
    /// Waits until the host has the player and the state of its playback.
    [[nodiscard]] bool has(const QString& id, bool playing) const
    {
        return QTest::qWaitFor([&] {
            const MprisPlayer* player = find(id);
            return player && player->playbackState() == (playing ? MprisPlayer::Playing : MprisPlayer::Paused);
        });
    }

    const QString m_one = QStringLiteral("one");
    const QString m_two = QStringLiteral("two");
    std::unique_ptr<MprisHost> m_host;
};

void CurrentPlayerTest::init()
{
    m_host = std::make_unique<MprisHost>();
}

void CurrentPlayerTest::cleanup()
{
    m_host.reset();
}

void CurrentPlayerTest::noPlayer()
{
    QCOMPARE(m_host->currentPlayer(), nullptr);
    QSignalSpy changed(m_host.get(), &MprisHost::currentPlayerChanged);
    {
        BusPlayer one(m_one);
        QVERIFY(one.isRegistered());
        QVERIFY(has(m_one, false));
        QCOMPARE(current(), m_one);
        QCOMPARE(changed.count(), 1);
    }
    QTRY_COMPARE(m_host->currentPlayer(), nullptr);
    QCOMPARE(changed.count(), 2);
}

void CurrentPlayerTest::thePlayerThatPlays()
{
    BusPlayer one(m_one);
    QVERIFY(has(m_one, false));
    BusPlayer two(m_two, true);
    QVERIFY(has(m_two, true));
    QCOMPARE(current(), m_two);
}

void CurrentPlayerTest::aSelectionStays()
{
    BusPlayer one(m_one);
    BusPlayer two(m_two, true);
    QVERIFY(has(m_one, false));
    QVERIFY(has(m_two, true));
    QSignalSpy changed(m_host.get(), &MprisHost::currentPlayerChanged);
    m_host->setCurrentPlayer(find(m_one));
    QCOMPARE(current(), m_one);
    QCOMPARE(changed.count(), 1);
    // The same one, none, and a player of another host change nothing.
    m_host->setCurrentPlayer(find(m_one));
    m_host->setCurrentPlayer(nullptr);
    MprisPlayer stranger{QStringLiteral("org.mpris.MediaPlayer2.two")};
    m_host->setCurrentPlayer(&stranger);
    QCOMPARE(current(), m_one);
    QCOMPARE(changed.count(), 1);
}

void CurrentPlayerTest::aPauseKeepsThePlayer()
{
    BusPlayer one(m_one, true);
    BusPlayer two(m_two, true);
    QVERIFY(has(m_one, true));
    QVERIFY(has(m_two, true));
    m_host->setCurrentPlayer(find(m_two));
    QSignalSpy changed(m_host.get(), &MprisHost::currentPlayerChanged);
    two.setPlaying(false);
    QVERIFY(has(m_two, false));
    QCOMPARE(current(), m_two);
    QCOMPARE(changed.count(), 0);
}

void CurrentPlayerTest::aStartTakesOver()
{
    BusPlayer one(m_one);
    BusPlayer two(m_two);
    QVERIFY(has(m_one, false));
    QVERIFY(has(m_two, false));
    m_host->setCurrentPlayer(find(m_one));
    // An observer of the playback already sees the new current player.
    QString seen;
    QObject context;
    connect(find(m_two), &MprisPlayer::playbackStateChanged, &context, [this, &seen] {
        seen = current();
    });
    QSignalSpy changed(m_host.get(), &MprisHost::currentPlayerChanged);
    two.setPlaying(true);
    QVERIFY(has(m_two, true));
    QCOMPARE(current(), m_two);
    QCOMPARE(seen, m_two);
    // The current player plays, so another start does not take over.
    one.setPlaying(true);
    QVERIFY(has(m_one, true));
    QCOMPARE(current(), m_two);
    QCOMPARE(changed.count(), 1);
}

void CurrentPlayerTest::theCurrentPlayerGoesAway()
{
    BusPlayer one(m_one);
    QVERIFY(has(m_one, false));
    BusPlayer two(m_two, true);
    QVERIFY(has(m_two, true));
    auto three = std::make_unique<BusPlayer>(QStringLiteral("three"));
    QVERIFY(has(QStringLiteral("three"), false));
    m_host->setCurrentPlayer(find(QStringLiteral("three")));
    QCOMPARE(current(), QStringLiteral("three"));
    // A binding reads the new player from the signal.
    QString told;
    QObject context;
    connect(m_host.get(), &MprisHost::currentPlayerChanged, &context, [this, &told] {
        told = current();
    });
    three.reset();
    QTRY_COMPARE(told, m_two);
    QCOMPARE(current(), m_two);
}

void CurrentPlayerTest::anotherPlayerGoesAway()
{
    BusPlayer one(m_one);
    QVERIFY(has(m_one, false));
    auto two = std::make_unique<BusPlayer>(m_two);
    QVERIFY(has(m_two, false));
    auto three = std::make_unique<BusPlayer>(QStringLiteral("three"));
    QVERIFY(has(QStringLiteral("three"), false));
    m_host->setCurrentPlayer(find(QStringLiteral("three")));
    QSignalSpy changed(m_host.get(), &MprisHost::currentPlayerChanged);
    two.reset();
    QTRY_COMPARE(m_host->playerCount(), 2);
    QCOMPARE(current(), QStringLiteral("three"));
    QCOMPARE(changed.count(), 0);
    // None of the others plays, so it is the first one.
    three.reset();
    QTRY_COMPARE(current(), m_one);
    QCOMPARE(changed.count(), 1);
}

// Another connection takes the name of the player.
void CurrentPlayerTest::aNewConnectionKeepsTheSelection()
{
    BusPlayer one(m_one, true);
    BusPlayer two(m_two);
    QVERIFY(has(m_one, true));
    QVERIFY(has(m_two, false));
    const QString service = find(m_two)->serviceName();
    const auto takeOver = [&] {
        return QMetaObject::invokeMethod(m_host.get(), "_q_nameOwnerChanged", Qt::DirectConnection,
                                         Q_ARG(QString, service), Q_ARG(QString, QStringLiteral(":1.901")),
                                         Q_ARG(QString, QStringLiteral(":1.902")));
    };
    QVERIFY(takeOver());
    QCOMPARE(current(), m_one);
    QVERIFY(has(m_two, false));
    m_host->setCurrentPlayer(find(m_two));
    QVERIFY(takeOver());
    QVERIFY(m_host->currentPlayer());
    QCOMPARE(m_host->currentPlayer()->serviceName(), service);
}

void CurrentPlayerTest::theHostGoesAwayInTheSignal()
{
    const auto owner = [](MprisHost* host, const QString& before, const QString& after) {
        return QMetaObject::invokeMethod(host, "_q_nameOwnerChanged", Qt::DirectConnection,
                                         Q_ARG(QString, QStringLiteral("org.mpris.MediaPlayer2.gone")),
                                         Q_ARG(QString, before), Q_ARG(QString, after));
    };
    const QString connection = QStringLiteral(":1.903");
    for (const bool removes : {false, true}) {
        auto host = std::make_unique<MprisHost>();
        if (removes)
            QVERIFY(owner(host.get(), QString(), connection));
        QObject context;
        connect(host.get(), &MprisHost::currentPlayerChanged, &context, [&host] {
            host.reset();
        });
        QVERIFY(removes ? owner(host.get(), connection, QString()) : owner(host.get(), QString(), connection));
        QCOMPARE(host.get(), nullptr);
    }
}

QTEST_MAIN(CurrentPlayerTest)

#include "test_current_player.moc"
