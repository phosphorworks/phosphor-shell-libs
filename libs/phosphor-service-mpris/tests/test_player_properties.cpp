// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The properties that a player can leave out, and a volume that it refuses.

#include "BusPlayer.h"

#include <PhosphorServiceMpris/MprisHost.h>
#include <PhosphorServiceMpris/MprisPlayer.h>

#include <QDBusObjectPath>
#include <QSignalSpy>
#include <QTest>

using PhosphorServiceMpris::MprisHost;
using PhosphorServiceMpris::MprisPlayer;

class PlayerPropertiesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void optionalProperties_data();
    void optionalProperties();
    void aTrackIdArrives();
    void aRefusedVolume_data();
    void aRefusedVolume();

private:
    static QVariantMap track(const QString& id)
    {
        return {{QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(id))}};
    }
    /// The only player of @p host, when the host has its properties.
    static MprisPlayer* only(const MprisHost& host)
    {
        const bool there = QTest::qWaitFor([&host] {
            return host.players().size() == 1 && host.players().constFirst()->playbackState() == MprisPlayer::Playing;
        });
        return there ? host.players().constFirst() : nullptr;
    }
};

void PlayerPropertiesTest::optionalProperties_data()
{
    QTest::addColumn<QVariantMap>("properties");
    QTest::addColumn<bool>("volume");
    QTest::addColumn<bool>("shuffle");
    QTest::addColumn<bool>("loop");
    QTest::addColumn<bool>("position");

    const QString canSeek = QStringLiteral("CanSeek");
    const QString metadata = QStringLiteral("Metadata");
    const QVariantMap song = track(QStringLiteral("/song/1"));
    QTest::newRow("none") << QVariantMap{} << false << false << false << false;
    // The values that a player without the property has too.
    QTest::newRow("all, at their first values") << QVariantMap{{QStringLiteral("Volume"), 0.0},
                                                               {QStringLiteral("Shuffle"), false},
                                                               {QStringLiteral("LoopStatus"), QStringLiteral("None")},
                                                               {canSeek, true},
                                                               {metadata, song}}
                                                << true << true << true << true;
    QTest::newRow("only a volume") << QVariantMap{{QStringLiteral("Volume"), 1.0}} << true << false << false << false;
    QTest::newRow("a seek without a track") << QVariantMap{{canSeek, true}} << false << false << false << false;
    QTest::newRow("a track without a seek") << QVariantMap{{metadata, song}} << false << false << false << false;
    QTest::newRow("an ID that is no path")
        << QVariantMap{{canSeek, true},
                       {metadata, QVariantMap{{QStringLiteral("mpris:trackid"), QStringLiteral("sample:track:1")}}}}
        << false << false << false << false;
    QTest::newRow("the ID for no track")
        << QVariantMap{{canSeek, true}, {metadata, track(QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack"))}}
        << false << false << false << false;
}

void PlayerPropertiesTest::optionalProperties()
{
    QFETCH(QVariantMap, properties);
    const BusPlayer bus(QStringLiteral("one"), true, properties);
    QVERIFY(bus.isRegistered());
    const MprisHost host;
    const MprisPlayer* player = only(host);
    QVERIFY(player);
    QTEST(player->hasVolume(), "volume");
    QTEST(player->hasShuffle(), "shuffle");
    QTEST(player->hasLoopState(), "loop");
    QTEST(player->canSetPosition(), "position");
}

void PlayerPropertiesTest::aTrackIdArrives()
{
    BusPlayer bus(QStringLiteral("one"), true, {{QStringLiteral("CanSeek"), true}});
    const MprisHost host;
    const MprisPlayer* player = only(host);
    QVERIFY(player);
    QVERIFY(!player->canSetPosition());
    bus.setMore({{QStringLiteral("CanSeek"), true},
                 {QStringLiteral("Volume"), 0.0},
                 {QStringLiteral("Metadata"), track(QStringLiteral("/song/1"))}});
    QTRY_VERIFY(player->canSetPosition());
    QVERIFY(player->hasVolume());
    QVERIFY(!player->hasShuffle());
    // The next track has no ID. The one of the last track must not count.
    bus.setMore({{QStringLiteral("CanSeek"), true},
                 {QStringLiteral("Metadata"), QVariantMap{{QStringLiteral("xesam:title"), QStringLiteral("Next")}}}});
    QTRY_COMPARE(player->trackTitle(), QStringLiteral("Next"));
    QVERIFY(!player->canSetPosition());
}

void PlayerPropertiesTest::aRefusedVolume_data()
{
    QTest::addColumn<bool>("withHost");
    QTest::addColumn<QVariantMap>("properties");
    QTest::addColumn<double>("volume");
    const QVariantMap quarter{{QStringLiteral("Volume"), 0.25}};
    QTest::newRow("a player of a host") << true << quarter << 0.25;
    QTest::newRow("a player alone") << false << quarter << 0.25;
    QTest::newRow("a player without a volume") << true << QVariantMap{} << 0.0;
}

void PlayerPropertiesTest::aRefusedVolume()
{
    QFETCH(bool, withHost);
    QFETCH(QVariantMap, properties);
    QFETCH(double, volume);
    // The library reads a player without a cover again, which would hide a volume
    // that stays wrong.
    QVariantMap metadata = track(QStringLiteral("/song/1"));
    metadata.insert(QStringLiteral("mpris:artUrl"), QStringLiteral("file:///sample/cover.png"));
    properties.insert(QStringLiteral("Metadata"), metadata);
    const BusPlayer bus(QStringLiteral("one"), true, properties);
    QVERIFY(bus.isRegistered());
    const MprisHost host;
    MprisPlayer alone(QStringLiteral("org.mpris.MediaPlayer2.one"));
    MprisPlayer* player = withHost ? only(host) : &alone;
    QVERIFY(player);
    QTRY_VERIFY(!player->trackArtUrl().isEmpty());
    QCOMPARE(player->volume(), volume);

    QSignalSpy changed(player, &MprisPlayer::volumeChanged);
    player->setVolume(0.75);
    QCOMPARE(player->volume(), 0.75);
    QTRY_COMPARE(player->volume(), volume);
    QCOMPARE(changed.count(), 2);
    QCOMPARE(bus.writes(), 1);
}

QTEST_GUILESS_MAIN(PlayerPropertiesTest)
#include "test_player_properties.moc"
