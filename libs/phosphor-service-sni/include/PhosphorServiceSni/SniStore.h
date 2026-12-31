// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceSni/phosphorservicesni_export.h>

#include <PhosphorServiceSni/StatusNotifierItem.h>

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <optional>
#include <span>
#include <vector>

namespace PhosphorServiceSni {

// ---------------------------------------------------------------------------
// Generational handles (32-bit slot index + 32-bit generation)
// ---------------------------------------------------------------------------

struct PHOSPHORSERVICESNI_EXPORT SniItemHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const SniItemHandle& other) const noexcept = default;
};

struct PHOSPHORSERVICESNI_EXPORT DBusMenuRowHandle
{
    static constexpr uint32_t kInvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t index = kInvalidIndex;
    uint32_t generation = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return index != kInvalidIndex && generation != 0;
    }

    [[nodiscard]] constexpr bool operator==(const DBusMenuRowHandle& other) const noexcept = default;
};

// ---------------------------------------------------------------------------
// SniItemStore: QObject-free store of live StatusNotifierItem state
// ---------------------------------------------------------------------------

struct PHOSPHORSERVICESNI_EXPORT SniItemHot
{
    StatusNotifierItem::Status status = StatusNotifierItem::Status::Passive;
    int32_t preferredIconSize = 22;
    int32_t windowId = 0;
    uint64_t registrationSeq = 0;
    bool itemIsMenu = false;
    bool valid = false;
};

struct PHOSPHORSERVICESNI_EXPORT SniItemCold
{
    QString canonical;
    QString dbusService;
    QString dbusPath;
    QString id;
    QString title;
    QString category;
    QString toolTipTitle;
    QString toolTipBody;
    QString menuPath;
};

struct PHOSPHORSERVICESNI_EXPORT SniItemChangeMask
{
    static constexpr uint32_t None = 0;
    static constexpr uint32_t Id = 1u << 0;
    static constexpr uint32_t Title = 1u << 1;
    static constexpr uint32_t Category = 1u << 2;
    static constexpr uint32_t Status = 1u << 3;
    static constexpr uint32_t Icon = 1u << 4;
    static constexpr uint32_t ToolTip = 1u << 5;
    static constexpr uint32_t MenuPath = 1u << 6;
    static constexpr uint32_t Valid = 1u << 7;
    static constexpr uint32_t WindowId = 1u << 8;

    uint32_t bits = None;

    [[nodiscard]] constexpr bool any() const noexcept
    {
        return bits != None;
    }
    [[nodiscard]] constexpr bool has(uint32_t flag) const noexcept
    {
        return (bits & flag) != 0;
    }
};

class PHOSPHORSERVICESNI_EXPORT SniItemStore
{
public:
    SniItemStore();
    ~SniItemStore();

    SniItemStore(const SniItemStore&) = delete;
    SniItemStore& operator=(const SniItemStore&) = delete;
    SniItemStore(SniItemStore&& other) noexcept;
    SniItemStore& operator=(SniItemStore&& other) noexcept;

    [[nodiscard]] static StatusNotifierItem::Status statusFromString(const QString& status) noexcept;
    [[nodiscard]] static bool splitCanonical(const QString& canonical, QString& serviceOut, QString& pathOut);
    /// Convert a D-Bus WindowId variant to signed 32-bit int. Handles the
    /// spec-compliant `i` (`int32`) natively and tolerates legacy `u` (`uint32`)
    /// values up to INT32_MAX without overflow (out-of-range values return 0).
    [[nodiscard]] static int32_t windowIdFromVariant(const QVariant& value, bool* ok = nullptr) noexcept;

    void reserve(std::size_t capacity);
    SniItemHandle insertItem(const QString& canonical, const QString& dbusService, const QString& dbusPath,
                             uint64_t registrationSeq, bool* createdOut = nullptr);
    bool removeItem(SniItemHandle handle);
    void clear();

    [[nodiscard]] bool isValid(SniItemHandle handle) const noexcept;
    [[nodiscard]] SniItemHandle findByCanonical(const QString& canonical) const noexcept;
    [[nodiscard]] std::optional<std::size_t> denseIndex(SniItemHandle handle) const noexcept;
    [[nodiscard]] const SniItemHot* hot(SniItemHandle handle) const noexcept;
    [[nodiscard]] const SniItemCold* cold(SniItemHandle handle) const noexcept;
    [[nodiscard]] std::size_t count() const noexcept;
    [[nodiscard]] std::span<const SniItemHandle> handles() const noexcept;

    [[nodiscard]] SniItemChangeMask setMetadata(SniItemHandle handle, const QString& id, const QString& title,
                                                const QString& category, StatusNotifierItem::Status status,
                                                const QString& toolTipTitle, const QString& toolTipBody,
                                                const QString& menuPath, bool itemIsMenu, bool valid,
                                                int32_t windowId = 0);
    [[nodiscard]] SniItemChangeMask setTitle(SniItemHandle handle, const QString& title);
    [[nodiscard]] SniItemChangeMask setStatus(SniItemHandle handle, StatusNotifierItem::Status status) noexcept;
    [[nodiscard]] SniItemChangeMask setToolTip(SniItemHandle handle, const QString& title, const QString& body);
    [[nodiscard]] SniItemChangeMask setMenu(SniItemHandle handle, const QString& menuPath, bool itemIsMenu);
    [[nodiscard]] SniItemChangeMask setWindowId(SniItemHandle handle, int32_t windowId) noexcept;
    bool setPreferredIconSize(SniItemHandle handle, int32_t size) noexcept;

    void collectHandlesByService(const QString& service, std::pmr::vector<SniItemHandle>& out) const;
    void collectZombies(uint64_t registrationCutoff, const QSet<QString>& incomingCanonicals,
                        std::pmr::vector<SniItemHandle>& out) const;

private:
    struct Slot
    {
        uint32_t denseIndex = SniItemHandle::kInvalidIndex;
        uint32_t generation = 1;
        bool alive = false;
    };

    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeSlots;
    std::vector<SniItemHandle> m_handles;
    std::vector<SniItemHot> m_hot;
    std::vector<SniItemCold> m_cold;
    QHash<QString, uint32_t> m_canonicalToSlot;
};

// ---------------------------------------------------------------------------
// DBusMenuStore: QObject-free store of one flat com.canonical.dbusmenu level
// ---------------------------------------------------------------------------

enum class MenuRowType : uint8_t {
    Standard = 0,
    Separator = 1,
};

enum class MenuToggleType : uint8_t {
    None = 0,
    Checkmark = 1,
    Radio = 2,
};

struct PHOSPHORSERVICESNI_EXPORT DBusMenuRowHot
{
    int32_t menuId = 0;
    MenuRowType type = MenuRowType::Standard;
    MenuToggleType toggleType = MenuToggleType::None;
    int8_t toggleState = -1;
    bool enabled = true;
    bool visible = true;
    bool hasChildren = false;
};

struct PHOSPHORSERVICESNI_EXPORT DBusMenuRowCold
{
    QString label;
    QString shortcut;
    QString iconName;
    QByteArray iconData;
    QString cachedIconUrl;
    QImage cachedIconImage;
    bool cachedIconIsMask = false; ///< Belongs to `cachedIconImage`.
    bool iconCacheValid = false;
};

struct PHOSPHORSERVICESNI_EXPORT DBusMenuRawRow
{
    int32_t menuId = 0;
    QVariantMap properties;
};

struct PHOSPHORSERVICESNI_EXPORT DBusMenuRowChangeMask
{
    static constexpr uint32_t None = 0;
    static constexpr uint32_t Type = 1u << 0;
    static constexpr uint32_t Label = 1u << 1;
    static constexpr uint32_t Enabled = 1u << 2;
    static constexpr uint32_t Visible = 1u << 3;
    static constexpr uint32_t Icon = 1u << 4;
    static constexpr uint32_t ToggleType = 1u << 5;
    static constexpr uint32_t ToggleState = 1u << 6;
    static constexpr uint32_t ChildrenDisplay = 1u << 7;
    static constexpr uint32_t Shortcut = 1u << 8;

    uint32_t bits = None;

    [[nodiscard]] constexpr bool any() const noexcept
    {
        return bits != None;
    }
    [[nodiscard]] constexpr bool has(uint32_t flag) const noexcept
    {
        return (bits & flag) != 0;
    }
};

struct PHOSPHORSERVICESNI_EXPORT DBusMenuRowPatchResult
{
    int32_t rowIndex = -1;
    DBusMenuRowChangeMask mask;
};

class PHOSPHORSERVICESNI_EXPORT DBusMenuStore
{
public:
    DBusMenuStore();
    ~DBusMenuStore();

    DBusMenuStore(const DBusMenuStore&) = delete;
    DBusMenuStore& operator=(const DBusMenuStore&) = delete;
    DBusMenuStore(DBusMenuStore&& other) noexcept;
    DBusMenuStore& operator=(DBusMenuStore&& other) noexcept;

    [[nodiscard]] static QString stripMnemonic(const QString& raw);
    [[nodiscard]] static QString formatShortcutVariant(const QVariant& raw);
    [[nodiscard]] static MenuRowType parseRowType(const QString& value) noexcept;
    [[nodiscard]] static MenuToggleType parseToggleType(const QString& value) noexcept;
    [[nodiscard]] static const QString& rowTypeLabel(MenuRowType type) noexcept;
    [[nodiscard]] static const QString& toggleTypeLabel(MenuToggleType type) noexcept;
    [[nodiscard]] static const QString& submenuLabel() noexcept;

    void clear();

    /// Returns true when row count, menu id sequence, and hasChildren flags match
    /// the current level.
    [[nodiscard]] bool matchesShape(std::span<const DBusMenuRawRow> incoming) const;

    /// Replaces the flat level from a GetLayout reply. Returns true when row
    /// count, menu id sequence, or hasChildren flags change. Returns false when
    /// the shape matches and valid icon caches survive.
    bool replaceLevel(std::span<const DBusMenuRawRow> incoming);

    [[nodiscard]] DBusMenuRowPatchResult applyPropertyUpdate(int32_t menuId, const QVariantMap& props);
    [[nodiscard]] DBusMenuRowPatchResult applyPropertyRemovals(int32_t menuId, const QStringList& keys);

    [[nodiscard]] bool isValid(DBusMenuRowHandle handle) const noexcept;
    [[nodiscard]] DBusMenuRowHandle findByMenuId(int32_t menuId) const noexcept;
    [[nodiscard]] std::optional<std::size_t> denseIndex(DBusMenuRowHandle handle) const noexcept;
    [[nodiscard]] std::size_t rowCount() const noexcept;
    [[nodiscard]] std::span<const DBusMenuRowHandle> handles() const noexcept;
    [[nodiscard]] const DBusMenuRowHot* hotAt(std::size_t denseIdx) const noexcept;
    [[nodiscard]] const DBusMenuRowCold* coldAt(std::size_t denseIdx) const noexcept;
    void setIconCacheAt(std::size_t denseIdx, const QImage& image, const QString& dataUrl, bool isMask = false) const;
    /// Each row resolves its icon again at its next read.
    void invalidateIconCaches() noexcept;

private:
    struct Slot
    {
        uint32_t denseIndex = DBusMenuRowHandle::kInvalidIndex;
        uint32_t generation = 1;
        bool alive = false;
    };

    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeSlots;
    std::vector<DBusMenuRowHandle> m_handles;
    std::vector<DBusMenuRowHot> m_hot;
    mutable std::vector<DBusMenuRowCold> m_cold;
    QHash<int32_t, uint32_t> m_menuIdToSlot;
};

// ---------------------------------------------------------------------------
// TrayPolicyTable: QObject-free SoA ordering and bar/overflow partition engine
// ---------------------------------------------------------------------------

enum class TrayVisibilityPolicy : uint8_t {
    Auto = 0,
    Pinned = 1,
    Overflow = 2,
    Hidden = 3,
};

struct PHOSPHORSERVICESNI_EXPORT TrayEntryHot
{
    uint32_t orderRank = std::numeric_limits<uint32_t>::max();
    uint32_t sourceOrder = 0;
    TrayVisibilityPolicy visibility = TrayVisibilityPolicy::Auto;
    bool attention = false;
};

struct PHOSPHORSERVICESNI_EXPORT TrayEntryCold
{
    QString preferenceKey;
    QString instanceKey;
    QVariantMap payload;
};

class PHOSPHORSERVICESNI_EXPORT TrayPolicyTable
{
public:
    TrayPolicyTable();
    ~TrayPolicyTable();

    TrayPolicyTable(const TrayPolicyTable&) = delete;
    TrayPolicyTable& operator=(const TrayPolicyTable&) = delete;
    TrayPolicyTable(TrayPolicyTable&& other) noexcept;
    TrayPolicyTable& operator=(TrayPolicyTable&& other) noexcept;

    [[nodiscard]] static std::optional<TrayVisibilityPolicy> parseVisibilityPolicy(const QString& value) noexcept;
    [[nodiscard]] static const QString& visibilityPolicyLabel(TrayVisibilityPolicy policy) noexcept;
    [[nodiscard]] static QString makePreferenceKey(const QString& itemId, const QString& title,
                                                   const QString& dbusPath);
    [[nodiscard]] static QString makeInstanceKey(const QString& dbusService, const QString& dbusPath);

    bool setOrder(const QStringList& order);
    [[nodiscard]] const QStringList& order() const noexcept;
    [[nodiscard]] uint32_t rankForPreference(const QString& preferenceKey) const noexcept;

    bool setVisibility(const QVariantMap& visibility);
    [[nodiscard]] const QVariantMap& visibility() const noexcept;
    [[nodiscard]] TrayVisibilityPolicy policyForPreference(const QString& preferenceKey) const noexcept;

    void clearEntries();
    void reserveEntries(std::size_t capacity);
    void appendEntry(const TrayEntryHot& hot, TrayEntryCold cold);
    void setHotAt(std::size_t index, const TrayEntryHot& hot) noexcept;
    void updateEntry(std::size_t index, const TrayEntryHot& hot, TrayEntryCold cold);
    void eraseEntries(std::span<const uint32_t> ascendingIndices);
    void recomputeRanksAndPolicies();

    [[nodiscard]] std::size_t entryCount() const noexcept;
    [[nodiscard]] const TrayEntryHot& hotAt(std::size_t index) const noexcept;
    [[nodiscard]] const TrayEntryCold& coldAt(std::size_t index) const noexcept;
    [[nodiscard]] TrayEntryCold& mutableColdAt(std::size_t index) noexcept;

    /// Sorts entry indices by orderRank then sourceOrder into sortedIndicesOut.
    /// Partitions entries into barIndicesOut and overflowIndicesOut without
    /// reading QVariantMap payloads.
    void computeLayout(int maximumBarIcons, bool attentionPromotion, std::pmr::vector<uint32_t>& sortedIndicesOut,
                       std::pmr::vector<uint32_t>& barIndicesOut, std::pmr::vector<uint32_t>& overflowIndicesOut) const;

    [[nodiscard]] std::optional<std::size_t> findByInstanceKey(const QString& key) const noexcept;
    void rebuildInstanceIndex();

private:
    QStringList m_order;
    QHash<QString, uint32_t> m_orderRank;
    QVariantMap m_visibility;
    QHash<QString, TrayVisibilityPolicy> m_visibilityPolicy;

    std::vector<TrayEntryHot> m_hot;
    std::vector<TrayEntryCold> m_cold;
    QHash<QString, uint32_t> m_instanceToIndex;
};

} // namespace PhosphorServiceSni
