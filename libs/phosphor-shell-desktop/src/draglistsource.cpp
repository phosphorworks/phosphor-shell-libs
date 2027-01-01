// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "draglistsource.h"

namespace PhosphorShellDesktop {

using PhosphorWayland::DragOfferReader;

namespace {

/// The most bytes of a list. The clipboard of phosphor-service-files has the same limit.
constexpr qint64 kMaxListBytes = 4 * 1024 * 1024;

class WaylandDragList : public DragListSource
{
public:
    explicit WaylandDragList(QWindow* window)
        : m_reader(window)
    {
        connect(&m_reader, &DragOfferReader::readFinished, this,
                [this](quint64 id, DragOfferReader::End end, const QByteArray& data) {
                    Q_EMIT finished(id, dragListFrom(end, data));
                });
    }

    std::expected<quint64, QString> read(const QDropEvent& event) override
    {
        return m_reader.read(event, QStringLiteral("text/uri-list"), kMaxListBytes);
    }
    bool isReadOf(quint64 id, const QDropEvent& event) const override
    {
        return m_reader.isReadOf(id, event);
    }
    void cancel() override
    {
        m_reader.cancel();
    }
    void answerOnlyCopy(const QDropEvent& event) override
    {
        m_reader.answerOnlyCopy(event);
    }

private:
    DragOfferReader m_reader;
};

} // namespace

std::expected<QByteArray, QString> dragListFrom(DragOfferReader::End end, const QByteArray& data)
{
    switch (end) {
    case DragOfferReader::End::Complete:
        return data;
    case DragOfferReader::End::TooLarge:
        return std::unexpected(QStringLiteral("The list of the files is too large."));
    case DragOfferReader::End::Failed:
        return std::unexpected(QStringLiteral("The system could not read the list."));
    case DragOfferReader::End::Canceled:
        break;
    }
    return std::unexpected(QString());
}

std::unique_ptr<DragListSource> DragListSource::make(QWindow* window)
{
    return std::make_unique<WaylandDragList>(window);
}

} // namespace PhosphorShellDesktop
