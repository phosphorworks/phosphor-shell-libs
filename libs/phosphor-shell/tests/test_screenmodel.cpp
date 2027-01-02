// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorLayer/defaults/DefaultScreenProvider.h>
#include <PhosphorShell/ScreenModel.h>

#include <QGuiApplication>
#include <QScreen>
#include <QTest>

#include <qpa/qplatformscreen.h>
#include <qpa/qwindowsysteminterface.h>

using PhosphorShell::ScreenModel;

namespace {

/// A second output. Qt owns it, and deletes it with its QScreen when it goes away.
class SecondOutput final : public QPlatformScreen
{
public:
    QRect geometry() const override
    {
        return {800, 0, 640, 480};
    }
    int depth() const override
    {
        return 32;
    }
    QImage::Format format() const override
    {
        return QImage::Format_RGB32;
    }
    QString name() const override
    {
        return QStringLiteral("SECOND");
    }
};

} // namespace

class TestScreenModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The provider tells about the new primary output before it tells that the old one is gone, and Qt deleted the
    /// screen of the old one by then.
    void thePrimaryOutputGoesAway()
    {
        QScreen* const first = QGuiApplication::primaryScreen();
        QVERIFY(first);
        PhosphorLayer::DefaultScreenProvider provider;
        auto* const output = new SecondOutput;
        QWindowSystemInterface::handleScreenAdded(output, /*isPrimary=*/true);
        QCOMPARE(QGuiApplication::primaryScreen()->name(), QStringLiteral("SECOND"));
        // The news about the new output is not for this test.
        QCoreApplication::processEvents();

        ScreenModel model(&provider);
        const auto names = [&model] {
            QStringList all;
            for (int row = 0; row < model.rowCount(); ++row) {
                all.append(model.data(model.index(row), ScreenModel::NameRole).toString());
            }
            return all;
        };
        QCOMPARE(names(), (QStringList{QStringLiteral("SECOND"), first->name()}));
        QList<QStringList> seen;
        connect(&model, &QAbstractItemModel::dataChanged, this, [&] {
            seen.append(names());
        });
        connect(&model, &QAbstractItemModel::modelReset, this, [&] {
            seen.append(names());
        });

        QWindowSystemInterface::handleScreenRemoved(output);
        // A view can read the model before the provider tells anything.
        QCOMPARE(names(), (QStringList{QString(), first->name()}));
        QCOMPARE(model.data(model.index(0), ScreenModel::ScreenRole), QVariant());
        QTRY_VERIFY(!seen.isEmpty());
        QCoreApplication::processEvents();
        for (const QStringList& each : std::as_const(seen)) {
            QCOMPARE(each, QStringList{first->name()});
        }
        QCOMPARE(model.data(model.index(0), ScreenModel::IsPrimaryRole), QVariant(true));
    }
};

QTEST_MAIN(TestScreenModel)
#include "test_screenmodel.moc"
