// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePipeWire/PipeWireStore.h>

#include "pipewireinternal_p.h"

#include <QLatin1String>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace PhosphorServicePipeWire {

namespace {

constexpr QLatin1String kAudioSinkLiteral("Audio/Sink");
constexpr QLatin1String kAudioSourceLiteral("Audio/Source");
// The class of a microphone that a filter makes, for example a noise filter. It is a source as each other one.
constexpr QLatin1String kVirtualSourceLiteral("Audio/Source/Virtual");
constexpr QLatin1String kStreamOutputAudioLiteral("Stream/Output/Audio");
constexpr QLatin1String kStreamInputAudioLiteral("Stream/Input/Audio");

bool computeCanMove(const QHash<QString, QString>& props)
{
    const auto it = props.constFind(QStringLiteral("node.dont-move"));
    if (it == props.constEnd()) {
        return true;
    }
    const QString& value = it.value();
    return value != QLatin1String("true") && value != QLatin1String("1");
}

QString computeDisplayName(const QString& nick, const QString& description, const QString& name)
{
    if (!nick.isEmpty()) {
        return nick;
    }
    if (!description.isEmpty()) {
        return description;
    }
    return name;
}

QString computeIconName(const QHash<QString, QString>& props)
{
    const auto appIt = props.constFind(QStringLiteral("application.icon-name"));
    if (appIt != props.constEnd()) {
        return appIt.value();
    }
    const auto devIt = props.constFind(QStringLiteral("device.icon-name"));
    if (devIt != props.constEnd()) {
        return devIt.value();
    }
    return {};
}

QString computeEffectiveTarget(bool hasTarget, const QString& target, const QHash<QString, QString>& props)
{
    if (hasTarget) {
        return target;
    }
    const auto it = props.constFind(QStringLiteral("target.object"));
    return it != props.constEnd() ? it.value() : QString();
}

} // namespace

PwMediaClass mediaClassFromString(QStringView value) noexcept
{
    if (value == kAudioSinkLiteral) {
        return PwMediaClass::AudioSink;
    }
    if (value == kAudioSourceLiteral || value == kVirtualSourceLiteral) {
        return PwMediaClass::AudioSource;
    }
    if (value == kStreamOutputAudioLiteral) {
        return PwMediaClass::StreamOutputAudio;
    }
    if (value == kStreamInputAudioLiteral) {
        return PwMediaClass::StreamInputAudio;
    }
    return PwMediaClass::Unknown;
}

PwMediaClass mediaClassFromUtf8(const char* value) noexcept
{
    if (!value) {
        return PwMediaClass::Unknown;
    }
    if (std::strcmp(value, "Audio/Sink") == 0) {
        return PwMediaClass::AudioSink;
    }
    if (std::strcmp(value, "Audio/Source") == 0 || std::strcmp(value, "Audio/Source/Virtual") == 0) {
        return PwMediaClass::AudioSource;
    }
    if (std::strcmp(value, "Stream/Output/Audio") == 0) {
        return PwMediaClass::StreamOutputAudio;
    }
    if (std::strcmp(value, "Stream/Input/Audio") == 0) {
        return PwMediaClass::StreamInputAudio;
    }
    return PwMediaClass::Unknown;
}

QString mediaClassToString(PwMediaClass mediaClass)
{
    switch (mediaClass) {
    case PwMediaClass::AudioSink:
        return QStringLiteral("Audio/Sink");
    case PwMediaClass::AudioSource:
        return QStringLiteral("Audio/Source");
    case PwMediaClass::StreamOutputAudio:
        return QStringLiteral("Stream/Output/Audio");
    case PwMediaClass::StreamInputAudio:
        return QStringLiteral("Stream/Input/Audio");
    case PwMediaClass::Unknown:
        return {};
    }
    return {};
}

uint32_t PipeWireStore::denseIndex(PwNodeHandle handle) const noexcept
{
    if (!handle.isValid() || handle.index >= m_generations.size()) {
        return kInvalidDense;
    }
    if (m_generations[handle.index] != handle.generation) {
        return kInvalidDense;
    }
    return m_slotToDense[handle.index];
}

PwNodeHandle PipeWireStore::addNode(quint32 pwId, const QString& mediaClass)
{
    if (m_idToSlot.contains(pwId)) {
        return {};
    }

    uint32_t slotIndex = 0;
    if (!m_freeList.empty()) {
        slotIndex = m_freeList.back();
        m_freeList.pop_back();
    } else {
        slotIndex = static_cast<uint32_t>(m_generations.size());
        m_generations.push_back(1u);
        m_slotToDense.push_back(kInvalidDense);
    }

    const uint32_t generation = m_generations[slotIndex];
    const PwNodeHandle handle{slotIndex, generation};
    const uint32_t dense = static_cast<uint32_t>(m_denseHandles.size());

    const PwMediaClass tagged = mediaClassFromString(mediaClass);
    PwNodeHot hotRecord{};
    hotRecord.pwId = pwId;
    hotRecord.mediaClass = tagged;
    hotRecord.flags = PwNodeFlagCanMove;

    PwNodeCold coldRecord{};
    coldRecord.mediaClassString = tagged != PwMediaClass::Unknown ? mediaClassToString(tagged) : mediaClass;

    m_denseHandles.push_back(handle);
    m_hot.push_back(hotRecord);
    m_cold.push_back(std::move(coldRecord));
    m_slotToDense[slotIndex] = dense;
    m_idToSlot.insert(pwId, slotIndex);
    return handle;
}

bool PipeWireStore::removeNode(PwNodeHandle handle)
{
    const uint32_t dense = denseIndex(handle);
    if (dense == kInvalidDense) {
        return false;
    }

    const quint32 pwId = m_hot[dense].pwId;
    m_idToSlot.remove(pwId);
    m_pendingTargets.remove(pwId);

    const uint32_t lastDense = static_cast<uint32_t>(m_denseHandles.size() - 1);
    if (dense != lastDense) {
        const PwNodeHandle movedHandle = m_denseHandles[lastDense];
        m_denseHandles[dense] = movedHandle;
        m_hot[dense] = m_hot[lastDense];
        m_cold[dense] = std::move(m_cold[lastDense]);
        m_slotToDense[movedHandle.index] = dense;
    }

    m_denseHandles.pop_back();
    m_hot.pop_back();
    m_cold.pop_back();

    m_slotToDense[handle.index] = kInvalidDense;
    uint32_t nextGen = m_generations[handle.index] + 1u;
    if (nextGen == 0u) {
        nextGen = 1u;
    }
    m_generations[handle.index] = nextGen;
    m_freeList.push_back(handle.index);
    return true;
}

void PipeWireStore::clearNodes()
{
    for (const PwNodeHandle handle : m_denseHandles) {
        m_slotToDense[handle.index] = kInvalidDense;
        uint32_t nextGen = m_generations[handle.index] + 1u;
        if (nextGen == 0u) {
            nextGen = 1u;
        }
        m_generations[handle.index] = nextGen;
        m_freeList.push_back(handle.index);
    }
    m_denseHandles.clear();
    m_hot.clear();
    m_cold.clear();
    m_idToSlot.clear();
    m_pendingTargets.clear();
}

void PipeWireStore::clear()
{
    clearNodes();
    m_defaultSinkName.clear();
    m_defaultSourceName.clear();
}

namespace Detail {

PwNodeChangeMask applyHotColdInfo(PwNodeHot& hotRecord, PwNodeCold& coldRecord, QHash<QString, QString> props)
{
    const auto findProp = [&props](const QString& key) -> QString {
        const auto it = props.constFind(key);
        return it != props.constEnd() ? it.value() : QString();
    };

    const QString newName = findProp(QStringLiteral("node.name"));
    const QString newNick = findProp(QStringLiteral("node.nick"));
    QString newDescription = findProp(QStringLiteral("node.description"));
    if (newDescription.isEmpty()) {
        newDescription = findProp(QStringLiteral("device.description"));
    }

    PwNodeChangeMask changes = PwNodeChangeNone;
    if (coldRecord.name != newName) {
        coldRecord.name = newName;
        changes |= PwNodeChangeInfo | PwNodeChangeDisplay | PwNodeChangeDefaultKey;
    }
    if (coldRecord.nick != newNick) {
        coldRecord.nick = newNick;
        changes |= PwNodeChangeInfo | PwNodeChangeDisplay;
    }
    if (coldRecord.description != newDescription) {
        coldRecord.description = newDescription;
        changes |= PwNodeChangeInfo | PwNodeChangeDisplay;
    }

    const QString newDisplay = computeDisplayName(coldRecord.nick, coldRecord.description, coldRecord.name);
    if (coldRecord.displayName != newDisplay) {
        coldRecord.displayName = newDisplay;
        changes |= PwNodeChangeDisplay;
    }

    if (coldRecord.properties != props) {
        coldRecord.mediaName = findProp(QStringLiteral("media.name"));
        coldRecord.applicationName = findProp(QStringLiteral("application.name"));
        coldRecord.iconName = computeIconName(props);
        coldRecord.serial = findProp(QStringLiteral("object.serial"));
        if (computeCanMove(props)) {
            hotRecord.flags |= PwNodeFlagCanMove;
        } else {
            hotRecord.flags &= static_cast<uint8_t>(~PwNodeFlagCanMove);
        }
        coldRecord.effectiveTarget = computeEffectiveTarget(hotRecord.hasTarget(), coldRecord.target, props);
        coldRecord.properties = std::move(props);
        changes |= PwNodeChangeInfo;
    }

    return changes;
}

qreal loudestChannel(const QList<qreal>& volumes)
{
    qreal loudest = 0.0;
    for (const qreal volume : volumes) {
        if (std::isfinite(volume)) {
            loudest = std::max(loudest, volume);
        }
    }
    return loudest;
}

PwNodeChangeMask applyHotColdProps(PwNodeHot& hotRecord, PwNodeCold& coldRecord, int channelCount, QList<qreal> volumes,
                                   bool muted)
{
    const quint32 newChannelCount = channelCount < 0 ? 0u : static_cast<quint32>(channelCount);
    Q_ASSERT(static_cast<quint32>(volumes.size()) == newChannelCount);
    const quint32 safeChannelCount = qMin(newChannelCount, static_cast<quint32>(volumes.size()));

    PwNodeChangeMask changes = PwNodeChangeNone;
    if (hotRecord.channelCount != safeChannelCount) {
        hotRecord.channelCount = safeChannelCount;
        changes |= PwNodeChangeProps;
    }
    if (coldRecord.volumes != volumes) {
        coldRecord.volumes = std::move(volumes);
        if (loudestChannel(coldRecord.volumes) > 0.0) {
            coldRecord.balance = coldRecord.volumes;
        }
        changes |= PwNodeChangeProps;
    }
    if (hotRecord.muted() != muted) {
        if (muted) {
            hotRecord.flags |= PwNodeFlagMuted;
        } else {
            hotRecord.flags &= static_cast<uint8_t>(~PwNodeFlagMuted);
        }
        changes |= PwNodeChangeProps;
    }
    return changes;
}

PwNodeChangeMask applyHotColdRunning(PwNodeHot& hotRecord, bool running) noexcept
{
    if (hotRecord.running() == running) {
        return PwNodeChangeNone;
    }
    if (running) {
        hotRecord.flags |= PwNodeFlagRunning;
    } else {
        hotRecord.flags &= static_cast<uint8_t>(~PwNodeFlagRunning);
    }
    return PwNodeChangeInfo;
}

PwNodeChangeMask applyHotColdTarget(PwNodeHot& hotRecord, PwNodeCold& coldRecord, const QString& target, bool present)
{
    if (coldRecord.target == target && hotRecord.hasTarget() == present) {
        return PwNodeChangeNone;
    }
    coldRecord.target = target;
    if (present) {
        hotRecord.flags |= PwNodeFlagHasTarget;
    } else {
        hotRecord.flags &= static_cast<uint8_t>(~PwNodeFlagHasTarget);
    }
    coldRecord.effectiveTarget = computeEffectiveTarget(present, coldRecord.target, coldRecord.properties);
    return PwNodeChangeInfo;
}

} // namespace Detail

PwNodeChangeMask PipeWireStore::updateInfo(PwNodeHandle handle, QHash<QString, QString> props)
{
    const uint32_t dense = denseIndex(handle);
    if (dense == kInvalidDense) {
        return PwNodeChangeNone;
    }
    return Detail::applyHotColdInfo(m_hot[dense], m_cold[dense], std::move(props));
}

PwNodeChangeMask PipeWireStore::updateProps(PwNodeHandle handle, int channelCount, QList<qreal> volumes, bool muted)
{
    const uint32_t dense = denseIndex(handle);
    if (dense == kInvalidDense) {
        return PwNodeChangeNone;
    }
    return Detail::applyHotColdProps(m_hot[dense], m_cold[dense], channelCount, std::move(volumes), muted);
}

PwNodeChangeMask PipeWireStore::updateRunning(PwNodeHandle handle, bool running)
{
    const uint32_t dense = denseIndex(handle);
    if (dense == kInvalidDense) {
        return PwNodeChangeNone;
    }
    return Detail::applyHotColdRunning(m_hot[dense], running);
}

PwNodeChangeMask PipeWireStore::updateTarget(PwNodeHandle handle, const QString& target, bool present)
{
    const uint32_t dense = denseIndex(handle);
    if (dense == kInvalidDense) {
        return PwNodeChangeNone;
    }
    return Detail::applyHotColdTarget(m_hot[dense], m_cold[dense], target, present);
}

PwNodeChangeMask PipeWireStore::setPendingOrLiveTarget(quint32 pwId, const QString& target, bool present,
                                                       PwNodeHandle* outHandle)
{
    const PwNodeHandle handle = findByPwId(pwId);
    if (outHandle) {
        *outHandle = handle;
    }
    if (!handle.isValid()) {
        if (present) {
            m_pendingTargets.insert(pwId, target);
        } else {
            m_pendingTargets.remove(pwId);
        }
        return PwNodeChangeNone;
    }
    m_pendingTargets.remove(pwId);
    return updateTarget(handle, target, present);
}

bool PipeWireStore::takePendingTarget(quint32 pwId, QString& outTarget)
{
    const auto it = m_pendingTargets.find(pwId);
    if (it == m_pendingTargets.end()) {
        return false;
    }
    outTarget = std::move(it.value());
    m_pendingTargets.erase(it);
    return true;
}

bool PipeWireStore::pendingTarget(quint32 pwId, QString& outTarget) const
{
    const auto it = m_pendingTargets.constFind(pwId);
    if (it == m_pendingTargets.constEnd()) {
        return false;
    }
    outTarget = it.value();
    return true;
}

void PipeWireStore::clearAllTargets(std::pmr::vector<PwNodeHandle>& outChanged)
{
    m_pendingTargets.clear();
    const std::size_t n = m_denseHandles.size();
    for (std::size_t i = 0; i < n; ++i) {
        PwNodeHot& hotRecord = m_hot[i];
        PwNodeCold& coldRecord = m_cold[i];
        if (!hotRecord.hasTarget() && coldRecord.target.isEmpty()) {
            continue;
        }
        coldRecord.target.clear();
        hotRecord.flags &= static_cast<uint8_t>(~PwNodeFlagHasTarget);
        coldRecord.effectiveTarget = computeEffectiveTarget(false, coldRecord.target, coldRecord.properties);
        outChanged.push_back(m_denseHandles[i]);
    }
}

bool PipeWireStore::setDefaultSinkName(QString name)
{
    if (m_defaultSinkName == name) {
        return false;
    }
    m_defaultSinkName = std::move(name);
    return true;
}

bool PipeWireStore::setDefaultSourceName(QString name)
{
    if (m_defaultSourceName == name) {
        return false;
    }
    m_defaultSourceName = std::move(name);
    return true;
}

bool PipeWireStore::contains(PwNodeHandle handle) const noexcept
{
    return denseIndex(handle) != kInvalidDense;
}

PwNodeHandle PipeWireStore::findByPwId(quint32 pwId) const noexcept
{
    const auto it = m_idToSlot.constFind(pwId);
    if (it == m_idToSlot.constEnd()) {
        return {};
    }
    const uint32_t slot = it.value();
    if (slot >= m_generations.size() || m_slotToDense[slot] == kInvalidDense) {
        return {};
    }
    return PwNodeHandle{slot, m_generations[slot]};
}

const PwNodeHot* PipeWireStore::hot(PwNodeHandle handle) const noexcept
{
    const uint32_t dense = denseIndex(handle);
    return dense != kInvalidDense ? &m_hot[dense] : nullptr;
}

const PwNodeCold* PipeWireStore::cold(PwNodeHandle handle) const noexcept
{
    const uint32_t dense = denseIndex(handle);
    return dense != kInvalidDense ? &m_cold[dense] : nullptr;
}

PwNodeHandle PipeWireStore::resolveDefaultForClass(PwMediaClass targetClass, QStringView targetName) const noexcept
{
    if (targetName.isEmpty()) {
        return {};
    }
    PwNodeHandle best{};
    uint32_t bestId = UINT32_MAX;
    const std::size_t n = m_denseHandles.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (m_hot[i].mediaClass != targetClass) {
            continue;
        }
        if (m_cold[i].name != targetName) {
            continue;
        }
        if (!best.isValid() || m_hot[i].pwId < bestId) {
            best = m_denseHandles[i];
            bestId = m_hot[i].pwId;
        }
    }
    return best;
}

PwNodeHandle PipeWireStore::resolveDefaultSink() const noexcept
{
    return resolveDefaultForClass(PwMediaClass::AudioSink, m_defaultSinkName);
}

PwNodeHandle PipeWireStore::resolveDefaultSource() const noexcept
{
    return resolveDefaultForClass(PwMediaClass::AudioSource, m_defaultSourceName);
}

QString PipeWireStore::findSinkSerialByName(QStringView nodeName) const
{
    if (nodeName.isEmpty()) {
        return {};
    }
    const std::size_t n = m_denseHandles.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (m_hot[i].mediaClass != PwMediaClass::AudioSink) {
            continue;
        }
        if (m_cold[i].name == nodeName) {
            return m_cold[i].serial;
        }
    }
    return {};
}

void PipeWireStore::queryByMediaClasses(PwMediaClassMask mask, std::span<const QString> customClasses,
                                        std::pmr::vector<PwNodeHandle>& out) const
{
    if (mask == kMediaClassNone && customClasses.empty()) {
        return;
    }
    const std::size_t n = m_denseHandles.size();
    for (std::size_t i = 0; i < n; ++i) {
        const PwMediaClass cls = m_hot[i].mediaClass;
        if (cls != PwMediaClass::Unknown) {
            if ((mediaClassBit(cls) & mask) != 0) {
                out.push_back(m_denseHandles[i]);
            }
            continue;
        }
        if (!customClasses.empty()) {
            const QString& str = m_cold[i].mediaClassString;
            if (std::find(customClasses.begin(), customClasses.end(), str) != customClasses.end()) {
                out.push_back(m_denseHandles[i]);
            }
        }
    }
}

void PipeWireStore::queryAll(std::pmr::vector<PwNodeHandle>& out) const
{
    out.insert(out.end(), m_denseHandles.begin(), m_denseHandles.end());
}

} // namespace PhosphorServicePipeWire
