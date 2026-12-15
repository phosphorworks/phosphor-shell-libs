// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceMpris/phosphorservicempris_export.h>

#include <PhosphorServiceMpris/MprisHost.h>
#include <PhosphorServiceMpris/MprisPlayer.h>
#include <PhosphorServiceMpris/MprisStore.h>

#include <QAbstractListModel>

#include <vector>

namespace PhosphorServiceMpris {

class PHOSPHORSERVICEMPRIS_EXPORT MprisPlayerModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MprisPlayerModel)
    Q_PROPERTY(PhosphorServiceMpris::MprisHost* host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        PlayerRole = Qt::UserRole + 1,
        IdentityRole,
        PlaybackStateRole,
        TrackTitleRole,
        TrackArtistRole,
        ArtUrlRole,
    };
    Q_ENUM(Roles)

    explicit MprisPlayerModel(QObject* parent = nullptr);
    ~MprisPlayerModel() override;

    [[nodiscard]] MprisHost* host() const;
    void setHost(MprisHost* host);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void hostChanged();
    void countChanged();

private:
    friend class MprisHost;

    void onHandleAdded(MprisPlayerHandle handle);
    void onHandleRemoved(MprisPlayerHandle handle, uint32_t rowHint);
    void onHandleChanged(MprisPlayerHandle handle, uint32_t rowHint, MprisChangeFlags changes);
    void onHostDestroyed();

    MprisHost* m_host = nullptr;
    // Handle mirror owned by the model so begin/end insert and remove
    // boundaries always enclose the model's row mutation.
    std::vector<MprisPlayerHandle> m_handles;
};

} // namespace PhosphorServiceMpris
