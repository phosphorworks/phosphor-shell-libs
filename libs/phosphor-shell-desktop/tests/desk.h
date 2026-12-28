// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellDesktop/DesktopPlaces.h>

#include "filesmodel.h"

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QTest>

#include <chrono>
#include <map>
#include <memory>
#include <vector>

using namespace PhosphorShellDesktop;
using namespace std::chrono_literals;

struct Spot
{
    QString monitor;
    double column = 0;
    double row = 0;

    bool operator==(const Spot&) const = default;
};
using Picture = std::map<QByteArray, Spot>;

inline const DesktopMonitor kLaptop{QStringLiteral("Laptop"), QStringLiteral("eDP-1"), 5, 4, true};
inline const DesktopMonitor kScreen{QStringLiteral("Screen"), QStringLiteral("DP-1"), 8, 5, false};
inline const QString kLaptopName = kLaptop.name;
inline const QString kScreenName = kScreen.name;

inline DesktopMonitor resized(DesktopMonitor monitor, int columns, int rows)
{
    monitor.columns = columns;
    monitor.rows = rows;
    return monitor;
}

/// The object with a view of each monitor, as a shell has it.
class Desk
{
public:
    explicit Desk(FilesModel* files, const QList<DesktopMonitor>& monitors, const QString& stateFile = {})
        : places(std::make_unique<DesktopPlaces>())
    {
        for (const QString& name : {kLaptopName, kScreenName, QStringLiteral("DP-2"), QStringLiteral("DP-3")}) {
            MonitorIconsModel* const model = places->iconsOn(name);
            new QAbstractItemModelTester(model, QAbstractItemModelTester::FailureReportingMode::Fatal, model);
            QObject::connect(model, &QAbstractItemModel::modelReset, model, [this] {
                ++resets;
            });
            models.push_back(model);
        }
        places->setStateFile(stateFile);
        places->setSource(files);
        places->setMonitors(monitors);
        settle();
        resets = 0;
    }

    static void settle()
    {
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
    }

    void setMonitors(const QList<DesktopMonitor>& monitors) const
    {
        places->setMonitors(monitors);
        settle();
    }

    [[nodiscard]] Picture picture() const
    {
        Picture picture;
        for (const MonitorIconsModel* const model : models) {
            for (int row = 0; row < model->rowCount(); ++row) {
                const QModelIndex index = model->index(row);
                const QByteArray name = index.data(MonitorIconsModel::PlaceNameRole).toByteArray();
                if (picture.contains(name)) {
                    qFatal("an icon is there twice");
                }
                picture[name] = {model->monitor(), index.data(MonitorIconsModel::ColumnRole).toDouble(),
                                 index.data(MonitorIconsModel::RowRole).toDouble()};
            }
        }
        return picture;
    }

    [[nodiscard]] Spot at(const QByteArray& name) const
    {
        const Picture now = picture();
        const auto spot = now.find(name);
        return spot == now.end() ? Spot() : spot->second;
    }

    bool move(const QByteArrayList& names, const QString& monitor, double column, double row) const
    {
        return places->move(QVariantList(names.begin(), names.end()), monitor, column, row);
    }

    /// Saves, and waits until the file is there.
    bool save() const
    {
        places->save();
        return places->waitForSaved(10s);
    }

    std::vector<MonitorIconsModel*> models;
    std::unique_ptr<DesktopPlaces> places;
    int resets = 0;
};

namespace QTest {
template<>
inline char* toString(const Spot& spot)
{
    return qstrdup(qPrintable(QStringLiteral("%1 %2,%3").arg(spot.monitor).arg(spot.column).arg(spot.row)));
}
} // namespace QTest
