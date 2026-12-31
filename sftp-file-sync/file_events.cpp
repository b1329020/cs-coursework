#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include "linux_tree_watch.hpp"
#include <csignal>
#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#endif

#include "file_events.hpp"

#include <array>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace change_events {
namespace {
#ifdef _WIN32
class Handle {
public:
    explicit Handle(HANDLE handle) : handle_(handle) {
        if (!handle_ || handle_ == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open a Windows event or directory.");
    }
    ~Handle() { CloseHandle(handle_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return handle_; }
private:
    HANDLE handle_;
};

HANDLE wakeEvent = nullptr;
volatile LONG stopFlag = 0;

BOOL WINAPI consoleSignal(DWORD type) {
    if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&stopFlag, 1);
    if (wakeEvent) SetEvent(wakeEvent);
    return TRUE;
}
#else
volatile std::sig_atomic_t wakeFd = -1;
volatile std::sig_atomic_t stopFlag = 0;

void unixSignal(int signal) {
    const int savedErrno = errno;
    if (signal != SIGUSR1) stopFlag = 1;
    const char byte = 1;
    if (wakeFd >= 0) {
        const auto sent = ::write(wakeFd, &byte, 1);
        (void)sent;
    }
    errno = savedErrno;
}
#endif
}  // namespace

struct Signal::Impl {
    std::mutex lock;
    std::string error;
#ifdef _WIN32
    Handle event{CreateEventW(nullptr, FALSE, FALSE, nullptr)};

    Impl() {
        wakeEvent = event.get();
        if (!SetConsoleCtrlHandler(consoleSignal, TRUE)) {
            wakeEvent = nullptr;
            throw std::runtime_error("Cannot install the Windows console signal handler.");
        }
    }
    ~Impl() {
        SetConsoleCtrlHandler(consoleSignal, FALSE);
        wakeEvent = nullptr;
    }
#else
    FileDescriptor reader;
    FileDescriptor writer;
    const std::array<int, 3> signals{SIGUSR1, SIGINT, SIGTERM};
    std::array<struct sigaction, 3> previous{};
    std::size_t installed = 0;

    Impl() {
        int fds[2];
        if (pipe2(fds, O_CLOEXEC) < 0) throw systemError("pipe2");
        reader = FileDescriptor(fds[0]);
        writer = FileDescriptor(fds[1]);
        if (fcntl(writer.get(), F_SETFL, O_NONBLOCK) < 0) throw systemError("fcntl");
        struct sigaction action{};
        action.sa_handler = unixSignal;
        action.sa_flags = SA_RESTART;
        sigemptyset(&action.sa_mask);
        wakeFd = writer.get();
        try {
            for (; installed < signals.size(); ++installed) {
                if (sigaction(signals[installed], &action, &previous[installed]) < 0) {
                    throw systemError("sigaction");
                }
            }
        } catch (...) {
            restore();
            throw;
        }
    }
    ~Impl() { restore(); }
    void restore() noexcept {
        wakeFd = -1;
        while (installed) {
            --installed;
            sigaction(signals[installed], &previous[installed], nullptr);
        }
    }
#endif
};

Signal::Signal() : impl_(std::make_unique<Impl>()) {}
Signal::~Signal() = default;

void Signal::notify() const noexcept {
#ifdef _WIN32
    SetEvent(impl_->event.get());
#else
    ::kill(getpid(), SIGUSR1);
#endif
}

void Signal::fail(std::string message) {
    {
        std::lock_guard<std::mutex> lock(impl_->lock);
        if (impl_->error.empty()) impl_->error = std::move(message);
    }
    notify();
}

bool Signal::stopped() noexcept {
#ifdef _WIN32
    return InterlockedCompareExchange(&stopFlag, 0, 0) != 0;
#else
    return stopFlag != 0;
#endif
}

bool Signal::wait() {
    if (stopped()) return false;
#ifdef _WIN32
    if (WaitForSingleObject(impl_->event.get(), INFINITE) != WAIT_OBJECT_0) {
        throw std::runtime_error("Cannot wait for the Windows change event.");
    }
#else
    char initial;
    if (::read(impl_->reader.get(), &initial, 1) != 1) throw systemError("read signal pipe");
    int pending = 0;
    if (ioctl(impl_->reader.get(), FIONREAD, &pending) == 0 && pending > 0) {
        std::array<char, 4096> buffer{};
        const auto consumed = ::read(impl_->reader.get(), buffer.data(),
            static_cast<std::size_t>(pending) < buffer.size() ? pending : buffer.size());
        (void)consumed;
    }
#endif
    if (stopped()) return false;
    std::lock_guard<std::mutex> lock(impl_->lock);
    if (!impl_->error.empty()) throw std::runtime_error(impl_->error);
    return true;
}

struct DirectoryWatch::Impl {
    Signal& signal;
#ifdef _WIN32
    Handle directory;
    Handle ready{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    Handle stop{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OVERLAPPED request{};
    alignas(DWORD) std::array<char, 64 * 1024> buffer{};
#else
    LinuxTreeWatch tree;
    FileDescriptor stop{eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)};
#endif
    std::thread worker;

    Impl(const std::filesystem::path& root, Signal& owner)
        : signal(owner)
#ifdef _WIN32
        , directory(CreateFileW(root.c_str(), FILE_LIST_DIRECTORY,
              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
              FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr))
#else
        , tree(root)
#endif
    {
#ifdef _WIN32
        submit();
#else
        if (stop.get() < 0) throw systemError("eventfd");
#endif
        try {
            worker = std::thread([this] {
                try {
                    listen();
                } catch (const std::exception& error) {
                    signal.fail(std::string("Local directory watcher: ") + error.what());
                }
            });
        } catch (...) {
#ifdef _WIN32
            cancel();
#endif
            throw;
        }
    }
    ~Impl() {
#ifdef _WIN32
        SetEvent(stop.get());
#else
        const std::uint64_t value = 1;
        const auto sent = ::write(stop.get(), &value, sizeof(value));
        (void)sent;
#endif
        if (worker.joinable()) worker.join();
#ifdef _WIN32
        cancel();
#endif
    }

#ifdef _WIN32
    void submit() {
        ResetEvent(ready.get());
        request = {};
        request.hEvent = ready.get();
        DWORD ignored = 0;
        constexpr DWORD filters = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                  FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE;
        if (!ReadDirectoryChangesW(directory.get(), buffer.data(), static_cast<DWORD>(buffer.size()),
                                   TRUE, filters, &ignored, &request, nullptr)) {
            throw std::runtime_error("ReadDirectoryChangesW failed: " + std::to_string(GetLastError()));
        }
    }
    void cancel() noexcept {
        CancelIoEx(directory.get(), &request);
        DWORD ignored = 0;
        GetOverlappedResult(directory.get(), &request, &ignored, TRUE);
    }
#endif

    void listen() {
#ifdef _WIN32
        HANDLE events[] = {stop.get(), ready.get()};
        for (;;) {
            const DWORD event = WaitForMultipleObjects(2, events, FALSE, INFINITE);
            if (event == WAIT_OBJECT_0) return;
            DWORD bytes = 0;
            if (event != WAIT_OBJECT_0 + 1) {
                throw std::runtime_error("The Windows directory watch ended.");
            }
            if (!GetOverlappedResult(directory.get(), &request, &bytes, FALSE) &&
                GetLastError() != ERROR_NOTIFY_ENUM_DIR) {
                throw std::runtime_error("The Windows directory watch failed: " + std::to_string(GetLastError()));
            }
            // A lost notification buffer also triggers a reconciliation.
            submit();
            signal.notify();
        }
#else
        tree.wait(stop.get(), [this] { signal.notify(); });
#endif
    }
};

DirectoryWatch::DirectoryWatch(const std::filesystem::path& root, Signal& signal)
    : impl_(std::make_unique<Impl>(root, signal)) {}
DirectoryWatch::~DirectoryWatch() = default;

}  // namespace change_events
