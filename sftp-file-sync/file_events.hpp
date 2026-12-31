#pragma once

#include <filesystem>
#include <memory>
#include <string>

namespace change_events {

class Signal {
public:
    Signal();
    ~Signal();
    Signal(const Signal&) = delete;
    Signal& operator=(const Signal&) = delete;
    void notify() const noexcept;
    void fail(std::string message);
    bool wait();
    static bool stopped() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class DirectoryWatch {
public:
    DirectoryWatch(const std::filesystem::path& root, Signal& signal);
    ~DirectoryWatch();
    DirectoryWatch(const DirectoryWatch&) = delete;
    DirectoryWatch& operator=(const DirectoryWatch&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace change_events
