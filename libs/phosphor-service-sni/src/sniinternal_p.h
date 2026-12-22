// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceSni/SniStore.h>
#include <PhosphorServiceSni/StatusNotifierHost.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>
#include <PhosphorServiceSni/StatusNotifierItemModel.h>

#include <QFuture>
#include <QPointer>
#include <QWindow>

#include <optional>

namespace PhosphorServiceSni {

struct RemovingSniItemEntry
{
    SniItemHandle handle;
    SniItemHot hot;
    SniItemCold cold;
    QPointer<StatusNotifierItem> object;
    RemovingSniItemEntry* next = nullptr;
};

namespace Detail {

class HostAccess
{
public:
    static const SniItemStore& store(const StatusNotifierHost* host);
    static void registerItemModel(StatusNotifierHost* host, StatusNotifierItemModel* model);
    static void unregisterItemModel(StatusNotifierHost* host, StatusNotifierItemModel* model);
    static StatusNotifierItem* itemObject(const StatusNotifierHost* host, SniItemHandle handle);
    static const RemovingSniItemEntry* findRemovingItem(const StatusNotifierHost* host, SniItemHandle handle);
    static void syncItemMetadata(StatusNotifierHost* host, SniItemHandle handle, const QString& id,
                                 const QString& title, const QString& category, StatusNotifierItem::Status status,
                                 const QString& toolTipTitle, const QString& toolTipBody, const QString& menuPath,
                                 bool itemIsMenu, bool valid, int32_t windowId, bool iconChanged);
    static void syncItemTitle(StatusNotifierHost* host, SniItemHandle handle, const QString& title);
    static void syncItemStatus(StatusNotifierHost* host, SniItemHandle handle, StatusNotifierItem::Status status);
    static void syncItemToolTip(StatusNotifierHost* host, SniItemHandle handle, const QString& title,
                                const QString& body);
    static void syncItemMenu(StatusNotifierHost* host, SniItemHandle handle, const QString& menuPath, bool itemIsMenu);
    static void syncItemIcon(StatusNotifierHost* host, SniItemHandle handle, int32_t preferredIconSize);
    static std::optional<QFuture<QString>> requestActivationToken(StatusNotifierHost* host, QWindow* window,
                                                                  const QString& appId);
};

class ItemAccess
{
public:
    static void bindHost(StatusNotifierItem* item, StatusNotifierHost* host, SniItemHandle handle);
    static void unbindHost(StatusNotifierItem* item);
};

class ItemModelObserverAccess
{
public:
    static void onItemAdded(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost, SniItemHandle handle);
    static void onItemRemoved(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost, SniItemHandle handle);
    static void onItemChanged(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost, SniItemHandle handle,
                              SniItemChangeMask mask);
    static void onHostDestroyed(StatusNotifierItemModel* model, StatusNotifierHost* expectedHost);
};

} // namespace Detail

} // namespace PhosphorServiceSni
