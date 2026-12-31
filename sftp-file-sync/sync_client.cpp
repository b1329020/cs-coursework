#include "sftp_client.hpp"
#include "file_events.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;

namespace {
constexpr char remoteFolder[] = "term-project-sync";
constexpr char temporaryPrefix[] = ".term-sync-tmp-";

struct Options {
    bool cloud = false;
    bool once = false;
    std::string host = "localhost";
    int port = 22122;
    std::string user = "student";
    fs::path knownHosts;
};

struct Inventory {
    std::map<std::string, Stamp> files;
    std::set<std::string> directories;
};

struct Synced {
    Stamp local;
    Stamp remote;
    bool operator==(const Synced& other) const {
        return local == other.local && remote == other.remote;
    }
};

using State = std::map<std::string, Synced>;

class RemoteWatch {
public:
    RemoteWatch(const Options& options, const std::string& password,
                const fs::path& knownHosts, change_events::Signal& signal)
        : client_(options.host, options.port, options.user, password, knownHosts, false),
          signal_(signal) {
        client_.startWatch();
        worker_ = std::thread([this] {
            try {
                while (client_.nextNotification()) {
                    if (closing_) return;
                    signal_.notify();
                }
                if (!closing_) signal_.fail("Remote watcher disconnected. Restart --cloud to resume.");
            } catch (const std::exception& error) {
                if (!closing_) signal_.fail(error.what());
            }
        });
    }
    ~RemoteWatch() {
        closing_ = true;
        client_.interruptWatch();
        if (worker_.joinable()) worker_.join();
    }
    RemoteWatch(const RemoteWatch&) = delete;
    RemoteWatch& operator=(const RemoteWatch&) = delete;
private:
    SftpClient client_;
    change_events::Signal& signal_;
    std::atomic<bool> closing_{false};
    std::thread worker_;
};

Options parse(int argc, char** argv) {
    Options options;
    if (argc < 2 || (std::string(argv[1]) != "--local" && std::string(argv[1]) != "--cloud")) {
        throw std::runtime_error("Usage: sync_client --local|--cloud [--once] [--host HOST --port PORT --user USER --known-hosts FILE]");
    }
    options.cloud = std::string(argv[1]) == "--cloud";
    for (int i = 2; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--once") {
            options.once = true;
            continue;
        }
        if (i + 1 == argc) throw std::runtime_error("Missing value: " + flag);
        const std::string value = argv[++i];
        if (flag == "--host") options.host = value;
        else if (flag == "--user") options.user = value;
        else if (flag == "--known-hosts") options.knownHosts = fs::u8path(value);
        else if (flag == "--port") {
            std::size_t digits = 0;
            options.port = std::stoi(value, &digits);
            if (digits != value.size() || options.port < 1 || options.port > 65535) {
                throw std::runtime_error("Invalid port number.");
            }
        } else throw std::runtime_error("Unknown option: " + flag);
    }
    return options;
}

fs::path defaultKnownHosts() {
#ifdef _WIN32
    const auto* home = _wgetenv(L"USERPROFILE");
    if (home) return fs::path(home) / ".ssh" / "known_hosts";
#else
    const auto* home = std::getenv("HOME");
    if (home) return fs::path(home) / ".ssh" / "known_hosts";
#endif
    throw std::runtime_error("Specify the OpenSSH known_hosts file with --known-hosts.");
}

std::string readPassword(const std::string& user) {
    std::cout << user << u8" 的系計中密碼：" << std::flush;
#ifdef _WIN32
    const HANDLE console = GetStdHandle(STD_INPUT_HANDLE);
    DWORD original = 0;
    const bool hidden = GetConsoleMode(console, &original) &&
                        SetConsoleMode(console, original & ~ENABLE_ECHO_INPUT);
#else
    termios original{};
    bool hidden = false;
    if (tcgetattr(STDIN_FILENO, &original) == 0) {
        auto quiet = original;
        quiet.c_lflag &= ~ECHO;
        hidden = tcsetattr(STDIN_FILENO, TCSANOW, &quiet) == 0;
    }
#endif
    std::string password;
    const bool read = static_cast<bool>(std::getline(std::cin, password));
#ifdef _WIN32
    if (hidden) SetConsoleMode(console, original);
#else
    if (hidden) tcsetattr(STDIN_FILENO, TCSANOW, &original);
#endif
    std::cout << '\n';
    if (!read || password.empty()) throw std::runtime_error("No SSH password entered.");
    return password;
}

std::string lowercaseAscii(std::string name) {
    for (char& letter : name) if (letter >= 'A' && letter <= 'Z') letter += 'a' - 'A';
    return name;
}

bool usableName(const std::string& name) {
    if (name.empty() || name == "." || name == ".." || name.back() == '.' || name.back() == ' ' ||
        name.compare(0, sizeof(temporaryPrefix) - 1, temporaryPrefix) == 0) return false;
    for (unsigned char letter : name) {
        if (letter < 32 || std::string("<>:\"/\\|?*").find(static_cast<char>(letter)) != std::string::npos) return false;
    }
    const auto stem = lowercaseAscii(name.substr(0, name.find('.')));
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return false;
    return !(stem.size() == 4 && (stem.substr(0, 3) == "com" || stem.substr(0, 3) == "lpt") &&
             stem[3] >= '0' && stem[3] <= '9');
}

std::string temporaryName() {
    static unsigned int counter = 0;
    const auto now = std::chrono::system_clock::now().time_since_epoch().count();
    return temporaryPrefix + std::to_string(now) + "-" + std::to_string(++counter);
}

std::optional<Stamp> localStamp(const fs::path& file) {
    const auto status = fs::symlink_status(file);
    if (!fs::exists(status)) return std::nullopt;
    if (!fs::is_regular_file(status)) throw std::runtime_error("Not a regular file: " + file.u8string());
    return Stamp{fs::file_size(file), fs::last_write_time(file).time_since_epoch().count()};
}

bool safeLocalPath(const fs::path& root, const fs::path& relative) {
    auto current = root;
    for (const auto& piece : relative) {
        current /= piece;
        if (fs::is_symlink(fs::symlink_status(current))) return false;
#ifdef _WIN32
        const DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            fs::weakly_canonical(current) != current) return false;
#endif
    }
    return true;
}

Inventory scanLocal(const fs::path& source) {
    Inventory inventory;
    for (auto it = fs::recursive_directory_iterator(source); it != fs::recursive_directory_iterator(); ++it) {
        const auto file = it->path();
        const auto relative = file.lexically_relative(source);
        const auto status = it->symlink_status();
        if (!usableName(file.filename().u8string()) || !safeLocalPath(source, relative)) {
            it.disable_recursion_pending();
            continue;
        }
        const auto name = relative.generic_u8string();
        if (fs::is_directory(status)) inventory.directories.insert(name);
        else if (fs::is_regular_file(status)) {
            if (const auto stamp = localStamp(file)) inventory.files.emplace(name, *stamp);
        }
    }
    return inventory;
}

Inventory scanRemote(SftpClient& sftp) {
    Inventory inventory;
    std::vector<std::string> folders{""};
    while (!folders.empty()) {
        auto parent = std::move(folders.back());
        folders.pop_back();
        for (const auto& entry : sftp.list(parent)) {
            if (!usableName(entry.name)) continue;
            const auto relative = parent.empty() ? entry.name : parent + "/" + entry.name;
            if (entry.directory) {
                inventory.directories.insert(relative);
                folders.push_back(relative);
            } else if (entry.stamp) inventory.files.emplace(relative, *entry.stamp);
        }
    }
    return inventory;
}

class TemporaryFile {
public:
    explicit TemporaryFile(fs::path file) : file_(std::move(file)) {}
    ~TemporaryFile() {
        std::error_code error;
        fs::remove(file_, error);
    }
    const fs::path& path() const { return file_; }
private:
    fs::path file_;
};

void backupOnce(const fs::path& source, const fs::path& backup) {
    const auto inventory = scanLocal(source);
    for (const auto& folder : inventory.directories) {
        const auto relative = fs::u8path(folder);
        if (safeLocalPath(backup, relative)) fs::create_directories(backup / relative);
    }
    for (const auto& [name, stamp] : inventory.files) {
        if (change_events::Signal::stopped()) return;
        try {
            const auto relative = fs::u8path(name);
            const auto input = source / relative;
            const auto target = backup / relative;
            if (!safeLocalPath(backup, relative) || localStamp(target) == stamp) continue;
            fs::create_directories(target.parent_path());
            TemporaryFile temporary(target.parent_path() / temporaryName());
            const auto timestamp = fs::last_write_time(input);
            fs::copy_file(input, temporary.path());
            if (localStamp(input) != stamp) continue;
            fs::last_write_time(temporary.path(), timestamp);
            fs::rename(temporary.path(), target);
            std::cout << u8"已備份 " << name << std::endl;
        } catch (const std::exception& error) {
            std::cerr << u8"備份稍後重試 " << name << ": " << error.what() << '\n';
        }
    }
}

State readState(const fs::path& file, const std::string& peer) {
    std::ifstream input(file);
    std::string header;
    if (!std::getline(input, header) || header != peer) return {};
    State result;
    std::string name;
    Synced value{};
    while (input >> std::quoted(name) >> value.local.size >> value.local.modified
                 >> value.remote.size >> value.remote.modified) {
        result.emplace(name, value);
    }
    return result;
}

void writeState(const fs::path& file, const std::string& peer, const State& state) {
    TemporaryFile temporary(file.parent_path() / temporaryName());
    std::ofstream output(temporary.path(), std::ios::binary);
    output << peer << '\n';
    for (const auto& [name, value] : state) {
        output << std::quoted(name) << ' ' << value.local.size << ' ' << value.local.modified
               << ' ' << value.remote.size << ' ' << value.remote.modified << '\n';
    }
    output.close();
    if (!output) throw std::runtime_error("Cannot save the synchronization state.");
    fs::rename(temporary.path(), file);
}

std::optional<Stamp> lookup(const Inventory& inventory, const std::string& name) {
    const auto item = inventory.files.find(name);
    return item == inventory.files.end() ? std::optional<Stamp>{} : item->second;
}

bool sameContents(SftpClient& sftp, const std::string& name, const fs::path& local) {
    std::ifstream input(local, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read the local file.");
    std::array<char, 64 * 1024> localBytes{};
    bool equal = true;
    sftp.read(name, [&](const char* remoteBytes, std::size_t count) {
        input.read(localBytes.data(), static_cast<std::streamsize>(count));
        equal = static_cast<std::size_t>(input.gcount()) == count &&
                std::equal(remoteBytes, remoteBytes + count, localBytes.begin());
        return equal;
    });
    return equal && input.peek() == std::char_traits<char>::eof() && !input.bad();
}

Synced upload(SftpClient& sftp, const std::string& name, const fs::path& local,
              const Stamp& localBefore, const std::optional<Stamp>& remoteBefore) {
    const auto separator = name.rfind('/');
    const auto temporary = (separator == std::string::npos ? "" : name.substr(0, separator + 1)) + temporaryName();
    try {
        sftp.send(local, temporary);
        const auto uploaded = sftp.stamp(temporary);
        if (!uploaded || uploaded->size != localBefore.size ||
            localStamp(local) != localBefore || sftp.stamp(name) != remoteBefore) {
            throw std::runtime_error("File changed during upload.");
        }
        sftp.replace(temporary, name, remoteBefore.has_value());
        std::cout << u8"已上傳 " << name << std::endl;
        return {localBefore, *uploaded};
    } catch (...) {
        sftp.removeTemporary(temporary);
        throw;
    }
}

Synced download(SftpClient& sftp, const std::string& name, const fs::path& local,
                const std::optional<Stamp>& localBefore, const Stamp& remoteBefore) {
    TemporaryFile temporary(local.parent_path() / temporaryName());
    std::ofstream output(temporary.path(), std::ios::binary);
    if (!output) throw std::runtime_error("Cannot create a local download file.");
    sftp.read(name, [&](const char* bytes, std::size_t count) {
        output.write(bytes, static_cast<std::streamsize>(count));
        if (!output) throw std::runtime_error("Cannot write the local download file.");
        return true;
    });
    output.close();
    if (!output || fs::file_size(temporary.path()) != remoteBefore.size ||
        localStamp(local) != localBefore || sftp.stamp(name) != remoteBefore) {
        throw std::runtime_error("File changed during download.");
    }
    fs::rename(temporary.path(), local);
    std::cout << u8"已下載 " << name << std::endl;
    return {localStamp(local).value(), remoteBefore};
}

std::set<std::string> ambiguousPaths(const Inventory& local, const Inventory& remote) {
    std::map<std::string, std::string> spelling;
    std::set<std::string> ambiguous;
    auto add = [&](const std::string& name) {
        const auto lower = lowercaseAscii(name);
        const auto [old, inserted] = spelling.emplace(lower, name);
        if (!inserted && old->second != name) ambiguous.insert(lower);
    };
    for (const auto& name : local.directories) add(name);
    for (const auto& entry : local.files) add(entry.first);
    for (const auto& name : remote.directories) add(name);
    for (const auto& entry : remote.files) add(entry.first);
    return ambiguous;
}

bool pathAmbiguous(const std::set<std::string>& ambiguous, const std::string& path) {
    const auto lower = lowercaseAscii(path);
    for (std::size_t slash = lower.find('/'); slash != std::string::npos; slash = lower.find('/', slash + 1)) {
        if (ambiguous.count(lower.substr(0, slash))) return true;
    }
    return ambiguous.count(lower) != 0;
}

void syncOnce(SftpClient& sftp, const fs::path& source, State& state,
              std::set<std::string>& conflicts) {
    const auto local = scanLocal(source);
    const auto remote = scanRemote(sftp);
    const auto ambiguous = ambiguousPaths(local, remote);
    auto folders = local.directories;
    folders.insert(remote.directories.begin(), remote.directories.end());
    for (const auto& folder : folders) {
        if (change_events::Signal::stopped()) return;
        const auto relative = fs::u8path(folder);
        try {
            if (pathAmbiguous(ambiguous, folder) || !safeLocalPath(source, relative)) continue;
            if (!remote.directories.count(folder)) sftp.makeDirectory(folder);
            if (!local.directories.count(folder)) fs::create_directory(source / relative);
        } catch (const std::exception& error) {
            std::cerr << u8"資料夾稍後重試 " << folder << ": " << error.what() << '\n';
        }
    }

    std::set<std::string> names;
    for (const auto& entry : local.files) names.insert(entry.first);
    for (const auto& entry : remote.files) names.insert(entry.first);
    for (const auto& name : names) {
        if (change_events::Signal::stopped()) return;
        const auto relative = fs::u8path(name);
        const auto file = source / relative;
        const auto fromLocal = lookup(local, name);
        const auto fromRemote = lookup(remote, name);
        const auto previous = state.find(name);
        const bool known = previous != state.end();
        if (known && fromLocal == previous->second.local && fromRemote == previous->second.remote) continue;
        try {
            if (pathAmbiguous(ambiguous, name) || !safeLocalPath(source, relative)) continue;
            if (!fromRemote || (fromLocal && known && fromRemote == previous->second.remote)) {
                state.insert_or_assign(name, upload(sftp, name, file, fromLocal.value(), fromRemote));
            } else if (!fromLocal || (known && fromLocal == previous->second.local)) {
                state.insert_or_assign(name, download(sftp, name, file, fromLocal, fromRemote.value()));
            } else if (fromLocal->size == fromRemote->size && sameContents(sftp, name, file) &&
                       localStamp(file) == fromLocal && sftp.stamp(name) == fromRemote) {
                state.insert_or_assign(name, Synced{*fromLocal, *fromRemote});
            } else {
                if (conflicts.insert(name).second) std::cout << u8"同名檔案內容衝突，已保留兩端檔案：" << name << std::endl;
                continue;
            }
            conflicts.erase(name);
        } catch (const std::exception& error) {
            std::cerr << u8"檔案稍後重試 " << name << ": " << error.what() << '\n';
        }
    }
    for (auto it = state.begin(); it != state.end();) {
        if (!names.count(it->first)) it = state.erase(it);
        else ++it;
    }
}

void run(const Options& options, change_events::Signal& signal) {
    const auto root = fs::canonical(fs::current_path());
    const auto source = root / "sync";
    const auto backup = root / "backup";
    if (!safeLocalPath(root, "sync") || !safeLocalPath(root, "backup")) {
        throw std::runtime_error("The sync and backup folders must be in the project directory.");
    }
    fs::create_directories(source);
    fs::create_directories(backup);
    std::unique_ptr<change_events::DirectoryWatch> local;
    if (!options.once) local = std::make_unique<change_events::DirectoryWatch>(source, signal);
    if (!options.cloud) {
        std::cout << u8"監控 " << source.u8string() << std::endl;
        do {
            backupOnce(source, backup);
        } while (!options.once && signal.wait());
        return;
    }

    const auto keys = options.knownHosts.empty() ? defaultKnownHosts() : options.knownHosts;
    const auto password = readPassword(options.user);
    SftpClient sftp(options.host, options.port, options.user, password, keys);
    sftp.useDirectory(remoteFolder);
    std::unique_ptr<RemoteWatch> remote;
    if (!options.once) remote = std::make_unique<RemoteWatch>(options, password, keys, signal);
    const auto stateFile = root / ".sync-cpp-state.txt";
    const auto peer = options.user + "@" + options.host + ":" + std::to_string(options.port);
    auto state = readState(stateFile, peer);
    std::set<std::string> conflicts;
    std::cout << u8"自動同步已啟動 " << source.u8string() << " <-> " << peer << '/' << remoteFolder << std::endl;
    do {
        const auto previous = state;
        syncOnce(sftp, source, state, conflicts);
        if (state != previous) writeState(stateFile, peer, state);
        backupOnce(source, backup);
    } while (!options.once && signal.wait());
}
}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        change_events::Signal signal;
        run(parse(argc, argv), signal);
        if (change_events::Signal::stopped()) std::cout << u8"已停止\n";
        return 0;
    } catch (const std::exception& error) {
        if (change_events::Signal::stopped()) {
            std::cout << u8"已停止\n";
            return 0;
        }
        std::cerr << u8"程式停止：" << error.what() << '\n';
        return 1;
    }
}
