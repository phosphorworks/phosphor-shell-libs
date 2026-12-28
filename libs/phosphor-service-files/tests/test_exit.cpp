// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A program can call std::exit() while a model lives. The thread of the model
// must end before the exit destroys the static objects of Qt, or the program
// crashes in some runs. So this test does not wait for a crash. It looks
// whether the thread ended. The program starts itself with EXIT_MODE set, and
// that child exits.

#include "filetestguard.h"

#include <PhosphorServiceFiles/DesktopFolderModel.h>

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <dlfcn.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

const FileTestGuard* s_guard = nullptr;
std::atomic<bool> s_hang = false;
std::atomic<bool> s_slow = false;
/// The threads of models that reached such a call.
std::atomic<int> s_scanning = 0;
/// When the last slow call returned, and when the exit handler of the library
/// had ended.
std::atomic<qint64> s_lastReturn = 0;
std::atomic<qint64> s_stopEnd = 0;
/// Much shorter than the 500 ms that the exit waits. A scan of all files takes
/// much longer, so only a scan that is canceled ends in time.
constexpr int kSlowMs = 50;
constexpr int kFiles = 200;
/// The exit waits 500 ms for all models together, and not for each one.
constexpr int kModels = 4;

/// The threads of this process with the name that the model gives its own.
int modelThreads()
{
    // Not with Qt, whose static objects are gone at the end of the exit.
    int count = 0;
    std::error_code error;
    for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error)) {
        std::string name;
        std::getline(std::ifstream(task.path() / "comm"), name);
        if (name == "desktop-folder") {
            ++count;
        }
    }
    return count;
}

/// Runs after each exit handler of the library, because the first handler that
/// a program registers runs last.
void checkThreadsAtExit()
{
    // The system can need a moment to take away a thread that has ended.
    for (int i = 0; i < 100 && modelThreads() > 0; ++i) {
        ::usleep(10'000);
    }
    if (modelThreads() > 0) {
        std::fputs("FAIL: a thread of a model runs during the exit\n", stderr);
        std::fflush(stderr);
        std::_Exit(1);
    }
    if (s_lastReturn > s_stopEnd) {
        std::fputs("FAIL: a scan ran on after the exit handler\n", stderr);
        std::fflush(stderr);
        std::_Exit(7);
    }
}

std::atomic<qint64> s_exitStart = 0;
std::atomic<qint64> s_exitLimitMs = 0;

qint64 nanoseconds()
{
    timespec time{};
    ::clock_gettime(CLOCK_MONOTONIC, &time);
    return qint64(time.tv_sec) * 1'000'000'000 + time.tv_nsec;
}

qint64 now()
{
    return nanoseconds() / 1'000'000;
}

bool s_makesLateModel = false;
/// Volatile, so that LeakSanitizer finds the model. Nothing reads the pointer.
DesktopFolderModel* volatile s_lateModel = nullptr;

/// Runs just after the exit handler of the library.
void afterStop()
{
    s_stopEnd = nanoseconds();
    if (s_makesLateModel) {
        // As in a program whose other thread calls std::exit().
        s_lateModel = new DesktopFolderModel;
    }
}

/// Gives the exit code 6 when the exit handlers took too long.
void checkTimeAtExit()
{
    if (s_exitLimitMs > 0 && now() - s_exitStart > s_exitLimitMs) {
        std::_Exit(6);
    }
}

int runChild(const QByteArray& mode, int argc, char** argv)
{
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore); // a crash leaves no core file
    const bool hangs = mode == "hang";
    if ((!hangs && std::atexit(&checkThreadsAtExit) != 0) || std::atexit(&checkTimeAtExit) != 0) {
        return 2;
    }
    const FileTestGuard guard;
    guard.check(guard.desktop());
    for (int i = 0; i < kFiles; ++i) {
        QFile file(guard.desktop() + QStringLiteral("/no suffix %1").arg(i));
        if (!file.open(QIODevice::WriteOnly)) {
            return 2;
        }
    }
    QCoreApplication app(argc, argv);
    s_hang = hangs;
    s_slow = mode == "scan";
    s_makesLateModel = mode == "late";
    // A late model uses these, so they must be older than afterStop().
    [[maybe_unused]] const QCollator collator(QLocale().collation());
    [[maybe_unused]] const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    // Before the first model, so that it runs after the handler of the library.
    if (std::atexit(&afterStop) != 0) {
        return 2;
    }
    // The exit runs no destructor of this scope.
    std::vector<std::unique_ptr<DesktopFolderModel>> models;
    for (int i = 0; i < kModels; ++i) {
        models.push_back(std::make_unique<DesktopFolderModel>());
    }
    if (hangs || mode == "scan") {
        while (s_scanning < kModels) {
            QTest::qWait(1);
        }
    } else {
        if (!QTest::qWaitFor(
                [&] {
                    return std::ranges::all_of(models, [](const auto& model) {
                        return model->state() == FolderState::Ready;
                    });
                },
                30000)) {
            return 2;
        }
    }
    if (modelThreads() != kModels) {
        return 3; // the check above would mean nothing
    }
    if (mode == "fork") {
        // A child has the memory of the models, and not the threads. A wait for
        // them would take the full 500 ms, each time. A busy machine can be as
        // slow once.
        int status = -1;
        for (int i = 0; i < 5 && status != 0; ++i) {
            const pid_t child = ::fork();
            if (child == 0) {
                s_exitLimitMs = 400;
                s_exitStart = now();
                std::exit(0);
            }
            if (child < 0 || ::waitpid(child, &status, 0) != child) {
                return 4;
            }
        }
        if (status != 0) {
            return 4;
        }
        if (modelThreads() != kModels) {
            return 5;
        }
    }
    s_exitLimitMs = hangs ? 1500 : 0;
    s_exitStart = now();
    std::exit(0);
}

} // namespace

extern "C" __attribute__((visibility("default"))) int fstatat(int folder, const char* __restrict name,
                                                              struct stat* __restrict info, int flags) noexcept
{
#ifdef __USE_FILE_OFFSET64
    constexpr const char* symbol = "fstatat64";
#else
    constexpr const char* symbol = "fstatat";
#endif
    static const auto real = reinterpret_cast<int (*)(int, const char*, struct stat*, int)>(::dlsym(RTLD_NEXT, symbol));
    if (s_hang) {
        ++s_scanning;
        for (;;) {
            ::pause(); // as in a dead network folder
        }
    }
    if (s_slow) {
        thread_local bool isCounted = false;
        if (!std::exchange(isCounted, true)) {
            ++s_scanning;
        }
        ::usleep(kSlowMs * 1000);
        const int result = real(folder, name, info, flags);
        const int error = errno;
        s_lastReturn = nanoseconds();
        errno = error;
        return result;
    }
    return real(folder, name, info, flags);
}

class ExitTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void exitEndsTheThreads_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("after the scan") << QStringLiteral("idle");
        QTest::newRow("during the scan") << QStringLiteral("scan");
        QTest::newRow("with a model that is made too late") << QStringLiteral("late");
        QTest::newRow("in a forked child too") << QStringLiteral("fork");
        QTest::newRow("while the folder hangs") << QStringLiteral("hang");
    }

    void exitEndsTheThreads()
    {
        QFETCH(QString, mode);
        QProcess child;
        child.setProcessChannelMode(QProcess::MergedChannels);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("EXIT_MODE"), mode);
        // An exit skips the destructor that removes the folder of the child.
        environment.insert(QStringLiteral("TMPDIR"), s_guard->root());
        if (mode == QLatin1String("fork")) {
            // LeakSanitizer reports the memory of the threads that the forked
            // child does not have.
            const QString options = environment.value(QStringLiteral("ASAN_OPTIONS"));
            environment.insert(QStringLiteral("ASAN_OPTIONS"), options + QLatin1String(":detect_leaks=0"));
        }
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY2(child.waitForFinished(60000), "the exit does not end");
        const QByteArray output = child.readAll();
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QVERIFY2(child.exitCode() == 0, QByteArray(QByteArray::number(child.exitCode()) + ' ' + output).constData());
    }
};

int main(int argc, char** argv)
{
    if (const QByteArray mode = qgetenv("EXIT_MODE"); !mode.isEmpty()) {
        return runChild(mode, argc, argv);
    }
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication app(argc, argv);
    ExitTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_exit.moc"
