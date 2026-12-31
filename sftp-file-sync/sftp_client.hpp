#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Stamp {
    std::uintmax_t size;
    std::int64_t modified;

    bool operator==(const Stamp& other) const {
        return size == other.size && modified == other.modified;
    }
    bool operator!=(const Stamp& other) const { return !(*this == other); }
};

struct SftpEntry {
    std::string name;
    bool directory;
    std::optional<Stamp> stamp;
};

class SftpClient {
public:
    SftpClient(const std::string& host, int port, const std::string& user,
               const std::string& password, const std::filesystem::path& knownHosts,
               bool openSftp = true);
    ~SftpClient();
    SftpClient(const SftpClient&) = delete;
    SftpClient& operator=(const SftpClient&) = delete;

    void useDirectory(const std::string& name);
    std::vector<SftpEntry> list(const std::string& relative);
    std::optional<Stamp> stamp(const std::string& relative);
    void makeDirectory(const std::string& relative);
    void read(const std::string& relative,
              const std::function<bool(const char*, std::size_t)>& consume);
    void send(const std::filesystem::path& file, const std::string& relative);
    void replace(const std::string& from, const std::string& to, bool destinationExists);
    void removeTemporary(const std::string& relative) noexcept;
    void startWatch();
    bool nextNotification();
    void interruptWatch() noexcept;

private:
    struct Session;
    std::unique_ptr<Session> session_;
    std::string directory_;
    std::string path(const std::string& relative) const;
};
