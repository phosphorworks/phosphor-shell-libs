// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "draglistsource.h"

#include <QDropEvent>
#include <QMimeData>
#include <QStringList>
#include <QTest>

#include <expected>

// Qt 6.12 has these events with a QPointF, and it warns about the older ones.
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
using EventPoint = QPointF;
#else
using EventPoint = QPoint;
#endif

/// Another program that gives its list when the test wants it.
class FakeLists : public PhosphorShellDesktop::DragListSource
{
public:
    std::expected<quint64, QString> read(const QDropEvent& event) override
    {
        ++reads;
        if (!refusal.isEmpty()) {
            return std::unexpected(refusal);
        }
        drag = event.mimeData();
        return ++last;
    }
    bool isReadOf(quint64 id, const QDropEvent& event) const override
    {
        return id == last && event.mimeData() == drag;
    }
    void cancel() override
    {
        ++cancels;
    }
    void answerOnlyCopy(const QDropEvent& event) override
    {
        ++onlyCopies;
        QVERIFY2(event.isAccepted() && event.dropAction() == Qt::CopyAction, "the event is not accepted as a copy");
        QVERIFY2(isReadOf(last, event), "the event is not of the drag that was read");
    }

    QString refusal;
    int reads = 0;
    int cancels = 0;
    /// How often the compositor heard that only a copy is possible.
    int onlyCopies = 0;
    quint64 last = 0;
    const QMimeData* drag = nullptr;
};

/// Counts the lines of the view in the log.
class DropLog
{
public:
    DropLog()
    {
        s_count = 0;
        s_before = qInstallMessageHandler(&DropLog::handle);
    }
    ~DropLog()
    {
        qInstallMessageHandler(s_before);
    }
    Q_DISABLE_COPY_MOVE(DropLog)

    [[nodiscard]] static int count()
    {
        return s_count;
    }

private:
    static void handle(QtMsgType type, const QMessageLogContext& context, const QString& text)
    {
        s_count += qstrcmp(context.category, "phosphor.shell.desktop.drop") == 0 ? 1 : 0;
        s_before(type, context, text);
    }

    static inline int s_count = 0;
    static inline QtMessageHandler s_before = nullptr;
};

/// Fails when the view reads the content of the event. The real call stops the program until the other one answers.
class ForeignData : public QMimeData
{
public:
    explicit ForeignData(const QStringList& formats = {QStringLiteral("text/uri-list")})
        : m_formats(formats)
    {
    }
    [[nodiscard]] QStringList formats() const override
    {
        return m_formats;
    }

protected:
    QVariant retrieveData(const QString& format, QMetaType type) const override
    {
        QTest::qFail("the view reads the data of the event", __FILE__, __LINE__);
        return QMimeData::retrieveData(format, type);
    }

private:
    QStringList m_formats;
};
