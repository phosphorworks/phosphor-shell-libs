// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashwatcher.h"

#include "nametext.h"
#include "trashgate.h"

#include <QSocketNotifier>

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <utility>

#include <fcntl.h>
#include <sys/inotify.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

/// The first change opens the window, and later ones do not extend it.
constexpr int kChangeWindowMs = 100;

constexpr uint32_t kChangeMask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB | IN_CLOSE_WRITE
    | IN_DELETE_SELF | IN_MOVE_SELF | IN_EXCL_UNLINK;

/// The most reads in one activation of the notifier. Events that still wait
/// activate it again.
constexpr int kMaxReads = 16;

QByteArray pathOf(const Descriptor& folder)
{
    return "/proc/self/fd/" + QByteArray::number(folder.get());
}

} // namespace

TrashWatcher::TrashWatcher(TrashEnvironment environment, std::shared_ptr<const std::atomic<bool>> canceled)
    : m_environment(std::move(environment))
    , m_canceled(std::move(canceled))
    , m_scanTimer(this)
{
    m_scanTimer.setSingleShot(true);
    m_scanTimer.setInterval(kChangeWindowMs);
    connect(&m_scanTimer, &QTimer::timeout, this, &TrashWatcher::scan);
}

TrashWatcher::~TrashWatcher() = default;

void TrashWatcher::open()
{
    m_inotify = Descriptor(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC));
    if (m_inotify.isValid()) {
        m_changes = std::make_unique<QSocketNotifier>(m_inotify.get(), QSocketNotifier::Read);
        connect(m_changes.get(), &QSocketNotifier::activated, this, &TrashWatcher::readEvents);
    }
    m_mounts = Descriptor(::openat(AT_FDCWD, m_environment.mounts.constData(), O_RDONLY | O_CLOEXEC));
    if (m_mounts.isValid()) {
        m_mountChanges = std::make_unique<QSocketNotifier>(m_mounts.get(), QSocketNotifier::Exception);
        connect(m_mountChanges.get(), &QSocketNotifier::activated, &m_scanTimer, [this] {
            if (!m_scanTimer.isActive()) {
                m_scanTimer.start();
            }
        });
    }
}

void TrashWatcher::scan()
{
    m_scanTimer.stop();
    if (*m_canceled) {
        return;
    }
    if (!m_inotify.isValid()) {
        open();
    }
    // The watches come first, so that a change after the count gives an event.
    watchAll();
    qint64 count = 0;
    const AllTrash all = openEachTrash(m_environment);
    for (const TrashFolder& trash : all.folders) {
        const Listing listing = openListing(trash.files.get());
        while (listing && nextName(listing)) {
            if (*m_canceled) {
                return;
            }
            ++count;
        }
    }
    Q_EMIT counted(count);
}

void TrashWatcher::watch(const QByteArray& path, const QByteArray& name, Watches& watches)
{
    const int number = ::inotify_add_watch(m_inotify.get(), path.constData(), kChangeMask);
    if (number < 0) {
        m_watchError = errno;
        return;
    }
    watches[number].append(name);
}

/// Watches each folder from the nearest one that is there down to the entries.
void TrashWatcher::watchPlace(const TrashPlace& place, Watches& watches)
{
    // A link on the disk is no part of a trash, so the way starts at its top.
    const QByteArray& start = place.top.isEmpty() ? place.parent : place.top;
    auto nearest = nearestFolder(start);
    if (!nearest) {
        return;
    }
    QByteArrayList way = nearest->missing;
    if (place.parent != start) {
        way += place.parent.sliced(place.parent.lastIndexOf('/') + 1);
    }
    way += {place.name, kFilesFolder, QByteArray()};
    for (const QByteArray& name : way) {
        watch(pathOf(nearest->folder), name, watches);
        auto next = name.isEmpty() ? std::unexpected(ENOENT) : TrashGate::openIn(nearest->folder, name);
        if (!next) {
            return;
        }
        nearest->folder = std::move(*next);
    }
}

void TrashWatcher::watchAll()
{
    Watches watches;
    m_watchError = m_inotify.isValid() ? 0 : EMFILE;
    if (m_inotify.isValid()) {
        // The list of the kernel gives no event here. In a test it is a file.
        watch(m_environment.mounts, {}, watches);
        for (const TrashPlace& place : trashPlaces(m_environment)) {
            watchPlace(place, watches);
        }
    }
    for (auto old = m_watches.cbegin(); old != m_watches.cend(); ++old) {
        if (!watches.contains(old.key())) {
            ::inotify_rm_watch(m_inotify.get(), old.key());
        }
    }
    m_watches = std::move(watches);
    // The user may not read each disk, and has no trash there.
    const bool isFault = m_watchError != 0 && m_watchError != EACCES && m_watchError != ENOENT;
    if (isFault && !m_warned) {
        Q_EMIT failed(QStringLiteral("The changes of the trash cannot be followed: ") + errorText(m_watchError));
    }
    m_warned = isFault;
}

void TrashWatcher::readEvents()
{
    alignas(inotify_event) char buffer[16 * 1024];
    for (int i = 0; i < kMaxReads; ++i) {
        const ssize_t length = ::read(m_inotify.get(), buffer, sizeof buffer);
        if (length <= 0) {
            return;
        }
        for (ssize_t offset = 0; offset < length;) {
            inotify_event event{};
            std::memcpy(&event, buffer + offset, sizeof event);
            const char* const text = buffer + offset + sizeof event;
            const QByteArray name = event.len > 0 ? QByteArray(text) : QByteArray();
            offset += ssize_t(sizeof event) + ssize_t(event.len);
            const QByteArrayList names = m_watches.value(event.wd);
            // An event with no name is of the folder itself. IN_IGNORED also
            // comes for a watch that was removed here.
            const bool isKnown = (event.mask & IN_Q_OVERFLOW) != 0 || !names.isEmpty();
            if (isKnown && !m_scanTimer.isActive()
                && (name.isEmpty() || names.contains(QByteArray()) || names.contains(name))) {
                m_scanTimer.start();
            }
        }
    }
}

} // namespace PhosphorServiceFiles
