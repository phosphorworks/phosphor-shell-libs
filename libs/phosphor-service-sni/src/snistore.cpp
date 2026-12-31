// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/SniStore.h>

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusObjectPath>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <utility>

namespace {

template<typename Vec>
void growGeometric(Vec& vec, std::size_t minSize)
{
    if (minSize > vec.capacity()) {
        const std::size_t doubled = vec.capacity() * 2;
        vec.reserve(std::max(minSize, std::max<std::size_t>(doubled, 8)));
    }
}

int8_t normalizeToggleState(int raw) noexcept
{
    return (raw == 0 || raw == 1) ? static_cast<int8_t>(raw) : int8_t{-1};
}

void parseRowFromProps(const QVariantMap& props, PhosphorServiceSni::DBusMenuRowHot& hot,
                       PhosphorServiceSni::DBusMenuRowCold& cold)
{
    hot.type = PhosphorServiceSni::DBusMenuStore::parseRowType(props.value(QStringLiteral("type")).toString());
    hot.toggleType =
        PhosphorServiceSni::DBusMenuStore::parseToggleType(props.value(QStringLiteral("toggle-type")).toString());
    hot.toggleState = normalizeToggleState(props.value(QStringLiteral("toggle-state"), -1).toInt());
    hot.enabled = props.value(QStringLiteral("enabled"), true).toBool();
    hot.visible = props.value(QStringLiteral("visible"), true).toBool();
    hot.hasChildren = props.value(QStringLiteral("children-display")).toString() == QLatin1String("submenu");

    cold.label = PhosphorServiceSni::DBusMenuStore::stripMnemonic(props.value(QStringLiteral("label")).toString());
    cold.shortcut = PhosphorServiceSni::DBusMenuStore::formatShortcutVariant(props.value(QStringLiteral("shortcut")));
    cold.iconName = props.value(QStringLiteral("icon-name")).toString();
    cold.iconData = props.value(QStringLiteral("icon-data")).toByteArray();
    cold.iconCacheValid = false;
}

} // namespace

namespace PhosphorServiceSni {

// ---------------------------------------------------------------------------
// SniItemStore
// ---------------------------------------------------------------------------

SniItemStore::SniItemStore() = default;
SniItemStore::~SniItemStore() = default;

SniItemStore::SniItemStore(SniItemStore&& other) noexcept
    : m_slots(std::move(other.m_slots))
    , m_freeSlots(std::move(other.m_freeSlots))
    , m_handles(std::move(other.m_handles))
    , m_hot(std::move(other.m_hot))
    , m_cold(std::move(other.m_cold))
    , m_canonicalToSlot(std::move(other.m_canonicalToSlot))
{
}

SniItemStore& SniItemStore::operator=(SniItemStore&& other) noexcept
{
    if (this == &other) {
        return *this;
    }
    m_slots = std::move(other.m_slots);
    m_freeSlots = std::move(other.m_freeSlots);
    m_handles = std::move(other.m_handles);
    m_hot = std::move(other.m_hot);
    m_cold = std::move(other.m_cold);
    m_canonicalToSlot = std::move(other.m_canonicalToSlot);
    return *this;
}

StatusNotifierItem::Status SniItemStore::statusFromString(const QString& status) noexcept
{
    if (status == QLatin1String("Active")) {
        return StatusNotifierItem::Status::Active;
    }
    if (status == QLatin1String("NeedsAttention")) {
        return StatusNotifierItem::Status::NeedsAttention;
    }
    return StatusNotifierItem::Status::Passive;
}

bool SniItemStore::splitCanonical(const QString& canonical, QString& serviceOut, QString& pathOut)
{
    const qsizetype slash = canonical.indexOf(QLatin1Char('/'));
    if (slash <= 0) {
        return false;
    }
    const QString service = canonical.left(slash);
    const QString path = canonical.mid(slash);
    if (service.isEmpty() || QDBusObjectPath(path).path().isEmpty()) {
        return false;
    }
    serviceOut = service;
    pathOut = path;
    return true;
}

int32_t SniItemStore::windowIdFromVariant(const QVariant& value, bool* ok) noexcept
{
    if (ok) {
        *ok = false;
    }
    if (!value.isValid()) {
        return 0;
    }
    switch (value.typeId()) {
    case QMetaType::Int:
        if (ok) {
            *ok = true;
        }
        return value.value<qint32>();
    case QMetaType::UInt: {
        const quint32 raw = value.value<quint32>();
        if (raw > static_cast<quint32>(std::numeric_limits<int32_t>::max())) {
            return 0;
        }
        if (ok) {
            *ok = true;
        }
        return static_cast<int32_t>(raw);
    }
    case QMetaType::LongLong: {
        const qint64 raw = value.value<qint64>();
        if (raw < static_cast<qint64>(std::numeric_limits<int32_t>::min())
            || raw > static_cast<qint64>(std::numeric_limits<int32_t>::max())) {
            return 0;
        }
        if (ok) {
            *ok = true;
        }
        return static_cast<int32_t>(raw);
    }
    case QMetaType::ULongLong: {
        const quint64 raw = value.value<quint64>();
        if (raw > static_cast<quint64>(std::numeric_limits<int32_t>::max())) {
            return 0;
        }
        if (ok) {
            *ok = true;
        }
        return static_cast<int32_t>(raw);
    }
    default:
        return 0;
    }
}

void SniItemStore::reserve(std::size_t capacity)
{
    m_slots.reserve(capacity);
    m_handles.reserve(capacity);
    m_hot.reserve(capacity);
    m_cold.reserve(capacity);
    m_canonicalToSlot.reserve(static_cast<qsizetype>(capacity));
}

SniItemHandle SniItemStore::insertItem(const QString& canonical, const QString& dbusService, const QString& dbusPath,
                                       uint64_t registrationSeq, bool* createdOut)
{
    if (const auto it = m_canonicalToSlot.constFind(canonical); it != m_canonicalToSlot.constEnd()) {
        if (createdOut) {
            *createdOut = false;
        }
        const uint32_t slotIdx = it.value();
        return {slotIdx, m_slots[slotIdx].generation};
    }

    const std::size_t nextSize = m_handles.size() + 1;
    growGeometric(m_handles, nextSize);
    growGeometric(m_hot, nextSize);
    growGeometric(m_cold, nextSize);

    uint32_t slotIdx = 0;
    if (!m_freeSlots.empty()) {
        slotIdx = m_freeSlots.back();
        m_freeSlots.pop_back();
    } else {
        slotIdx = static_cast<uint32_t>(m_slots.size());
        m_slots.push_back(Slot{});
    }

    // An app that answers late gets its place in the order of the registrations.
    const auto place = std::ranges::upper_bound(m_hot, registrationSeq, {}, &SniItemHot::registrationSeq);
    const std::ptrdiff_t denseIdx = std::distance(m_hot.begin(), place);
    Slot& slot = m_slots[slotIdx];
    slot.alive = true;

    const SniItemHandle handle{slotIdx, slot.generation};
    m_handles.insert(m_handles.begin() + denseIdx, handle);

    SniItemHot hot;
    hot.registrationSeq = registrationSeq;
    m_hot.insert(place, hot);

    SniItemCold cold;
    cold.canonical = canonical;
    cold.dbusService = dbusService;
    cold.dbusPath = dbusPath;
    m_cold.insert(m_cold.begin() + denseIdx, std::move(cold));
    for (std::size_t i = static_cast<std::size_t>(denseIdx); i < m_handles.size(); ++i) {
        m_slots[m_handles[i].index].denseIndex = static_cast<uint32_t>(i);
    }
    m_canonicalToSlot.insert(canonical, slotIdx);

    if (createdOut) {
        *createdOut = true;
    }
    return handle;
}

bool SniItemStore::removeItem(SniItemHandle handle)
{
    if (!isValid(handle)) {
        return false;
    }
    Slot& slot = m_slots[handle.index];
    const uint32_t denseIdx = slot.denseIndex;
    m_canonicalToSlot.remove(m_cold[denseIdx].canonical);

    m_handles.erase(m_handles.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_hot.erase(m_hot.begin() + static_cast<std::ptrdiff_t>(denseIdx));
    m_cold.erase(m_cold.begin() + static_cast<std::ptrdiff_t>(denseIdx));

    for (std::size_t i = denseIdx; i < m_handles.size(); ++i) {
        m_slots[m_handles[i].index].denseIndex = static_cast<uint32_t>(i);
    }

    slot.alive = false;
    slot.denseIndex = SniItemHandle::kInvalidIndex;
    ++slot.generation;
    if (slot.generation == 0) {
        slot.generation = 1;
    }
    m_freeSlots.push_back(handle.index);
    return true;
}

void SniItemStore::clear()
{
    for (const SniItemHandle& h : m_handles) {
        Slot& slot = m_slots[h.index];
        slot.alive = false;
        slot.denseIndex = SniItemHandle::kInvalidIndex;
        ++slot.generation;
        if (slot.generation == 0) {
            slot.generation = 1;
        }
        m_freeSlots.push_back(h.index);
    }
    m_handles.clear();
    m_hot.clear();
    m_cold.clear();
    m_canonicalToSlot.clear();
}

bool SniItemStore::isValid(SniItemHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_slots.size()) {
        return false;
    }
    const Slot& slot = m_slots[handle.index];
    return slot.alive && slot.generation == handle.generation;
}

SniItemHandle SniItemStore::findByCanonical(const QString& canonical) const noexcept
{
    const auto it = m_canonicalToSlot.constFind(canonical);
    if (it == m_canonicalToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_slots.size() || !m_slots[slotIdx].alive) {
        return {};
    }
    return {slotIdx, m_slots[slotIdx].generation};
}

std::optional<std::size_t> SniItemStore::denseIndex(SniItemHandle handle) const noexcept
{
    if (!isValid(handle)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(m_slots[handle.index].denseIndex);
}

const SniItemHot* SniItemStore::hot(SniItemHandle handle) const noexcept
{
    if (!isValid(handle)) {
        return nullptr;
    }
    return &m_hot[m_slots[handle.index].denseIndex];
}

const SniItemCold* SniItemStore::cold(SniItemHandle handle) const noexcept
{
    if (!isValid(handle)) {
        return nullptr;
    }
    return &m_cold[m_slots[handle.index].denseIndex];
}

std::size_t SniItemStore::count() const noexcept
{
    return m_handles.size();
}

std::span<const SniItemHandle> SniItemStore::handles() const noexcept
{
    return m_handles;
}

SniItemChangeMask SniItemStore::setMetadata(SniItemHandle handle, const QString& id, const QString& title,
                                            const QString& category, StatusNotifierItem::Status status,
                                            const QString& toolTipTitle, const QString& toolTipBody,
                                            const QString& menuPath, bool itemIsMenu, bool valid, int32_t windowId)
{
    if (!isValid(handle)) {
        return {};
    }
    const uint32_t idx = m_slots[handle.index].denseIndex;
    SniItemHot& h = m_hot[idx];
    SniItemCold& c = m_cold[idx];
    SniItemChangeMask mask;

    if (c.id != id) {
        c.id = id;
        mask.bits |= SniItemChangeMask::Id;
    }
    if (c.title != title) {
        c.title = title;
        mask.bits |= SniItemChangeMask::Title;
    }
    if (c.category != category) {
        c.category = category;
        mask.bits |= SniItemChangeMask::Category;
    }
    if (h.status != status) {
        h.status = status;
        mask.bits |= SniItemChangeMask::Status;
    }
    if (c.toolTipTitle != toolTipTitle || c.toolTipBody != toolTipBody) {
        c.toolTipTitle = toolTipTitle;
        c.toolTipBody = toolTipBody;
        mask.bits |= SniItemChangeMask::ToolTip;
    }
    if (c.menuPath != menuPath || h.itemIsMenu != itemIsMenu) {
        c.menuPath = menuPath;
        h.itemIsMenu = itemIsMenu;
        mask.bits |= SniItemChangeMask::MenuPath;
    }
    if (h.valid != valid) {
        h.valid = valid;
        mask.bits |= SniItemChangeMask::Valid;
    }
    if (h.windowId != windowId) {
        h.windowId = windowId;
        mask.bits |= SniItemChangeMask::WindowId;
    }
    return mask;
}

SniItemChangeMask SniItemStore::setTitle(SniItemHandle handle, const QString& title)
{
    if (!isValid(handle)) {
        return {};
    }
    SniItemCold& c = m_cold[m_slots[handle.index].denseIndex];
    if (c.title == title) {
        return {};
    }
    c.title = title;
    return {SniItemChangeMask::Title};
}

SniItemChangeMask SniItemStore::setStatus(SniItemHandle handle, StatusNotifierItem::Status status) noexcept
{
    if (!isValid(handle)) {
        return {};
    }
    SniItemHot& h = m_hot[m_slots[handle.index].denseIndex];
    if (h.status == status) {
        return {};
    }
    h.status = status;
    return {SniItemChangeMask::Status};
}

SniItemChangeMask SniItemStore::setToolTip(SniItemHandle handle, const QString& title, const QString& body)
{
    if (!isValid(handle)) {
        return {};
    }
    SniItemCold& c = m_cold[m_slots[handle.index].denseIndex];
    if (c.toolTipTitle == title && c.toolTipBody == body) {
        return {};
    }
    c.toolTipTitle = title;
    c.toolTipBody = body;
    return {SniItemChangeMask::ToolTip};
}

SniItemChangeMask SniItemStore::setMenu(SniItemHandle handle, const QString& menuPath, bool itemIsMenu)
{
    if (!isValid(handle)) {
        return {};
    }
    const uint32_t idx = m_slots[handle.index].denseIndex;
    SniItemHot& h = m_hot[idx];
    SniItemCold& c = m_cold[idx];
    if (c.menuPath == menuPath && h.itemIsMenu == itemIsMenu) {
        return {};
    }
    c.menuPath = menuPath;
    h.itemIsMenu = itemIsMenu;
    return {SniItemChangeMask::MenuPath};
}

SniItemChangeMask SniItemStore::setWindowId(SniItemHandle handle, int32_t windowId) noexcept
{
    if (!isValid(handle)) {
        return {};
    }
    SniItemHot& h = m_hot[m_slots[handle.index].denseIndex];
    if (h.windowId == windowId) {
        return {};
    }
    h.windowId = windowId;
    return {SniItemChangeMask::WindowId};
}

bool SniItemStore::setPreferredIconSize(SniItemHandle handle, int32_t size) noexcept
{
    if (!isValid(handle)) {
        return false;
    }
    SniItemHot& h = m_hot[m_slots[handle.index].denseIndex];
    if (h.preferredIconSize == size) {
        return false;
    }
    h.preferredIconSize = size;
    return true;
}

void SniItemStore::collectHandlesByService(const QString& service, std::pmr::vector<SniItemHandle>& out) const
{
    out.clear();
    for (std::size_t i = 0; i < m_handles.size(); ++i) {
        if (m_cold[i].dbusService == service) {
            out.push_back(m_handles[i]);
        }
    }
}

void SniItemStore::collectZombies(uint64_t registrationCutoff, const QSet<QString>& incomingCanonicals,
                                  std::pmr::vector<SniItemHandle>& out) const
{
    out.clear();
    for (std::size_t i = 0; i < m_handles.size(); ++i) {
        if (m_hot[i].registrationSeq <= registrationCutoff && !incomingCanonicals.contains(m_cold[i].canonical)) {
            out.push_back(m_handles[i]);
        }
    }
}

// ---------------------------------------------------------------------------
// DBusMenuStore
// ---------------------------------------------------------------------------

DBusMenuStore::DBusMenuStore() = default;
DBusMenuStore::~DBusMenuStore() = default;

DBusMenuStore::DBusMenuStore(DBusMenuStore&& other) noexcept
    : m_slots(std::move(other.m_slots))
    , m_freeSlots(std::move(other.m_freeSlots))
    , m_handles(std::move(other.m_handles))
    , m_hot(std::move(other.m_hot))
    , m_cold(std::move(other.m_cold))
    , m_menuIdToSlot(std::move(other.m_menuIdToSlot))
{
}

DBusMenuStore& DBusMenuStore::operator=(DBusMenuStore&& other) noexcept
{
    if (this == &other) {
        return *this;
    }
    m_slots = std::move(other.m_slots);
    m_freeSlots = std::move(other.m_freeSlots);
    m_handles = std::move(other.m_handles);
    m_hot = std::move(other.m_hot);
    m_cold = std::move(other.m_cold);
    m_menuIdToSlot = std::move(other.m_menuIdToSlot);
    return *this;
}

QString DBusMenuStore::stripMnemonic(const QString& raw)
{
    // Fast path: most menu labels contain no mnemonic marker at all.
    bool hasMarker = false;
    for (const QChar c : raw) {
        if (c == QLatin1Char('&') || c == QLatin1Char('_')) {
            hasMarker = true;
            break;
        }
    }
    if (!hasMarker) {
        return raw;
    }

    QString out;
    out.reserve(raw.size());
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const QChar c = raw[i];
        if (c == QLatin1Char('&') || c == QLatin1Char('_')) {
            if (i + 1 < raw.size() && raw[i + 1] == c) {
                out.append(c);
                ++i;
                continue;
            }
            if (i + 1 >= raw.size()) {
                out.append(c);
                continue;
            }
            continue;
        }
        out.append(c);
    }
    return out;
}

QString DBusMenuStore::formatShortcutVariant(const QVariant& raw)
{
    if (!raw.isValid()) {
        return {};
    }
    const QList<QStringList> chords = qdbus_cast<QList<QStringList>>(raw);
    if (chords.isEmpty() || chords.first().isEmpty()) {
        return {};
    }
    const QStringList& firstChord = chords.first();
    QString out;
    for (qsizetype i = 0; i < firstChord.size(); ++i) {
        if (i > 0) {
            out.append(QLatin1Char('+'));
        }
        const QString& part = firstChord.at(i);
        if (part == QLatin1String("Control")) {
            out.append(QLatin1String("Ctrl"));
        } else {
            out.append(part);
        }
    }
    return out;
}

MenuRowType DBusMenuStore::parseRowType(const QString& value) noexcept
{
    return (value == QLatin1String("separator")) ? MenuRowType::Separator : MenuRowType::Standard;
}

MenuToggleType DBusMenuStore::parseToggleType(const QString& value) noexcept
{
    if (value == QLatin1String("checkmark")) {
        return MenuToggleType::Checkmark;
    }
    if (value == QLatin1String("radio")) {
        return MenuToggleType::Radio;
    }
    return MenuToggleType::None;
}

const QString& DBusMenuStore::rowTypeLabel(MenuRowType type) noexcept
{
    static const QString kStandard = QStringLiteral("standard");
    static const QString kSeparator = QStringLiteral("separator");
    return (type == MenuRowType::Separator) ? kSeparator : kStandard;
}

const QString& DBusMenuStore::toggleTypeLabel(MenuToggleType type) noexcept
{
    static const QString kEmpty;
    static const QString kCheckmark = QStringLiteral("checkmark");
    static const QString kRadio = QStringLiteral("radio");
    switch (type) {
    case MenuToggleType::Checkmark:
        return kCheckmark;
    case MenuToggleType::Radio:
        return kRadio;
    case MenuToggleType::None:
        return kEmpty;
    }
    return kEmpty;
}

const QString& DBusMenuStore::submenuLabel() noexcept
{
    static const QString kSubmenu = QStringLiteral("submenu");
    return kSubmenu;
}

void DBusMenuStore::clear()
{
    for (const DBusMenuRowHandle& h : m_handles) {
        Slot& slot = m_slots[h.index];
        slot.alive = false;
        slot.denseIndex = DBusMenuRowHandle::kInvalidIndex;
        ++slot.generation;
        if (slot.generation == 0) {
            slot.generation = 1;
        }
        m_freeSlots.push_back(h.index);
    }
    m_handles.clear();
    m_hot.clear();
    m_cold.clear();
    m_menuIdToSlot.clear();
}

bool DBusMenuStore::matchesShape(std::span<const DBusMenuRawRow> incoming) const
{
    if (incoming.size() != m_hot.size()) {
        return false;
    }
    for (std::size_t i = 0; i < incoming.size(); ++i) {
        const bool nextHasChildren =
            incoming[i].properties.value(QStringLiteral("children-display")).toString() == QLatin1String("submenu");
        if (m_hot[i].menuId != incoming[i].menuId || m_hot[i].hasChildren != nextHasChildren) {
            return false;
        }
    }
    return true;
}

bool DBusMenuStore::replaceLevel(std::span<const DBusMenuRawRow> incoming)
{
    if (matchesShape(incoming)) {
        for (std::size_t i = 0; i < incoming.size(); ++i) {
            const QString prevIconName = m_cold[i].iconName;
            const QByteArray prevIconData = m_cold[i].iconData;
            const bool prevCacheValid = m_cold[i].iconCacheValid;
            QString prevIconUrl;
            QImage prevIconImage;
            if (prevCacheValid) {
                prevIconUrl = std::move(m_cold[i].cachedIconUrl);
                prevIconImage = std::move(m_cold[i].cachedIconImage);
            }

            m_hot[i].menuId = incoming[i].menuId;
            parseRowFromProps(incoming[i].properties, m_hot[i], m_cold[i]);

            if (prevCacheValid && m_cold[i].iconName == prevIconName && m_cold[i].iconData == prevIconData) {
                m_cold[i].cachedIconUrl = std::move(prevIconUrl);
                m_cold[i].cachedIconImage = std::move(prevIconImage);
                m_cold[i].iconCacheValid = true;
            } else {
                m_cold[i].cachedIconUrl.clear();
                m_cold[i].cachedIconImage = {};
                m_cold[i].cachedIconIsMask = false;
                m_cold[i].iconCacheValid = false;
            }
        }
        return false;
    }

    clear();
    if (incoming.empty()) {
        return true;
    }

    const std::size_t count = incoming.size();
    m_slots.reserve(count);
    m_handles.reserve(count);
    m_hot.reserve(count);
    m_cold.reserve(count);
    m_menuIdToSlot.reserve(static_cast<qsizetype>(count));

    for (std::size_t i = 0; i < count; ++i) {
        uint32_t slotIdx = 0;
        if (!m_freeSlots.empty()) {
            slotIdx = m_freeSlots.back();
            m_freeSlots.pop_back();
        } else {
            slotIdx = static_cast<uint32_t>(m_slots.size());
            m_slots.push_back(Slot{});
        }
        Slot& slot = m_slots[slotIdx];
        slot.denseIndex = static_cast<uint32_t>(i);
        slot.alive = true;

        m_handles.push_back({slotIdx, slot.generation});

        DBusMenuRowHot hot;
        hot.menuId = incoming[i].menuId;
        DBusMenuRowCold cold;
        parseRowFromProps(incoming[i].properties, hot, cold);
        m_hot.push_back(hot);
        m_cold.push_back(std::move(cold));
        // Keep the first row for a given menuId if a peer sends duplicates,
        // matching the previous linear search behavior.
        if (!m_menuIdToSlot.contains(hot.menuId)) {
            m_menuIdToSlot.insert(hot.menuId, slotIdx);
        }
    }
    return true;
}

DBusMenuRowPatchResult DBusMenuStore::applyPropertyUpdate(int32_t menuId, const QVariantMap& props)
{
    const auto it = m_menuIdToSlot.constFind(menuId);
    if (it == m_menuIdToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_slots.size() || !m_slots[slotIdx].alive) {
        return {};
    }
    const uint32_t denseIdx = m_slots[slotIdx].denseIndex;
    DBusMenuRowHot& hot = m_hot[denseIdx];
    DBusMenuRowCold& cold = m_cold[denseIdx];
    DBusMenuRowChangeMask mask;

    for (auto propIt = props.cbegin(); propIt != props.cend(); ++propIt) {
        const QString& key = propIt.key();
        const QVariant& val = propIt.value();
        if (key == QLatin1String("type")) {
            const MenuRowType next = parseRowType(val.toString());
            if (hot.type != next) {
                hot.type = next;
                mask.bits |= DBusMenuRowChangeMask::Type;
            }
        } else if (key == QLatin1String("label")) {
            const QString next = stripMnemonic(val.toString());
            if (cold.label != next) {
                cold.label = next;
                mask.bits |= DBusMenuRowChangeMask::Label;
            }
        } else if (key == QLatin1String("enabled")) {
            const bool next = val.toBool();
            if (hot.enabled != next) {
                hot.enabled = next;
                mask.bits |= DBusMenuRowChangeMask::Enabled;
            }
        } else if (key == QLatin1String("visible")) {
            const bool next = val.toBool();
            if (hot.visible != next) {
                hot.visible = next;
                mask.bits |= DBusMenuRowChangeMask::Visible;
            }
        } else if (key == QLatin1String("icon-name")) {
            const QString next = val.toString();
            if (cold.iconName != next) {
                cold.iconName = next;
                cold.iconCacheValid = false;
                cold.cachedIconUrl.clear();
                cold.cachedIconImage = {};
                mask.bits |= DBusMenuRowChangeMask::Icon;
            }
        } else if (key == QLatin1String("icon-data")) {
            const QByteArray next = val.toByteArray();
            if (cold.iconData != next) {
                cold.iconData = next;
                cold.iconCacheValid = false;
                cold.cachedIconUrl.clear();
                cold.cachedIconImage = {};
                mask.bits |= DBusMenuRowChangeMask::Icon;
            }
        } else if (key == QLatin1String("toggle-type")) {
            const MenuToggleType next = parseToggleType(val.toString());
            if (hot.toggleType != next) {
                hot.toggleType = next;
                mask.bits |= DBusMenuRowChangeMask::ToggleType;
            }
        } else if (key == QLatin1String("toggle-state")) {
            const int8_t next = normalizeToggleState(val.toInt());
            if (hot.toggleState != next) {
                hot.toggleState = next;
                mask.bits |= DBusMenuRowChangeMask::ToggleState;
            }
        } else if (key == QLatin1String("children-display")) {
            const bool next = (val.toString() == QLatin1String("submenu"));
            if (hot.hasChildren != next) {
                hot.hasChildren = next;
                mask.bits |= DBusMenuRowChangeMask::ChildrenDisplay;
            }
        } else if (key == QLatin1String("shortcut")) {
            const QString next = formatShortcutVariant(val);
            if (cold.shortcut != next) {
                cold.shortcut = next;
                mask.bits |= DBusMenuRowChangeMask::Shortcut;
            }
        }
    }

    return {static_cast<int32_t>(denseIdx), mask};
}

DBusMenuRowPatchResult DBusMenuStore::applyPropertyRemovals(int32_t menuId, const QStringList& keys)
{
    const auto it = m_menuIdToSlot.constFind(menuId);
    if (it == m_menuIdToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_slots.size() || !m_slots[slotIdx].alive) {
        return {};
    }
    const uint32_t denseIdx = m_slots[slotIdx].denseIndex;
    DBusMenuRowHot& hot = m_hot[denseIdx];
    DBusMenuRowCold& cold = m_cold[denseIdx];
    DBusMenuRowChangeMask mask;

    for (const QString& key : keys) {
        if (key == QLatin1String("type")) {
            if (hot.type != MenuRowType::Standard) {
                hot.type = MenuRowType::Standard;
                mask.bits |= DBusMenuRowChangeMask::Type;
            }
        } else if (key == QLatin1String("label")) {
            if (!cold.label.isEmpty()) {
                cold.label.clear();
                mask.bits |= DBusMenuRowChangeMask::Label;
            }
        } else if (key == QLatin1String("enabled")) {
            if (!hot.enabled) {
                hot.enabled = true;
                mask.bits |= DBusMenuRowChangeMask::Enabled;
            }
        } else if (key == QLatin1String("visible")) {
            if (!hot.visible) {
                hot.visible = true;
                mask.bits |= DBusMenuRowChangeMask::Visible;
            }
        } else if (key == QLatin1String("icon-name")) {
            if (!cold.iconName.isEmpty()) {
                cold.iconName.clear();
                cold.iconCacheValid = false;
                cold.cachedIconUrl.clear();
                cold.cachedIconImage = {};
                mask.bits |= DBusMenuRowChangeMask::Icon;
            }
        } else if (key == QLatin1String("icon-data")) {
            if (!cold.iconData.isEmpty()) {
                cold.iconData.clear();
                cold.iconCacheValid = false;
                cold.cachedIconUrl.clear();
                cold.cachedIconImage = {};
                mask.bits |= DBusMenuRowChangeMask::Icon;
            }
        } else if (key == QLatin1String("toggle-type")) {
            if (hot.toggleType != MenuToggleType::None) {
                hot.toggleType = MenuToggleType::None;
                mask.bits |= DBusMenuRowChangeMask::ToggleType;
            }
        } else if (key == QLatin1String("toggle-state")) {
            if (hot.toggleState != -1) {
                hot.toggleState = -1;
                mask.bits |= DBusMenuRowChangeMask::ToggleState;
            }
        } else if (key == QLatin1String("children-display")) {
            if (hot.hasChildren) {
                hot.hasChildren = false;
                mask.bits |= DBusMenuRowChangeMask::ChildrenDisplay;
            }
        } else if (key == QLatin1String("shortcut")) {
            if (!cold.shortcut.isEmpty()) {
                cold.shortcut.clear();
                mask.bits |= DBusMenuRowChangeMask::Shortcut;
            }
        }
    }

    return {static_cast<int32_t>(denseIdx), mask};
}

bool DBusMenuStore::isValid(DBusMenuRowHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_slots.size()) {
        return false;
    }
    const Slot& slot = m_slots[handle.index];
    return slot.alive && slot.generation == handle.generation;
}

DBusMenuRowHandle DBusMenuStore::findByMenuId(int32_t menuId) const noexcept
{
    const auto it = m_menuIdToSlot.constFind(menuId);
    if (it == m_menuIdToSlot.constEnd()) {
        return {};
    }
    const uint32_t slotIdx = it.value();
    if (slotIdx >= m_slots.size() || !m_slots[slotIdx].alive) {
        return {};
    }
    return {slotIdx, m_slots[slotIdx].generation};
}

std::optional<std::size_t> DBusMenuStore::denseIndex(DBusMenuRowHandle handle) const noexcept
{
    if (!isValid(handle)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(m_slots[handle.index].denseIndex);
}

std::size_t DBusMenuStore::rowCount() const noexcept
{
    return m_handles.size();
}

std::span<const DBusMenuRowHandle> DBusMenuStore::handles() const noexcept
{
    return m_handles;
}

const DBusMenuRowHot* DBusMenuStore::hotAt(std::size_t denseIdx) const noexcept
{
    return (denseIdx < m_hot.size()) ? &m_hot[denseIdx] : nullptr;
}

const DBusMenuRowCold* DBusMenuStore::coldAt(std::size_t denseIdx) const noexcept
{
    return (denseIdx < m_cold.size()) ? &m_cold[denseIdx] : nullptr;
}

void DBusMenuStore::invalidateIconCaches() noexcept
{
    for (DBusMenuRowCold& cold : m_cold) {
        cold.iconCacheValid = false;
    }
}

void DBusMenuStore::setIconCacheAt(std::size_t denseIdx, const QImage& image, const QString& dataUrl, bool isMask) const
{
    if (denseIdx >= m_cold.size()) {
        return;
    }
    m_cold[denseIdx].cachedIconImage = image;
    m_cold[denseIdx].cachedIconUrl = dataUrl;
    m_cold[denseIdx].cachedIconIsMask = isMask;
    m_cold[denseIdx].iconCacheValid = true;
}

// ---------------------------------------------------------------------------
// TrayPolicyTable
// ---------------------------------------------------------------------------

TrayPolicyTable::TrayPolicyTable() = default;
TrayPolicyTable::~TrayPolicyTable() = default;

TrayPolicyTable::TrayPolicyTable(TrayPolicyTable&& other) noexcept
    : m_order(std::move(other.m_order))
    , m_orderRank(std::move(other.m_orderRank))
    , m_visibility(std::move(other.m_visibility))
    , m_visibilityPolicy(std::move(other.m_visibilityPolicy))
    , m_hot(std::move(other.m_hot))
    , m_cold(std::move(other.m_cold))
    , m_instanceToIndex(std::move(other.m_instanceToIndex))
{
}

TrayPolicyTable& TrayPolicyTable::operator=(TrayPolicyTable&& other) noexcept
{
    if (this == &other) {
        return *this;
    }
    m_order = std::move(other.m_order);
    m_orderRank = std::move(other.m_orderRank);
    m_visibility = std::move(other.m_visibility);
    m_visibilityPolicy = std::move(other.m_visibilityPolicy);
    m_hot = std::move(other.m_hot);
    m_cold = std::move(other.m_cold);
    m_instanceToIndex = std::move(other.m_instanceToIndex);
    return *this;
}

std::optional<TrayVisibilityPolicy> TrayPolicyTable::parseVisibilityPolicy(const QString& value) noexcept
{
    if (value == QLatin1String("auto")) {
        return TrayVisibilityPolicy::Auto;
    }
    if (value == QLatin1String("pinned")) {
        return TrayVisibilityPolicy::Pinned;
    }
    if (value == QLatin1String("overflow")) {
        return TrayVisibilityPolicy::Overflow;
    }
    if (value == QLatin1String("hidden")) {
        return TrayVisibilityPolicy::Hidden;
    }
    return std::nullopt;
}

const QString& TrayPolicyTable::visibilityPolicyLabel(TrayVisibilityPolicy policy) noexcept
{
    static const QString kAuto = QStringLiteral("auto");
    static const QString kPinned = QStringLiteral("pinned");
    static const QString kOverflow = QStringLiteral("overflow");
    static const QString kHidden = QStringLiteral("hidden");
    switch (policy) {
    case TrayVisibilityPolicy::Pinned:
        return kPinned;
    case TrayVisibilityPolicy::Overflow:
        return kOverflow;
    case TrayVisibilityPolicy::Hidden:
        return kHidden;
    case TrayVisibilityPolicy::Auto:
        return kAuto;
    }
    return kAuto;
}

QString TrayPolicyTable::makePreferenceKey(const QString& itemId, const QString& title, const QString& dbusPath)
{
    const QString trimmedId = itemId.trimmed();
    if (!trimmedId.isEmpty()) {
        return QStringLiteral("id:") + trimmedId;
    }
    return QStringLiteral("fallback:") + title.trimmed().toCaseFolded() + QLatin1Char('|') + dbusPath;
}

QString TrayPolicyTable::makeInstanceKey(const QString& dbusService, const QString& dbusPath)
{
    return dbusService + QLatin1Char('|') + dbusPath;
}

bool TrayPolicyTable::setOrder(const QStringList& order)
{
    QStringList normalized;
    normalized.reserve(order.size());
    QHash<QString, uint32_t> rankMap;
    rankMap.reserve(order.size());

    for (const QString& key : order) {
        if (key.isEmpty() || rankMap.contains(key)) {
            continue;
        }
        rankMap.insert(key, static_cast<uint32_t>(normalized.size()));
        normalized.append(key);
    }
    if (m_order == normalized) {
        return false;
    }
    m_order = std::move(normalized);
    m_orderRank = std::move(rankMap);
    return true;
}

const QStringList& TrayPolicyTable::order() const noexcept
{
    return m_order;
}

uint32_t TrayPolicyTable::rankForPreference(const QString& preferenceKey) const noexcept
{
    const auto it = m_orderRank.constFind(preferenceKey);
    return (it == m_orderRank.constEnd()) ? std::numeric_limits<uint32_t>::max() : it.value();
}

bool TrayPolicyTable::setVisibility(const QVariantMap& visibility)
{
    QVariantMap normalized;
    QHash<QString, TrayVisibilityPolicy> policyMap;
    policyMap.reserve(visibility.size());

    for (auto it = visibility.cbegin(); it != visibility.cend(); ++it) {
        if (it.key().isEmpty()) {
            continue;
        }
        if (const auto parsed = parseVisibilityPolicy(it.value().toString())) {
            normalized.insert(it.key(), visibilityPolicyLabel(*parsed));
            policyMap.insert(it.key(), *parsed);
        }
    }
    if (m_visibility == normalized) {
        return false;
    }
    m_visibility = std::move(normalized);
    m_visibilityPolicy = std::move(policyMap);
    return true;
}

const QVariantMap& TrayPolicyTable::visibility() const noexcept
{
    return m_visibility;
}

TrayVisibilityPolicy TrayPolicyTable::policyForPreference(const QString& preferenceKey) const noexcept
{
    const auto it = m_visibilityPolicy.constFind(preferenceKey);
    return (it == m_visibilityPolicy.constEnd()) ? TrayVisibilityPolicy::Auto : it.value();
}

void TrayPolicyTable::clearEntries()
{
    m_hot.clear();
    m_cold.clear();
    m_instanceToIndex.clear();
}

void TrayPolicyTable::reserveEntries(std::size_t capacity)
{
    m_hot.reserve(capacity);
    m_cold.reserve(capacity);
    m_instanceToIndex.reserve(static_cast<qsizetype>(capacity));
}

void TrayPolicyTable::appendEntry(const TrayEntryHot& hot, TrayEntryCold cold)
{
    const std::size_t nextSize = m_hot.size() + 1;
    growGeometric(m_hot, nextSize);
    growGeometric(m_cold, nextSize);
    const uint32_t idx = static_cast<uint32_t>(m_hot.size());
    if (!m_instanceToIndex.contains(cold.instanceKey)) {
        m_instanceToIndex.insert(cold.instanceKey, idx);
    }
    m_hot.push_back(hot);
    m_cold.push_back(std::move(cold));
}

void TrayPolicyTable::setHotAt(std::size_t index, const TrayEntryHot& hot) noexcept
{
    if (index < m_hot.size()) {
        m_hot[index] = hot;
    }
}

void TrayPolicyTable::updateEntry(std::size_t index, const TrayEntryHot& hot, TrayEntryCold cold)
{
    if (index >= m_hot.size()) {
        return;
    }
    const bool instanceChanged = (m_cold[index].instanceKey != cold.instanceKey);
    m_hot[index] = hot;
    m_cold[index] = std::move(cold);
    if (instanceChanged) {
        rebuildInstanceIndex();
    }
}

void TrayPolicyTable::eraseEntries(std::span<const uint32_t> ascendingIndices)
{
    if (ascendingIndices.empty() || m_hot.empty()) {
        return;
    }
    std::size_t write = 0;
    std::size_t remPos = 0;
    for (std::size_t read = 0; read < m_hot.size(); ++read) {
        while (remPos < ascendingIndices.size() && ascendingIndices[remPos] < read) {
            ++remPos;
        }
        if (remPos < ascendingIndices.size() && ascendingIndices[remPos] == read) {
            ++remPos;
            continue;
        }
        if (write != read) {
            m_hot[write] = m_hot[read];
            m_cold[write] = std::move(m_cold[read]);
        }
        ++write;
    }
    m_hot.resize(write);
    m_cold.resize(write);
    rebuildInstanceIndex();
}

void TrayPolicyTable::recomputeRanksAndPolicies()
{
    for (std::size_t i = 0; i < m_hot.size(); ++i) {
        const QString& prefKey = m_cold[i].preferenceKey;
        m_hot[i].orderRank = rankForPreference(prefKey);
        const TrayVisibilityPolicy nextPolicy = policyForPreference(prefKey);
        if (m_hot[i].visibility != nextPolicy || !m_cold[i].payload.contains(QLatin1String("visibility"))) {
            m_hot[i].visibility = nextPolicy;
            m_cold[i].payload.insert(QStringLiteral("visibility"), visibilityPolicyLabel(nextPolicy));
        }
    }
}

std::size_t TrayPolicyTable::entryCount() const noexcept
{
    return m_hot.size();
}

const TrayEntryHot& TrayPolicyTable::hotAt(std::size_t index) const noexcept
{
    return m_hot[index];
}

const TrayEntryCold& TrayPolicyTable::coldAt(std::size_t index) const noexcept
{
    return m_cold[index];
}

TrayEntryCold& TrayPolicyTable::mutableColdAt(std::size_t index) noexcept
{
    return m_cold[index];
}

void TrayPolicyTable::computeLayout(int maximumBarIcons, bool attentionPromotion,
                                    std::pmr::vector<uint32_t>& sortedIndicesOut,
                                    std::pmr::vector<uint32_t>& barIndicesOut,
                                    std::pmr::vector<uint32_t>& overflowIndicesOut) const
{
    const std::size_t n = m_hot.size();
    sortedIndicesOut.clear();
    barIndicesOut.clear();
    overflowIndicesOut.clear();
    if (n == 0) {
        return;
    }

    sortedIndicesOut.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        sortedIndicesOut[i] = static_cast<uint32_t>(i);
    }
    std::sort(sortedIndicesOut.begin(), sortedIndicesOut.end(), [this](uint32_t a, uint32_t b) {
        const TrayEntryHot& ha = m_hot[a];
        const TrayEntryHot& hb = m_hot[b];
        if (ha.orderRank != hb.orderRank) {
            return ha.orderRank < hb.orderRank;
        }
        if (ha.sourceOrder != hb.sourceOrder) {
            return ha.sourceOrder < hb.sourceOrder;
        }
        return a < b;
    });

    std::array<std::byte, 512> flagBuf;
    std::pmr::monotonic_buffer_resource flagArena(flagBuf.data(), flagBuf.size());
    std::pmr::vector<uint8_t> inBarFlag(n, 0, &flagArena);

    const std::size_t maxBar = static_cast<std::size_t>(std::max(0, maximumBarIcons));
    barIndicesOut.reserve(std::min(maxBar, n));
    overflowIndicesOut.reserve(n);

    const auto tryAddToBar = [&](uint32_t idx) {
        if (barIndicesOut.size() >= maxBar || inBarFlag[idx] != 0) {
            return;
        }
        // Preserve deduplication by instanceKey if two source rows share one.
        const QString& inst = m_cold[idx].instanceKey;
        for (const uint32_t existing : barIndicesOut) {
            if (m_cold[existing].instanceKey == inst) {
                return;
            }
        }
        inBarFlag[idx] = 1;
        barIndicesOut.push_back(idx);
    };

    if (attentionPromotion) {
        for (const uint32_t idx : sortedIndicesOut) {
            const TrayEntryHot& h = m_hot[idx];
            if (h.attention && h.visibility != TrayVisibilityPolicy::Hidden
                && h.visibility != TrayVisibilityPolicy::Overflow) {
                tryAddToBar(idx);
            }
        }
    }
    for (const uint32_t idx : sortedIndicesOut) {
        if (m_hot[idx].visibility == TrayVisibilityPolicy::Pinned) {
            tryAddToBar(idx);
        }
    }
    for (const uint32_t idx : sortedIndicesOut) {
        if (m_hot[idx].visibility == TrayVisibilityPolicy::Hidden || inBarFlag[idx] != 0) {
            continue;
        }
        // Match the previous inBar QSet<QString> check for duplicate instanceKeys.
        const QString& inst = m_cold[idx].instanceKey;
        bool instanceAlreadyInBar = false;
        for (const uint32_t existing : barIndicesOut) {
            if (m_cold[existing].instanceKey == inst) {
                instanceAlreadyInBar = true;
                break;
            }
        }
        if (!instanceAlreadyInBar) {
            overflowIndicesOut.push_back(idx);
        }
    }
}

std::optional<std::size_t> TrayPolicyTable::findByInstanceKey(const QString& key) const noexcept
{
    const auto it = m_instanceToIndex.constFind(key);
    if (it == m_instanceToIndex.constEnd()) {
        return std::nullopt;
    }
    const uint32_t idx = it.value();
    if (idx >= m_cold.size()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(idx);
}

void TrayPolicyTable::rebuildInstanceIndex()
{
    m_instanceToIndex.clear();
    m_instanceToIndex.reserve(static_cast<qsizetype>(m_cold.size()));
    for (std::size_t i = 0; i < m_cold.size(); ++i) {
        if (!m_instanceToIndex.contains(m_cold[i].instanceKey)) {
            m_instanceToIndex.insert(m_cold[i].instanceKey, static_cast<uint32_t>(i));
        }
    }
}

} // namespace PhosphorServiceSni
