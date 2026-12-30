// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "hidings.h"

#include "nametext.h"

#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <vector>

namespace PhosphorServiceFiles {

namespace {

struct Hidings
{
    QMutex mutex;
    std::vector<QString> keys;
    std::vector<HidingWatch*> watches;
};

/// Never destroyed, because a thread that hangs in the disk can come back during the exit.
Hidings& shared()
{
    static auto* const hidings = new Hidings;
    return *hidings;
}

} // namespace

Hiding::Hiding(const QByteArray& name)
    : m_key(caseKey(name))
{
    Hidings& hidings = shared();
    const QMutexLocker lock(&hidings.mutex);
    hidings.keys.push_back(m_key);
    for (HidingWatch* const watch : hidings.watches) {
        watch->m_wasHidden = watch->m_wasHidden || watch->m_key == m_key;
    }
}

Hiding::~Hiding()
{
    Hidings& hidings = shared();
    const QMutexLocker lock(&hidings.mutex);
    // Two objects can empty at once, so the same name can be there twice.
    hidings.keys.erase(std::ranges::find(hidings.keys, m_key));
}

HidingWatch::HidingWatch(const QByteArray& name)
    : m_key(caseKey(name))
{
    Hidings& hidings = shared();
    const QMutexLocker lock(&hidings.mutex);
    m_wasHidden = std::ranges::contains(hidings.keys, m_key);
    hidings.watches.push_back(this);
}

HidingWatch::~HidingWatch()
{
    Hidings& hidings = shared();
    const QMutexLocker lock(&hidings.mutex);
    std::erase(hidings.watches, this);
}

bool HidingWatch::wasHidden() const
{
    const QMutexLocker lock(&shared().mutex);
    return m_wasHidden;
}

} // namespace PhosphorServiceFiles
