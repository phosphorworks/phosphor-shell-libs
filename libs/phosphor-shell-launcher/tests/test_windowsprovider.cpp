// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// WindowsProvider over a fake toplevel model.
//
// Like the clipboard provider, this one reaches its source by name: a model
// whose rows carry a "toplevel" role, each of which is an object with
// `title` and `appId` properties, `titleChanged` / `appIdChanged`
// notifications, and an `activate()` method. This library does not link the
// Wayland toplevel type, so that duck-typed contract is the real interface
// and had no test at all.

#include <PhosphorRegistry/ILauncherProvider.h>
#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/WindowsProvider.h>

#include <QAbstractListModel>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <memory>

using PhosphorShellLauncher::AppsProvider;
using PhosphorShellLauncher::WindowsProvider;
using Activation = PhosphorRegistry::ILauncherProvider::Activation;

namespace {

class FakeToplevel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString appId READ appId NOTIFY appIdChanged)
    Q_PROPERTY(QString iconName READ iconName NOTIFY iconNameChanged)

public:
    FakeToplevel(QString title, QString appId, QObject* parent = nullptr)
        : QObject(parent)
        , m_title(std::move(title))
        , m_appId(std::move(appId))
    {
    }

    QString title() const
    {
        return m_title;
    }
    QString appId() const
    {
        return m_appId;
    }
    QString iconName() const
    {
        return m_iconName;
    }

    void retitle(const QString& t)
    {
        m_title = t;
        Q_EMIT titleChanged();
    }

    void setIconName(const QString& icon)
    {
        m_iconName = icon;
        Q_EMIT iconNameChanged();
    }

    Q_INVOKABLE void activate()
    {
        activations++;
    }

    int activations = 0;

Q_SIGNALS:
    void titleChanged();
    void appIdChanged();
    void iconNameChanged();

private:
    QString m_title;
    QString m_appId;
    QString m_iconName;
};

class FakeToplevelModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        ToplevelRole = Qt::UserRole + 1
    };

    explicit FakeToplevelModel(QObject* parent = nullptr)
        : QAbstractListModel(parent)
    {
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || role != ToplevelRole || index.row() >= m_rows.size()) {
            return {};
        }
        return QVariant::fromValue(static_cast<QObject*>(m_rows.at(index.row())));
    }

    QHash<int, QByteArray> roleNames() const override
    {
        return {{ToplevelRole, "toplevel"}};
    }

    FakeToplevel* append(const QString& title, const QString& appId)
    {
        auto* t = new FakeToplevel(title, appId, this);
        beginInsertRows(QModelIndex(), static_cast<int>(m_rows.size()), static_cast<int>(m_rows.size()));
        m_rows.append(t);
        endInsertRows();
        return t;
    }

private:
    QList<FakeToplevel*> m_rows;
};

QStringList titles(const WindowsProvider& p)
{
    QStringList out;
    for (const auto& r : p.results()) {
        out.append(r.title);
    }
    return out;
}

} // namespace

class TestWindowsProvider : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void nativeWindowsKeepStableIdsAndRejectClosedWindows();
    void aNullModelIsInertRatherThanFatal();
    void aModelWithoutTheRoleIsRefused();
    void anEmptyQueryListsEveryWindow();
    void aQueryMatchesTitleAndAppId();
    void aWindowThatRenamesItselfUpdatesItsRow();
    void anAppIdShapedLikeAPathIsNotUsedAsAnIconName();
    void desktopEntrySuppliesWindowIconWhenAppIdDiffers();
    void activationSwitchesToTheWindowTheIdNames();
    void toplevelIconNameChangesUpdateResultsAndRejectUnsafeValues();
};

void TestWindowsProvider::aNullModelIsInertRatherThanFatal()
{
    WindowsProvider provider(nullptr);
    provider.setQuery(QString());
    QVERIFY(provider.results().isEmpty());
    QVERIFY(!provider.activate(QStringLiteral("1"), Activation::Primary));
}

void TestWindowsProvider::aModelWithoutTheRoleIsRefused()
{
    // A plain string list model: no "toplevel" role, so there is nothing the
    // provider can read. It goes inert rather than reading row 0 blindly.
    QStringListModel wrong({QStringLiteral("a")});
    WindowsProvider provider(&wrong);
    provider.setQuery(QString());
    QVERIFY(provider.results().isEmpty());
}

void TestWindowsProvider::anEmptyQueryListsEveryWindow()
{
    FakeToplevelModel model;
    model.append(QStringLiteral("Inbox"), QStringLiteral("org.kde.kmail"));
    model.append(QStringLiteral("draft.md"), QStringLiteral("org.kde.kate"));

    WindowsProvider provider(&model);
    QVERIFY(provider.listsOnEmptyQuery());
    provider.setQuery(QString());
    QCOMPARE(titles(provider), (QStringList{QStringLiteral("Inbox"), QStringLiteral("draft.md")}));
}

void TestWindowsProvider::aQueryMatchesTitleAndAppId()
{
    FakeToplevelModel model;
    model.append(QStringLiteral("Inbox"), QStringLiteral("org.kde.kmail"));
    model.append(QStringLiteral("draft.md"), QStringLiteral("org.kde.kate"));

    WindowsProvider provider(&model);
    provider.setQuery(QStringLiteral("inbox"));
    QCOMPARE(titles(provider), QStringList{QStringLiteral("Inbox")});

    // The app id is matched too, so a user who thinks in application names
    // finds the window whose title says nothing about it.
    provider.setQuery(QStringLiteral("kate"));
    QCOMPARE(titles(provider), QStringList{QStringLiteral("draft.md")});

    provider.setQuery(QStringLiteral("nothing matches this"));
    QVERIFY(provider.results().isEmpty());
}

void TestWindowsProvider::aWindowThatRenamesItselfUpdatesItsRow()
{
    FakeToplevelModel model;
    FakeToplevel* window = model.append(QStringLiteral("Inbox"), QStringLiteral("org.kde.kmail"));

    WindowsProvider provider(&model);
    provider.setQuery(QString());
    QCOMPARE(titles(provider), QStringList{QStringLiteral("Inbox")});

    // The list model announces rows arriving and leaving, not a window
    // retitling itself, and a browser or an editor retitles constantly. The
    // provider subscribes to each toplevel's own notification; without that
    // the launcher showed the title a window had when it opened for the rest
    // of the session.
    QSignalSpy spy(&provider, &WindowsProvider::resultsChanged);
    window->retitle(QStringLiteral("Sent"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(titles(provider), QStringList{QStringLiteral("Sent")});

    // And the row is findable under the new title.
    provider.setQuery(QStringLiteral("sent"));
    QCOMPARE(titles(provider), QStringList{QStringLiteral("Sent")});
}

void TestWindowsProvider::anAppIdShapedLikeAPathIsNotUsedAsAnIconName()
{
    FakeToplevelModel model;
    model.append(QStringLiteral("Sketchy"), QStringLiteral("/tmp/evil.png"));

    WindowsProvider provider(&model);
    provider.setQuery(QString());
    QCOMPARE(provider.results().size(), 1);
    // An icon source that looks like a path is loaded as a file, and the app
    // id is client-controlled, so only theme-name shaped values pass through.
    QVERIFY(provider.results().first().iconName.isEmpty());
}

void TestWindowsProvider::desktopEntrySuppliesWindowIconWhenAppIdDiffers()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        QFile desktop(dir.filePath(QStringLiteral("org.example.Terminal.desktop")));
        QVERIFY(desktop.open(QIODevice::WriteOnly | QIODevice::Text));
        desktop.write(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Example Terminal\n"
            "Exec=example-term\n"
            "Icon=example-terminal-icon\n"
            "StartupWMClass=ExampleTermClass\n");
    }

    AppsProvider apps({dir.path()}, QString(), {});
    FakeToplevelModel model;
    model.append(QStringLiteral("Shell"), QStringLiteral("org.example.Terminal"));
    model.append(QStringLiteral("Scratch"), QStringLiteral("ExampleTermClass"));
    model.append(QStringLiteral("Unmatched"), QStringLiteral("org.example.Unknown"));
    model.append(QStringLiteral("Sketchy"), QStringLiteral("/tmp/evil.png"));

    WindowsProvider provider(&model);
    provider.setAppsProvider(&apps);
    provider.setQuery(QString());

    QCOMPARE(provider.results().size(), 4);
    QCOMPARE(provider.results().at(0).iconName, QStringLiteral("example-terminal-icon"));
    QCOMPARE(provider.results().at(1).iconName, QStringLiteral("example-terminal-icon"));
    QCOMPARE(provider.results().at(2).iconName, QStringLiteral("org.example.Unknown"));
    QVERIFY(provider.results().at(3).iconName.isEmpty());

    // Native window mode also resolves icons through the attached AppsProvider.
    provider.setNativeWindows({QVariantMap{{QStringLiteral("windowId"), QStringLiteral("w-1")},
                                           {QStringLiteral("title"), QStringLiteral("Shell")},
                                           {QStringLiteral("appId"), QStringLiteral("org.example.Terminal")}}});
    QCOMPARE(provider.results().size(), 1);
    QCOMPARE(provider.results().first().iconName, QStringLiteral("example-terminal-icon"));

    // Dynamic entriesChanged updates window icons when desktop files change.
    {
        QFile desktop(dir.filePath(QStringLiteral("org.example.Terminal.desktop")));
        QVERIFY(desktop.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
        desktop.write(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Example Terminal\n"
            "Exec=example-term\n"
            "Icon=updated-terminal-icon\n");
    }
    QSignalSpy rescanSpy(&provider, &WindowsProvider::resultsChanged);
    apps.rescan();
    QCOMPARE(rescanSpy.count(), 1);
    QCOMPARE(provider.results().first().iconName, QStringLiteral("updated-terminal-icon"));

    // Detaching via setAppsProvider(nullptr) clears cached entries and falls back to appId.
    provider.setAppsProvider(nullptr);
    QCOMPARE(provider.results().first().iconName, QStringLiteral("org.example.Terminal"));

    // Destroying the attached AppsProvider clears cached entries without dereferencing a dead object.
    {
        auto transientApps = std::make_unique<AppsProvider>(QStringList{dir.path()}, QString(), QStringList{});
        provider.setAppsProvider(transientApps.get());
        QCOMPARE(provider.results().first().iconName, QStringLiteral("updated-terminal-icon"));
        QSignalSpy destroyedSpy(&provider, &WindowsProvider::resultsChanged);
        transientApps.reset();
        QCOMPARE(destroyedSpy.count(), 1);
        QCOMPARE(provider.results().first().iconName, QStringLiteral("org.example.Terminal"));
    }
}

void TestWindowsProvider::activationSwitchesToTheWindowTheIdNames()
{
    FakeToplevelModel model;
    model.append(QStringLiteral("Inbox"), QStringLiteral("org.kde.kmail"));
    FakeToplevel* second = model.append(QStringLiteral("draft.md"), QStringLiteral("org.kde.kate"));

    WindowsProvider provider(&model);
    provider.setQuery(QString());
    const QString id = provider.results().at(1).id;

    QVERIFY(provider.activate(id, Activation::Primary));
    QCOMPARE(second->activations, 1);

    // There is no alternate action, and an id nobody issued is refused.
    QVERIFY(!provider.activate(id, Activation::Alternate));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("window is gone")));
    QVERIFY(!provider.activate(QStringLiteral("999"), Activation::Primary));
    QCOMPARE(second->activations, 1);
}

void TestWindowsProvider::nativeWindowsKeepStableIdsAndRejectClosedWindows()
{
    FakeToplevelModel source;
    source.append(QStringLiteral("Protocol window"), QStringLiteral("other"));
    WindowsProvider provider(&source);
    const QVariantMap native{{QStringLiteral("windowId"), QStringLiteral("kate|uuid")},
                             {QStringLiteral("title"), QStringLiteral("Shell.qml")},
                             {QStringLiteral("appId"), QStringLiteral("org.kde.kate")},
                             {QStringLiteral("iconName"), QStringLiteral("accessories-text-editor")},
                             {QStringLiteral("subtitle"), QStringLiteral("Kate · Develop")}};
    provider.setNativeWindows({native});
    provider.setQuery(QStringLiteral("shell"));
    QCOMPARE(provider.results().size(), 1);
    QCOMPARE(provider.results().first().id, QStringLiteral("kate|uuid"));
    QCOMPARE(provider.results().first().subtitle, QStringLiteral("Kate · Develop"));
    QCOMPARE(provider.results().first().iconName, QStringLiteral("accessories-text-editor"));
    QSignalSpy activated(&provider, &WindowsProvider::nativeWindowActivated);
    QVERIFY(provider.activate(QStringLiteral("kate|uuid"), Activation::Primary));
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated.first().first().toString(), QStringLiteral("kate|uuid"));
    QSignalSpy changed(&provider, &WindowsProvider::resultsChanged);
    provider.setNativeWindows({native});
    QCOMPARE(changed.count(), 0);
    provider.setNativeWindows({});
    QVERIFY(provider.results().isEmpty());
    QVERIFY(!provider.activate(QStringLiteral("kate|uuid"), Activation::Primary));
    QCOMPARE(activated.count(), 1);
}

void TestWindowsProvider::toplevelIconNameChangesUpdateResultsAndRejectUnsafeValues()
{
    FakeToplevelModel model;
    FakeToplevel* top = model.append(QStringLiteral("Notes"), QStringLiteral("org.example.editor"));
    top->setIconName(QStringLiteral("document-edit"));

    WindowsProvider provider(&model);
    provider.setQuery(QString());
    QCOMPARE(provider.results().size(), 1);
    QCOMPARE(provider.results().first().iconName, QStringLiteral("document-edit"));

    QSignalSpy changed(&provider, &WindowsProvider::resultsChanged);
    top->setIconName(QStringLiteral("accessories-text-editor"));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(provider.results().first().iconName, QStringLiteral("accessories-text-editor"));

    // Unsafe relative path or nonexistent absolute path falls back to appId resolution.
    top->setIconName(QStringLiteral("../evil/icon"));
    QCOMPARE(provider.results().first().iconName, QStringLiteral("org.example.editor"));

    top->setIconName(QStringLiteral("/nonexistent/path/icon.png"));
    QCOMPARE(provider.results().first().iconName, QStringLiteral("org.example.editor"));
}

QTEST_GUILESS_MAIN(TestWindowsProvider)
#include "test_windowsprovider.moc"
