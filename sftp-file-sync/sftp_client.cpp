#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "sftp_client.hpp"
#include <libssh2.h>
#include <libssh2_sftp.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace {
#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket invalidSocket = INVALID_SOCKET;
using AddressLength = int;
void closeSocket(Socket socket) { closesocket(socket); }
void nonblocking(Socket socket, bool enabled) {
    u_long value = enabled ? 1 : 0;
    if (ioctlsocket(socket, FIONBIO, &value) != 0) {
        throw std::runtime_error("Could not configure the network socket.");
    }
}
#else
using Socket = int;
constexpr Socket invalidSocket = -1;
using AddressLength = socklen_t;
void closeSocket(Socket socket) { close(socket); }
void nonblocking(Socket socket, bool enabled) {
    const int flags = fcntl(socket, F_GETFL, 0);
    if (flags < 0 || fcntl(socket, F_SETFL, enabled ? flags | O_NONBLOCK : flags & ~O_NONBLOCK) < 0) {
        throw std::runtime_error("Could not configure the network socket.");
    }
}
#endif

bool connectInTime(Socket socket, const addrinfo& address) {
    nonblocking(socket, true);
    if (connect(socket, address.ai_addr, static_cast<AddressLength>(address.ai_addrlen)) != 0) {
#ifdef _WIN32
        if (WSAGetLastError() != WSAEWOULDBLOCK) return false;
#else
        if (errno != EINPROGRESS) return false;
#endif
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(socket, &writable);
        timeval timeout{10, 0};
#ifdef _WIN32
        const int ready = select(0, nullptr, &writable, nullptr, &timeout);
#else
        const int ready = select(socket + 1, nullptr, &writable, nullptr, &timeout);
#endif
        int error = 0;
        AddressLength size = sizeof(error);
        if (ready <= 0 ||
            getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size) != 0 ||
            error != 0) return false;
    }
    nonblocking(socket, false);
    return true;
}

using Handle = std::unique_ptr<LIBSSH2_SFTP_HANDLE, decltype(&libssh2_sftp_close_handle)>;
constexpr unsigned long metadata = LIBSSH2_SFTP_ATTR_SIZE | LIBSSH2_SFTP_ATTR_ACMODTIME;

void ensureLibrary() {
    struct Library {
        Library() {
            if (libssh2_init(0) != 0) throw std::runtime_error("libssh2 initialization failed.");
        }
        ~Library() { libssh2_exit(); }
    };
    static const Library library;
}

Stamp fileStamp(const LIBSSH2_SFTP_ATTRIBUTES& attributes) {
    if ((attributes.flags & metadata) != metadata) {
        throw std::runtime_error("Remote file size or modification time is unavailable.");
    }
    return {attributes.filesize, static_cast<std::int64_t>(attributes.mtime)};
}

int knownKeyType(int sshType) {
    switch (sshType) {
        case LIBSSH2_HOSTKEY_TYPE_ED25519: return LIBSSH2_KNOWNHOST_KEY_ED25519;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_256: return LIBSSH2_KNOWNHOST_KEY_ECDSA_256;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_384: return LIBSSH2_KNOWNHOST_KEY_ECDSA_384;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: return LIBSSH2_KNOWNHOST_KEY_ECDSA_521;
        case LIBSSH2_HOSTKEY_TYPE_RSA: return LIBSSH2_KNOWNHOST_KEY_SSHRSA;
        default: return LIBSSH2_KNOWNHOST_KEY_UNKNOWN;
    }
}

std::string savedHostAlgorithms(LIBSSH2_KNOWNHOSTS* hosts, const std::string& name) {
    std::string algorithms;
    libssh2_knownhost* previous = nullptr;
    libssh2_knownhost* record = nullptr;
    while (libssh2_knownhost_get(hosts, &record, previous) == 0) {
        previous = record;
        const int type = record->typemask & LIBSSH2_KNOWNHOST_KEY_MASK;
        if (!record->key || libssh2_knownhost_check(hosts, name.c_str(), record->key, std::strlen(record->key),
                LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_BASE64 | type,
                nullptr) != LIBSSH2_KNOWNHOST_CHECK_MATCH) continue;
        std::string next;
        switch (type) {
            case LIBSSH2_KNOWNHOST_KEY_ED25519: next = "ssh-ed25519"; break;
            case LIBSSH2_KNOWNHOST_KEY_ECDSA_256: next = "ecdsa-sha2-nistp256"; break;
            case LIBSSH2_KNOWNHOST_KEY_ECDSA_384: next = "ecdsa-sha2-nistp384"; break;
            case LIBSSH2_KNOWNHOST_KEY_ECDSA_521: next = "ecdsa-sha2-nistp521"; break;
            case LIBSSH2_KNOWNHOST_KEY_SSHRSA: next = "rsa-sha2-512,rsa-sha2-256"; break;
            default: continue;
        }
        if (!algorithms.empty()) algorithms += ',';
        algorithms += next;
    }
    return algorithms;
}

void keyboardPassword(const char*, int, const char*, int, int count,
                      const LIBSSH2_USERAUTH_KBDINT_PROMPT* prompts,
                      LIBSSH2_USERAUTH_KBDINT_RESPONSE* responses, void** context) {
    if (count != 1 || prompts[0].echo || !context || !*context) return;
    const auto& password = *static_cast<const std::string*>(*context);
    auto* value = static_cast<char*>(std::malloc(password.size() + 1));
    if (!value) return;
    std::memcpy(value, password.c_str(), password.size() + 1);
    responses[0].text = value;
    responses[0].length = static_cast<unsigned int>(password.size());
}
}  // namespace

struct SftpClient::Session {
    Socket socket = invalidSocket;
    LIBSSH2_SESSION* ssh = nullptr;
    LIBSSH2_SFTP* sftp = nullptr;
    LIBSSH2_CHANNEL* watch = nullptr;
    std::string notifications;
#ifdef _WIN32
    bool networkReady = false;
#endif

    ~Session() {
        if (watch) {
            libssh2_session_set_timeout(ssh, 1000);
            libssh2_channel_free(watch);
        }
        if (sftp) libssh2_sftp_shutdown(sftp);
        if (ssh) libssh2_session_free(ssh);
        if (socket != invalidSocket) closeSocket(socket);
#ifdef _WIN32
        if (networkReady) WSACleanup();
#endif
    }

    [[noreturn]] void error(const std::string& operation) const {
        char* message = nullptr;
        const int code = libssh2_session_last_error(ssh, &message, nullptr, 0);
        std::string details = message && *message ? message : "SSH error " + std::to_string(code);
        if (sftp && code == LIBSSH2_ERROR_SFTP_PROTOCOL) {
            details += " (SFTP status " + std::to_string(libssh2_sftp_last_error(sftp)) + ")";
        }
        throw std::runtime_error(operation + ": " + details);
    }

    Handle open(const std::string& remote, unsigned long flags, long mode, int type) {
        Handle handle(libssh2_sftp_open_ex(sftp, remote.c_str(),
                      static_cast<unsigned int>(remote.size()), flags, mode, type),
                      libssh2_sftp_close_handle);
        if (!handle) error("Cannot open " + remote);
        return handle;
    }

    void finish(Handle& handle, const std::string& remote) {
        if (libssh2_sftp_close_handle(handle.release()) != 0) error("Cannot close " + remote);
    }

    std::optional<std::string> readLine() {
        std::array<char, 1024> buffer{};
        for (;;) {
            const auto newline = notifications.find('\n');
            if (newline != std::string::npos) {
                std::string line = notifications.substr(0, newline);
                notifications.erase(0, newline + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                return line;
            }
            const auto bytes = libssh2_channel_read(watch, buffer.data(), buffer.size());
            if (bytes < 0) error("Remote watcher connection ended");
            if (bytes == 0) return std::nullopt;
            notifications.append(buffer.data(), static_cast<std::size_t>(bytes));
            if (notifications.size() > 8192) throw std::runtime_error("Invalid remote watcher message.");
        }
    }
};

SftpClient::SftpClient(const std::string& host, int port, const std::string& user,
                       const std::string& password, const std::filesystem::path& knownHosts,
                       bool openSftp)
    : session_(std::make_unique<Session>()) {
    auto& session = *session_;
#ifdef _WIN32
    WSADATA wsadata{};
    if (WSAStartup(MAKEWORD(2, 2), &wsadata) != 0) throw std::runtime_error("Winsock initialization failed.");
    session.networkReady = true;
#endif
    ensureLibrary();

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &result) != 0) {
        throw std::runtime_error("Cannot resolve " + host);
    }
    const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(result, freeaddrinfo);
    for (auto* address = addresses.get(); address; address = address->ai_next) {
        session.socket = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (session.socket == invalidSocket) continue;
        if (connectInTime(session.socket, *address)) break;
        closeSocket(session.socket);
        session.socket = invalidSocket;
    }
    if (session.socket == invalidSocket) {
        throw std::runtime_error("Cannot reach " + host + ":" + std::to_string(port) + " (timeout or connection refused).");
    }

    session.ssh = libssh2_session_init();
    if (!session.ssh) throw std::runtime_error("Cannot allocate an SSH session.");
    libssh2_session_set_blocking(session.ssh, 1);
    libssh2_session_set_timeout(session.ssh, 15000);
    using KnownHosts = std::unique_ptr<LIBSSH2_KNOWNHOSTS, decltype(&libssh2_knownhost_free)>;
    const KnownHosts hosts(libssh2_knownhost_init(session.ssh), libssh2_knownhost_free);
    std::ifstream known(knownHosts);
    if (!hosts || !known) {
        throw std::runtime_error("Could not read known_hosts. Set up Windows/OpenSSH SFTP first.");
    }
    for (std::string row; std::getline(known, row);) {
        if (!row.empty() && row.back() == '\r') row.pop_back();
        libssh2_knownhost_readline(hosts.get(), row.data(), row.size(), LIBSSH2_KNOWNHOST_FILE_OPENSSH);
    }
    const auto hostEntry = port == 22 ? host : "[" + host + "]:" + std::to_string(port);
    const auto algorithms = savedHostAlgorithms(hosts.get(), hostEntry);
    if (!algorithms.empty() &&
        libssh2_session_method_pref(session.ssh, LIBSSH2_METHOD_HOSTKEY, algorithms.c_str()) != 0) {
        session.error("No supported host key algorithm for " + hostEntry);
    }
    if (libssh2_session_handshake(session.ssh, session.socket) != 0) session.error("SSH handshake failed");
    std::size_t keySize = 0;
    int keyType = 0;
    const char* key = libssh2_session_hostkey(session.ssh, &keySize, &keyType);
    if (!key || libssh2_knownhost_check(hosts.get(), hostEntry.c_str(), key, keySize,
            LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW | knownKeyType(keyType),
            nullptr) != LIBSSH2_KNOWNHOST_CHECK_MATCH) {
        throw std::runtime_error("SSH host key for " + hostEntry + " is missing or differs from known_hosts.");
    }

    char* available = libssh2_userauth_list(session.ssh, user.c_str(), static_cast<unsigned int>(user.size()));
    const std::string methods = available ? available : "";
    if (!libssh2_userauth_authenticated(session.ssh)) {
        int status = -1;
        if (methods.find("password") != std::string::npos) {
            status = libssh2_userauth_password(session.ssh, user.c_str(), password.c_str());
        } else if (methods.find("keyboard-interactive") != std::string::npos) {
            *libssh2_session_abstract(session.ssh) = const_cast<std::string*>(&password);
            status = libssh2_userauth_keyboard_interactive(session.ssh, user.c_str(), keyboardPassword);
            *libssh2_session_abstract(session.ssh) = nullptr;
        }
        if (status != 0) session.error("SSH authentication failed");
    }
    if (openSftp) {
        session.sftp = libssh2_sftp_init(session.ssh);
        if (!session.sftp) session.error("Cannot initialize SFTP");
    }
}

SftpClient::~SftpClient() = default;

std::string SftpClient::path(const std::string& relative) const {
    return relative.empty() ? directory_ : directory_ + "/" + relative;
}

void SftpClient::useDirectory(const std::string& name) {
    std::array<char, 4096> home{};
    const int length = libssh2_sftp_realpath(session_->sftp, ".", home.data(), home.size());
    if (length <= 0) session_->error("Cannot resolve the server home directory");
    directory_ = std::string(home.data(), static_cast<std::size_t>(length));
    if (directory_.back() != '/') directory_ += '/';
    directory_ += name;
    LIBSSH2_SFTP_ATTRIBUTES attributes{};
    if (libssh2_sftp_lstat(session_->sftp, directory_.c_str(), &attributes) != 0 ||
        !(attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) || !LIBSSH2_SFTP_S_ISDIR(attributes.permissions)) {
        throw std::runtime_error("Remote folder unavailable. Create " + directory_ + " in SFTP first.");
    }
}

std::vector<SftpEntry> SftpClient::list(const std::string& relative) {
    const std::string remote = path(relative);
    auto directory = session_->open(remote, 0, 0, LIBSSH2_SFTP_OPENDIR);
    std::array<char, 4096> buffer{};
    std::vector<SftpEntry> entries;
    for (;;) {
        LIBSSH2_SFTP_ATTRIBUTES attributes{};
        const int length = libssh2_sftp_readdir(directory.get(), buffer.data(), buffer.size(), &attributes);
        if (length < 0) session_->error("Cannot list " + remote);
        if (length == 0) break;
        if (!(attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS)) continue;
        std::string name(buffer.data(), static_cast<std::size_t>(length));
        if (LIBSSH2_SFTP_S_ISDIR(attributes.permissions)) {
            entries.push_back({std::move(name), true, std::nullopt});
        } else if (LIBSSH2_SFTP_S_ISREG(attributes.permissions)) {
            entries.push_back({std::move(name), false, fileStamp(attributes)});
        }
    }
    session_->finish(directory, remote);
    return entries;
}

std::optional<Stamp> SftpClient::stamp(const std::string& relative) {
    const std::string remote = path(relative);
    LIBSSH2_SFTP_ATTRIBUTES attributes{};
    const int status = libssh2_sftp_lstat(session_->sftp, remote.c_str(), &attributes);
    if (status == LIBSSH2_ERROR_SFTP_PROTOCOL &&
        libssh2_sftp_last_error(session_->sftp) == LIBSSH2_FX_NO_SUCH_FILE) return std::nullopt;
    if (status != 0) session_->error("Cannot stat " + remote);
    if (!(attributes.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) || !LIBSSH2_SFTP_S_ISREG(attributes.permissions)) {
        throw std::runtime_error("Remote path is not a regular file: " + remote);
    }
    return fileStamp(attributes);
}

void SftpClient::makeDirectory(const std::string& relative) {
    const auto remote = path(relative);
    if (libssh2_sftp_mkdir(session_->sftp, remote.c_str(), 0700) != 0) session_->error("Cannot create " + remote);
}

void SftpClient::read(const std::string& relative,
                      const std::function<bool(const char*, std::size_t)>& consume) {
    const auto remote = path(relative);
    auto handle = session_->open(remote, LIBSSH2_FXF_READ, 0, LIBSSH2_SFTP_OPENFILE);
    std::array<char, 64 * 1024> buffer{};
    for (;;) {
        const auto count = libssh2_sftp_read(handle.get(), buffer.data(), buffer.size());
        if (count < 0) session_->error("Cannot read " + remote);
        if (count == 0 || !consume(buffer.data(), static_cast<std::size_t>(count))) break;
    }
    session_->finish(handle, remote);
}

void SftpClient::send(const std::filesystem::path& file, const std::string& relative) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open the local upload file.");
    const auto remote = path(relative);
    auto handle = session_->open(remote, LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_EXCL,
                                 0600, LIBSSH2_SFTP_OPENFILE);
    std::array<char, 64 * 1024> buffer{};
    while (input.read(buffer.data(), buffer.size()) || input.gcount() > 0) {
        const auto count = static_cast<std::size_t>(input.gcount());
        for (std::size_t offset = 0; offset < count;) {
            const auto written = libssh2_sftp_write(handle.get(), buffer.data() + offset, count - offset);
            if (written <= 0) session_->error("Cannot write " + remote);
            offset += static_cast<std::size_t>(written);
        }
    }
    if (input.bad()) throw std::runtime_error("Could not finish reading the local upload file.");
    session_->finish(handle, remote);
}

void SftpClient::replace(const std::string& from, const std::string& to, bool destinationExists) {
    const auto source = path(from);
    const auto target = path(to);
    int status = 0;
    if (destinationExists) {
        status = libssh2_sftp_posix_rename_ex(session_->sftp, source.data(), source.size(), target.data(), target.size());
    } else {
        status = libssh2_sftp_rename_ex(session_->sftp, source.data(), static_cast<unsigned int>(source.size()),
                    target.data(), static_cast<unsigned int>(target.size()), 0);
    }
    if (status != 0) session_->error("Cannot publish " + target);
}

void SftpClient::removeTemporary(const std::string& relative) noexcept {
    try {
        const auto remote = path(relative);
        libssh2_sftp_unlink(session_->sftp, remote.c_str());
    } catch (...) {
        // A connection failure can leave a temporary file, which scans ignore.
    }
}

void SftpClient::startWatch() {
    auto& session = *session_;
    session.watch = libssh2_channel_open_session(session.ssh);
    if (!session.watch) session.error("Cannot open the SSH notification channel");
    if (libssh2_channel_handle_extended_data2(session.watch, LIBSSH2_CHANNEL_EXTENDED_DATA_MERGE) != 0 ||
        libssh2_channel_exec(session.watch, "exec \"$HOME/sftp-directory-watch\"") != 0) {
        session.error("Cannot start sftp-directory-watch");
    }
    const auto first = session.readLine();
    if (!first || *first != "READY") {
        throw std::runtime_error("Install sftp-directory-watch in the server home directory. " +
                                 first.value_or("The remote watcher produced no output."));
    }
    // After the startup handshake, an idle notification channel blocks indefinitely.
    libssh2_session_set_timeout(session.ssh, 0);
}

bool SftpClient::nextNotification() {
    const auto line = session_->readLine();
    if (!line) return false;
    if (*line != "CHANGE") throw std::runtime_error("Remote watcher: " + *line);
    return true;
}

void SftpClient::interruptWatch() noexcept {
#ifdef _WIN32
    shutdown(session_->socket, SD_BOTH);
#else
    shutdown(session_->socket, SHUT_RDWR);
#endif
}
