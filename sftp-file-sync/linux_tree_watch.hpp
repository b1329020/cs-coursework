#pragma once

#include <sys/epoll.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace change_events {

class FileDescriptor {
public:
    explicit FileDescriptor(int fd = -1) : fd_(fd) {}
    ~FileDescriptor() { if (fd_ >= 0) ::close(fd_); }
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    FileDescriptor(FileDescriptor&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    FileDescriptor& operator=(FileDescriptor&& other) noexcept {
        std::swap(fd_, other.fd_);
        return *this;
    }
    int get() const { return fd_; }
private:
    int fd_;
};

inline std::system_error systemError(const char* message) {
    return std::system_error(errno, std::generic_category(), message);
}

class LinuxTreeWatch {
public:
    explicit LinuxTreeWatch(std::filesystem::path root) : root_(std::move(root)) {
        rebuild();
    }

    // A stop descriptor is either the local cancellation event or the SSH channel's stdin.
    void wait(int stop, const std::function<void()>& changed) {
        FileDescriptor epoll(epoll_create1(EPOLL_CLOEXEC));
        if (epoll.get() < 0) throw systemError("epoll_create1");
        addToEpoll(epoll.get(), inotify_.get());
        if (stop >= 0) addToEpoll(epoll.get(), stop);
        for (;;) {
            epoll_event event{};
            if (epoll_wait(epoll.get(), &event, 1, -1) < 0) {
                if (errno == EINTR) continue;
                throw systemError("epoll_wait");
            }
            if (event.data.fd == stop) return;
            const auto batch = readBatch();
            if (batch.structureChanged) {
                rebuild();
                addToEpoll(epoll.get(), inotify_.get());
            }
            if (batch.changed) changed();
        }
    }

private:
    struct Batch { bool changed = false; bool structureChanged = false; };
    std::filesystem::path root_;
    FileDescriptor inotify_;

    static void addToEpoll(int epoll, int fd) {
        epoll_event event{};
        event.events = EPOLLIN | EPOLLHUP | EPOLLERR;
        event.data.fd = fd;
        if (epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &event) < 0) throw systemError("epoll_ctl");
    }

    static void addDirectory(int fd, const std::filesystem::path& path, bool required) {
        constexpr auto mask = IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO |
                              IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR | IN_DONT_FOLLOW;
        if (inotify_add_watch(fd, path.c_str(), mask) < 0 && (required || errno != ENOENT)) {
            throw systemError("inotify_add_watch");
        }
    }

    void rebuild() {
        namespace fs = std::filesystem;
        FileDescriptor next(inotify_init1(IN_NONBLOCK | IN_CLOEXEC));
        if (next.get() < 0) throw systemError("inotify_init1");
        addDirectory(next.get(), root_, true);
        std::error_code error;
        auto it = fs::recursive_directory_iterator(root_, fs::directory_options::skip_permission_denied, error);
        while (it != fs::recursive_directory_iterator()) {
            const auto status = it->symlink_status(error);
            if (!error && fs::is_directory(status)) addDirectory(next.get(), it->path(), false);
            if (error || fs::is_symlink(status)) it.disable_recursion_pending();
            it.increment(error);
        }
        inotify_ = std::move(next);
    }

    Batch readBatch() {
        constexpr std::uint32_t topology = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO;
        alignas(inotify_event) std::array<char, 64 * 1024> buffer{};
        const auto bytes = ::read(inotify_.get(), buffer.data(), buffer.size());
        if (bytes < 0 && (errno == EAGAIN || errno == EINTR)) return {};
        if (bytes <= 0) throw systemError("read inotify events");
        Batch batch;
        for (std::size_t offset = 0; offset < static_cast<std::size_t>(bytes);) {
            const auto& event = *reinterpret_cast<const inotify_event*>(buffer.data() + offset);
            offset += sizeof(inotify_event) + event.len;
            if (event.mask & (IN_Q_OVERFLOW | IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED) ||
                ((event.mask & IN_ISDIR) && (event.mask & topology))) {
                batch.structureChanged = true;
            }
            // Temporary files are published by a later rename to the real name.
            const std::string name = event.len ? event.name : "";
            if (name.compare(0, 15, ".term-sync-tmp-") != 0 || batch.structureChanged) batch.changed = true;
        }
        return batch;
    }
};

}  // namespace change_events
