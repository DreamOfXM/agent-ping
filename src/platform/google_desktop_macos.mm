#if defined(__APPLE__) && !defined(AP_GOOGLE_DESKTOP_PURE_PROBE)
#import <Cocoa/Cocoa.h>

#include "google_desktop.h"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <curl/curl.h>
#include <filesystem>
#include <fcntl.h>
#include <future>
#include <libproc.h>
#include <memory>
#include <mutex>
#include <poll.h>
#include <sys/proc_info.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;

double wall_time() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool owned_directory(const std::string& path) {
    struct stat st{};
    return !lstat(path.c_str(),&st) && S_ISDIR(st.st_mode) && st.st_uid == getuid() &&
           !(st.st_mode & 0022);
}

bool discover_hub(const std::string& home, std::string& path, bool& source) {
    namespace fs = std::filesystem;
    const std::string daemon = home + "/.gemini/antigravity/daemon";
    struct stat directory{};
    source = !lstat(daemon.c_str(),&directory);
    if (!source) return false;
    if (!owned_directory(home) || !owned_directory(home + "/.gemini") ||
        !owned_directory(home + "/.gemini/antigravity") || !owned_directory(daemon)) return false;
    std::error_code ec;
    fs::directory_iterator it(daemon,ec), end;
    timespec latest{};
    std::size_t inspected = 0;
    for (; it != end && !ec && inspected < 1024; it.increment(ec), ++inspected) {
        const std::string name = it->path().filename().string();
        if (name.compare(0,4,"hub_") || name.size() < 10 ||
            name.compare(name.size()-5,5,".json")) continue;
        struct stat st{};
        const std::string candidate = it->path().string();
        if (lstat(candidate.c_str(),&st)) continue;
        if (path.empty() || st.st_mtimespec.tv_sec > latest.tv_sec ||
            (st.st_mtimespec.tv_sec == latest.tv_sec && st.st_mtimespec.tv_nsec > latest.tv_nsec) ||
            (st.st_mtimespec.tv_sec == latest.tv_sec && st.st_mtimespec.tv_nsec == latest.tv_nsec && candidate > path)) {
            path = candidate; latest = st.st_mtimespec;
        }
    }
    return !ec && inspected < 1024 && !path.empty();
}

bool read_hub(const std::string& path, ap::AntigravityHub& hub, std::string& identity) {
    int fd = open(path.c_str(),O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return false;
    struct Close { int fd; ~Close() { close(fd); } } close_fd{fd};
    struct stat st{};
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() ||
        (st.st_mode & 0022) || st.st_size <= 0 || st.st_size > 64 * 1024) return false;
    std::string body(static_cast<std::size_t>(st.st_size),'\0');
    std::size_t got = 0;
    while (got < body.size()) {
        ssize_t n = pread(fd,&body[got],body.size()-got,static_cast<off_t>(got));
        if (n <= 0) return false;
        got += static_cast<std::size_t>(n);
    }
    struct stat after{};
    if (fstat(fd,&after) || after.st_size != st.st_size || after.st_uid != st.st_uid ||
        (after.st_mode & 0022) || after.st_mtimespec.tv_sec != st.st_mtimespec.tv_sec ||
        after.st_mtimespec.tv_nsec != st.st_mtimespec.tv_nsec || !ap::parse_antigravity_hub(body,hub)) return false;
    identity = std::to_string(st.st_dev) + ":" + std::to_string(st.st_ino) + ":" +
               std::to_string(st.st_mtimespec.tv_sec) + ":" + std::to_string(st.st_mtimespec.tv_nsec);
    return true;
}

bool process_context(int pid, std::string& identity) {
    struct proc_bsdinfo process{};
    if (proc_pidinfo(pid,PROC_PIDTBSDINFO,0,&process,sizeof(process)) != sizeof(process) ||
        process.pbi_pid != static_cast<unsigned>(pid) || process.pbi_uid != getuid() ||
        process.pbi_ruid != getuid() || !process.pbi_start_tvsec) return false;
    char path[PROC_PIDPATHINFO_MAXSIZE]{};
    if (proc_pidpath(pid,path,sizeof(path)) <= 0 || path[0] != '/') return false;
    char canonical[PATH_MAX]{};
    if (!realpath(path,canonical)) return false;
    const std::string executable(canonical);
    const std::string name = std::filesystem::path(executable).filename().string();
    if ((name != "language_server" && name != "language_server_macos_arm" && name != "language_server_macos_arm64") ||
        executable.find("/Antigravity.app/Contents/") == std::string::npos) return false;
    struct stat st{};
    if (stat(canonical,&st) || !S_ISREG(st.st_mode) || (st.st_mode & 0022) ||
        (st.st_uid != 0 && st.st_uid != getuid())) return false;
    identity = std::to_string(pid) + ":" + std::to_string(process.pbi_start_tvsec) + ":" +
               std::to_string(process.pbi_start_tvusec);
    return true;
}

bool owns_listener(int pid, int port) {
    int needed = proc_pidinfo(pid,PROC_PIDLISTFDS,0,nullptr,0);
    if (needed <= 0 || needed > static_cast<int>(8192 * sizeof(proc_fdinfo))) return false;
    std::vector<proc_fdinfo> fds(static_cast<std::size_t>(needed) / sizeof(proc_fdinfo) + 32);
    int got = proc_pidinfo(pid,PROC_PIDLISTFDS,0,fds.data(),static_cast<int>(fds.size()*sizeof(proc_fdinfo)));
    if (got <= 0 || got >= static_cast<int>(fds.size()*sizeof(proc_fdinfo))) return false;
    for (int i = 0; i < got / static_cast<int>(sizeof(proc_fdinfo)); ++i) {
        if (fds[i].proc_fdtype != PROX_FDTYPE_SOCKET) continue;
        socket_fdinfo socket{};
        if (proc_pidfdinfo(pid,fds[i].proc_fd,PROC_PIDFDSOCKETINFO,&socket,sizeof(socket)) != sizeof(socket) ||
            socket.psi.soi_kind != SOCKINFO_TCP || socket.psi.soi_type != SOCK_STREAM ||
            socket.psi.soi_family != AF_INET || socket.psi.soi_protocol != IPPROTO_TCP) continue;
        const auto& tcp = socket.psi.soi_proto.pri_tcp;
        const auto& ip = tcp.tcpsi_ini;
        if (tcp.tcpsi_state != TSI_S_LISTEN || !(ip.insi_vflag & INI_IPV4) ||
            ntohs(static_cast<uint16_t>(ip.insi_lport)) != port) continue;
        uint32_t address = ntohl(ip.insi_laddr.ina_46.i46a_addr4.s_addr);
        if (address == INADDR_LOOPBACK || address == INADDR_ANY) return true;
    }
    return false;
}

enum class PeerOwnership { matched, pending, failed };

PeerOwnership accepted_peer(int pid, int port, uint16_t client_port, Deadline deadline) {
    int needed = proc_pidinfo(pid,PROC_PIDLISTFDS,0,nullptr,0);
    if (needed <= 0 || needed > static_cast<int>(8192 * sizeof(proc_fdinfo))) return PeerOwnership::failed;
    std::vector<proc_fdinfo> fds(static_cast<std::size_t>(needed) / sizeof(proc_fdinfo) + 32);
    const int capacity = static_cast<int>(fds.size() * sizeof(proc_fdinfo));
    int got = proc_pidinfo(pid,PROC_PIDLISTFDS,0,fds.data(),capacity);
    if (got <= 0 || got >= capacity || got % sizeof(proc_fdinfo)) return PeerOwnership::failed;
    for (int i = 0; i < got / static_cast<int>(sizeof(proc_fdinfo)); ++i) {
        if (Clock::now() >= deadline) return PeerOwnership::failed;
        if (fds[i].proc_fdtype != PROX_FDTYPE_SOCKET) continue;
        socket_fdinfo socket{};
        if (proc_pidfdinfo(pid,fds[i].proc_fd,PROC_PIDFDSOCKETINFO,&socket,sizeof(socket)) != sizeof(socket) ||
            socket.psi.soi_kind != SOCKINFO_TCP || socket.psi.soi_type != SOCK_STREAM ||
            socket.psi.soi_family != AF_INET || socket.psi.soi_protocol != IPPROTO_TCP) continue;
        const auto& tcp = socket.psi.soi_proto.pri_tcp;
        const auto& ip = tcp.tcpsi_ini;
        if (tcp.tcpsi_state == TSI_S_ESTABLISHED && (ip.insi_vflag & INI_IPV4) &&
            ntohs(static_cast<uint16_t>(ip.insi_lport)) == port &&
            ntohs(static_cast<uint16_t>(ip.insi_fport)) == client_port &&
            ip.insi_laddr.ina_46.i46a_addr4.s_addr == htonl(INADDR_LOOPBACK) &&
            ip.insi_faddr.ina_46.i46a_addr4.s_addr == htonl(INADDR_LOOPBACK)) return PeerOwnership::matched;
    }
    return PeerOwnership::pending;
}

long remaining_ms(Deadline deadline) {
    return std::max(0L,static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - Clock::now()).count()));
}

struct CurlRequestContext {
    const ap::AntigravityHub& hub;
    const std::string& process_identity;
    Deadline deadline;
    Deadline connect_deadline;
    curl_socket_t verified_socket = CURL_SOCKET_BAD;
    uint16_t client_port = 0;
    bool open_attempted = false;
    std::size_t header_bytes = 0;
    std::string body;
    Deadline last_activity = Clock::now();
    curl_off_t downloaded = 0;
    curl_off_t uploaded = 0;

    CurlRequestContext(const ap::AntigravityHub& hub, const std::string& identity,
                       Deadline deadline, Deadline connect_deadline)
        : hub(hub), process_identity(identity), deadline(deadline), connect_deadline(connect_deadline) {}
};

struct OwnedSocket {
    int fd;
    ~OwnedSocket() { if (fd >= 0) close(fd); }
    int release() { int result = fd; fd = -1; return result; }
};

curl_socket_t open_verified_socket(void* user, curlsocktype purpose, curl_sockaddr* address) noexcept {
    auto& context = *static_cast<CurlRequestContext*>(user);
    // Never permit libcurl to retry with a different TCP connection.
    if (context.open_attempted) return CURL_SOCKET_BAD;
    context.open_attempted = true;
    try {
        if (purpose != CURLSOCKTYPE_IPCXN || !address || address->family != AF_INET ||
            address->socktype != SOCK_STREAM || address->protocol != IPPROTO_TCP ||
            address->addrlen != sizeof(sockaddr_in) || !remaining_ms(context.connect_deadline)) return CURL_SOCKET_BAD;
        sockaddr_in requested{};
        std::memcpy(&requested,&address->addr,sizeof(requested));
        if (requested.sin_family != AF_INET || requested.sin_addr.s_addr != htonl(INADDR_LOOPBACK) ||
            ntohs(requested.sin_port) != context.hub.http_port) return CURL_SOCKET_BAD;
        std::string identity;
        if (!process_context(context.hub.pid,identity) || identity != context.process_identity ||
            !owns_listener(context.hub.pid,context.hub.http_port)) return CURL_SOCKET_BAD;

        OwnedSocket socket{::socket(AF_INET,SOCK_STREAM,IPPROTO_TCP)};
        if (socket.fd < 0) return CURL_SOCKET_BAD;
        int flags = fcntl(socket.fd,F_GETFD);
        if (flags < 0 || fcntl(socket.fd,F_SETFD,flags | FD_CLOEXEC) < 0) return CURL_SOCKET_BAD;
        flags = fcntl(socket.fd,F_GETFL);
        if (flags < 0 || fcntl(socket.fd,F_SETFL,flags | O_NONBLOCK) < 0) return CURL_SOCKET_BAD;
        int one = 1;
        if (setsockopt(socket.fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one))) return CURL_SOCKET_BAD;
        sockaddr_in peer{};
        peer.sin_len = sizeof(peer);
        peer.sin_family = AF_INET;
        peer.sin_port = htons(static_cast<uint16_t>(context.hub.http_port));
        peer.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (!remaining_ms(context.connect_deadline)) return CURL_SOCKET_BAD;
        if (connect(socket.fd,reinterpret_cast<const sockaddr*>(&peer),sizeof(peer)) < 0 &&
            errno != EINPROGRESS && errno != EINTR) return CURL_SOCKET_BAD;
        for (;;) {
            const long left = remaining_ms(context.connect_deadline);
            if (!left) return CURL_SOCKET_BAD;
            pollfd ready{socket.fd,POLLOUT,0};
            int status = poll(&ready,1,static_cast<int>(left));
            if (status < 0 && errno == EINTR) continue;
            if (status <= 0 || !(ready.revents & POLLOUT) ||
                (ready.revents & (POLLERR | POLLHUP | POLLNVAL))) return CURL_SOCKET_BAD;
            int error = 0;
            socklen_t length = sizeof(error);
            if (getsockopt(socket.fd,SOL_SOCKET,SO_ERROR,&error,&length) || error) return CURL_SOCKET_BAD;
            break;
        }
        sockaddr_in local{}, connected{};
        socklen_t length = sizeof(local);
        if (getsockname(socket.fd,reinterpret_cast<sockaddr*>(&local),&length) || length != sizeof(local) ||
            local.sin_family != AF_INET || local.sin_addr.s_addr != htonl(INADDR_LOOPBACK) ||
            !local.sin_port) return CURL_SOCKET_BAD;
        length = sizeof(connected);
        if (getpeername(socket.fd,reinterpret_cast<sockaddr*>(&connected),&length) || length != sizeof(connected) ||
            connected.sin_family != AF_INET || connected.sin_addr.s_addr != peer.sin_addr.s_addr ||
            connected.sin_port != peer.sin_port) return CURL_SOCKET_BAD;
        context.client_port = ntohs(local.sin_port);
        for (;;) {
            if (!remaining_ms(context.connect_deadline) ||
                !process_context(context.hub.pid,identity) || identity != context.process_identity) return CURL_SOCKET_BAD;
            const auto ownership = accepted_peer(context.hub.pid,context.hub.http_port,
                                                  context.client_port,context.connect_deadline);
            if (ownership == PeerOwnership::failed) return CURL_SOCKET_BAD;
            if (ownership == PeerOwnership::matched) {
                if (!process_context(context.hub.pid,identity) || identity != context.process_identity ||
                    !owns_listener(context.hub.pid,context.hub.http_port) ||
                    !remaining_ms(context.connect_deadline)) return CURL_SOCKET_BAD;
                context.verified_socket = socket.release();
                return context.verified_socket;
            }
            // The daemon may not have published its accepted fd yet; no HTTP bytes have been sent.
            const long pause = std::min(5L,remaining_ms(context.connect_deadline));
            if (!pause || (poll(nullptr,0,static_cast<int>(pause)) < 0 && errno != EINTR)) return CURL_SOCKET_BAD;
        }
    } catch (...) { return CURL_SOCKET_BAD; }
}

int already_connected_socket(void* user, curl_socket_t fd, curlsocktype purpose) noexcept {
    auto& context = *static_cast<CurlRequestContext*>(user);
    try {
        std::string identity;
        if (purpose != CURLSOCKTYPE_IPCXN || fd == CURL_SOCKET_BAD || fd != context.verified_socket ||
            !remaining_ms(context.connect_deadline) || !process_context(context.hub.pid,identity) ||
            identity != context.process_identity || !owns_listener(context.hub.pid,context.hub.http_port) ||
            accepted_peer(context.hub.pid,context.hub.http_port,context.client_port,
                          context.connect_deadline) != PeerOwnership::matched ||
            !process_context(context.hub.pid,identity) || identity != context.process_identity ||
            !remaining_ms(context.connect_deadline)) return CURL_SOCKOPT_ERROR;
        return CURL_SOCKOPT_ALREADY_CONNECTED;
    } catch (...) { return CURL_SOCKOPT_ERROR; }
}

size_t receive_body(char* data, size_t size, size_t count, void* user) noexcept {
    auto& context = *static_cast<CurlRequestContext*>(user);
    const auto left = ap::google_desktop_max_bytes - context.body.size();
    if (!size || count > left / size || Clock::now() >= context.deadline) return 0;
    const auto bytes = size * count;
    try { context.body.append(data,bytes); } catch (...) { return 0; }
    if (bytes) context.last_activity = Clock::now();
    return bytes;
}

size_t receive_headers(char*, size_t size, size_t count, void* user) noexcept {
    auto& context = *static_cast<CurlRequestContext*>(user);
    const auto left = 64 * 1024 - context.header_bytes;
    if (!size || count > left / size || Clock::now() >= context.deadline) return 0;
    const auto bytes = size * count;
    context.header_bytes += bytes;
    if (bytes) context.last_activity = Clock::now();
    return bytes;
}

int request_progress(void* user, curl_off_t, curl_off_t downloaded, curl_off_t, curl_off_t uploaded) noexcept {
    auto& context = *static_cast<CurlRequestContext*>(user);
    const auto now = Clock::now();
    if (downloaded != context.downloaded || uploaded != context.uploaded) {
        context.last_activity = now;
        context.downloaded = downloaded;
        context.uploaded = uploaded;
    }
    return now >= context.deadline || now - context.last_activity >= std::chrono::milliseconds(2500) ? 1 : 0;
}

struct CurlHeaders {
    curl_slist* list = nullptr;
    ~CurlHeaders() { curl_slist_free_all(list); }
    bool add(const char* header) {
        curl_slist* next = curl_slist_append(list,header);
        if (!next) return false;
        list = next;
        return true;
    }
};

struct RequestResult {
    std::string body;
    bool ok = false;
    double seen_at = 0;
};

RequestResult perform_request(const ap::AntigravityHub& hub, const std::string& method,
                              const std::string& process_identity, Deadline shared_deadline) noexcept {
    try {
        static std::once_flag once;
        static CURLcode initialized = CURLE_FAILED_INIT;
        std::call_once(once,[] { initialized = curl_global_init(CURL_GLOBAL_DEFAULT); });
        if (initialized != CURLE_OK) return {};
        const auto started = Clock::now();
        const auto deadline = std::min(shared_deadline,started + std::chrono::milliseconds(3500));
        CurlRequestContext context{hub,process_identity,deadline,
            std::min(deadline,started + std::chrono::milliseconds(2500))};
        CurlHeaders headers;
        std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> easy(curl_easy_init(),&curl_easy_cleanup);
        if (!easy || !remaining_ms(deadline)) return {};
        const std::string url = "http://127.0.0.1:" + std::to_string(hub.http_port) +
            "/exa.language_server_pb.LanguageServerService/" + method;
        const std::string csrf = "X-Codeium-Csrf-Token: " + hub.csrf_token;
        if (!headers.add("Content-Type: application/json") || !headers.add(csrf.c_str()) ||
            !headers.add("Expect:")) return {};
        auto option = [&](CURLoption key, auto value) { return curl_easy_setopt(easy.get(),key,value) == CURLE_OK; };
        const long resource_ms = remaining_ms(deadline);
        const long connect_ms = remaining_ms(context.connect_deadline);
        if (!resource_ms || !connect_ms ||
            !option(CURLOPT_URL,url.c_str()) ||
            !option(CURLOPT_PROTOCOLS_STR,"http") || !option(CURLOPT_REDIR_PROTOCOLS_STR,"http") ||
            !option(CURLOPT_PROXY,"") || !option(CURLOPT_PRE_PROXY,"") || !option(CURLOPT_NOPROXY,"*") ||
            !option(CURLOPT_FOLLOWLOCATION,0L) || !option(CURLOPT_MAXREDIRS,0L) ||
            !option(CURLOPT_NETRC,static_cast<long>(CURL_NETRC_IGNORED)) ||
            !option(CURLOPT_HTTPAUTH,static_cast<long>(CURLAUTH_NONE)) ||
            !option(CURLOPT_PROXYAUTH,static_cast<long>(CURLAUTH_NONE)) || !option(CURLOPT_UNRESTRICTED_AUTH,0L) ||
            !option(CURLOPT_COOKIE,static_cast<const char*>(nullptr)) ||
            !option(CURLOPT_COOKIEFILE,static_cast<const char*>(nullptr)) ||
            !option(CURLOPT_COOKIEJAR,static_cast<const char*>(nullptr)) ||
            !option(CURLOPT_NOSIGNAL,1L) || !option(CURLOPT_FRESH_CONNECT,1L) || !option(CURLOPT_FORBID_REUSE,1L) ||
            !option(CURLOPT_HTTP_VERSION,static_cast<long>(CURL_HTTP_VERSION_1_1)) || !option(CURLOPT_HTTP09_ALLOWED,0L) ||
            !option(CURLOPT_POST,1L) || !option(CURLOPT_POSTFIELDS,"{}") || !option(CURLOPT_POSTFIELDSIZE,2L) ||
            !option(CURLOPT_HTTPHEADER,headers.list) ||
            !option(CURLOPT_CONNECTTIMEOUT_MS,connect_ms) || !option(CURLOPT_TIMEOUT_MS,resource_ms) ||
            !option(CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(ap::google_desktop_max_bytes)) ||
            !option(CURLOPT_OPENSOCKETFUNCTION,static_cast<curl_opensocket_callback>(open_verified_socket)) ||
            !option(CURLOPT_OPENSOCKETDATA,&context) ||
            !option(CURLOPT_SOCKOPTFUNCTION,static_cast<curl_sockopt_callback>(already_connected_socket)) ||
            !option(CURLOPT_SOCKOPTDATA,&context) ||
            !option(CURLOPT_WRITEFUNCTION,static_cast<curl_write_callback>(receive_body)) ||
            !option(CURLOPT_WRITEDATA,&context) ||
            !option(CURLOPT_HEADERFUNCTION,static_cast<curl_write_callback>(receive_headers)) ||
            !option(CURLOPT_HEADERDATA,&context) ||
            !option(CURLOPT_NOPROGRESS,0L) ||
            !option(CURLOPT_XFERINFOFUNCTION,static_cast<curl_xferinfo_callback>(request_progress)) ||
            !option(CURLOPT_XFERINFODATA,&context)) return {};
        const CURLcode result = curl_easy_perform(easy.get());
        long status = 0;
        if (result != CURLE_OK || Clock::now() >= deadline ||
            curl_easy_getinfo(easy.get(),CURLINFO_RESPONSE_CODE,&status) != CURLE_OK || status != 200) return {};
        return {std::move(context.body),true,wall_time()};
    } catch (...) { return {}; }
}

std::future<RequestResult> begin_request(const ap::AntigravityHub& hub, const char* method,
                                        const std::string& process_identity, Deadline deadline) {
    try {
        return std::async(std::launch::async,[hub,method = std::string(method),process_identity,deadline] {
            return perform_request(hub,method,process_identity,deadline);
        });
    } catch (...) { return {}; }
}

bool finish_request(std::future<RequestResult>& pending, std::string& body, double& seen_at) {
    if (!pending.valid()) return false;
    try {
        // get joins the bounded worker; an unconsumed async future also waits on destruction.
        RequestResult result = pending.get();
        if (!result.ok) return false;
        body = std::move(result.body);
        seen_at = result.seen_at;
        return true;
    } catch (...) { return false; }
}

}

namespace ap {

GoogleDesktopPlatformResult google_desktop_platform(const std::string& home,
                                                   const std::string& cached_endpoint,
                                                   double quota_refresh_after) {
    @autoreleasepool {
        GoogleDesktopPlatformResult out;
        NSWorkspace* workspace = [NSWorkspace sharedWorkspace];
        out.gemini_available = [workspace URLForApplicationWithBundleIdentifier:@"com.google.GeminiMacOS"] != nil ||
                              [[NSFileManager defaultManager] fileExistsAtPath:@"/Applications/Gemini.app"];
        for (NSRunningApplication* app in [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.google.GeminiMacOS"]) {
            if (app.terminated) continue;
            out.gemini_available = true; out.gemini_running = true;
            out.gemini_pid = app.processIdentifier;
            if (app.launchDate) out.gemini_launched_at = app.launchDate.timeIntervalSince1970;
            break;
        }
        out.antigravity_available = [[NSFileManager defaultManager] fileExistsAtPath:@"/Applications/Antigravity.app"];
        bool source = false;
        std::string path;
        if (!discover_hub(home,path,source)) {
            out.antigravity_available = out.antigravity_available || source;
            if (out.antigravity_available) out.antigravity_error = "Antigravity daemon unavailable or unverified";
            return out;
        }
        out.antigravity_available = true;
        AntigravityHub hub;
        std::string config_identity, process_identity;
        if (!read_hub(path,hub,config_identity) || !process_context(hub.pid,process_identity) ||
            !owns_listener(hub.pid,hub.http_port)) {
            out.antigravity_error = "Antigravity local endpoint unverified";
            return out;
        }
        out.endpoint_key = config_identity + ":" + process_identity + ":" + std::to_string(hub.http_port);
        const bool fetch_quota = out.endpoint_key != cached_endpoint || wall_time() >= quota_refresh_after;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3800);
        std::string checked_identity;
        // Recheck process lifetime and listener immediately before any token-bearing requests.
        if (!process_context(hub.pid,checked_identity) || checked_identity != process_identity ||
            !owns_listener(hub.pid,hub.http_port)) {
            out.endpoint_key.clear(); out.antigravity_error = "Antigravity local endpoint changed";
            return out;
        }
        auto tasks = begin_request(hub,"GetAllCascadeTrajectories",process_identity,deadline);
        std::future<RequestResult> quota;
        std::future<RequestResult> summary;
        if (fetch_quota) {
            if (process_context(hub.pid,checked_identity) && checked_identity == process_identity &&
                owns_listener(hub.pid,hub.http_port)) {
                out.quota_attempted = true;
                quota = begin_request(hub,"GetUserStatus",process_identity,deadline);
                // 周额度只在 RetrieveUserQuotaSummary 里，GetUserStatus 逐条 quotaInfo 只有
                // 5 小时窗。这一路是 best-effort：老版本端点回 501 就只剩 5 小时那一套，
                // 不能把它算进「请求失败」——那会把本来读得到的额度整卡判成待更新。
                summary = begin_request(hub,"RetrieveUserQuotaSummary",process_identity,deadline);
            } else out.antigravity_error = "Antigravity local endpoint changed";
        }
        out.tasks_ok = finish_request(tasks,out.tasks_json,out.tasks_seen_at);
        if (out.quota_attempted) {
            out.quota_ok = finish_request(quota,out.quota_json,out.quota_seen_at);
            out.summary_ok = finish_request(summary,out.summary_json,out.summary_seen_at);
        }
        if (!process_context(hub.pid,checked_identity) || checked_identity != process_identity ||
            !owns_listener(hub.pid,hub.http_port)) {
            out.tasks_ok = false; out.quota_ok = false; out.summary_ok = false;
            out.tasks_json.clear(); out.quota_json.clear(); out.summary_json.clear();
            out.tasks_seen_at = 0; out.quota_seen_at = 0; out.summary_seen_at = 0;
            out.endpoint_key.clear();
            out.antigravity_error = "Antigravity local endpoint changed";
        } else if (out.antigravity_error.empty() && (!out.tasks_ok || (out.quota_attempted && !out.quota_ok))) {
            out.antigravity_error = "Antigravity local status request failed";
        }
        return out;
    }
}

}
#endif
