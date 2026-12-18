#if defined(__APPLE__) && !defined(AP_GOOGLE_DESKTOP_PURE_PROBE)
#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>

#include "google_desktop.h"
#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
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
    std::size_t max_body = ap::google_desktop_max_bytes;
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
    if (context.body.size() > context.max_body) return 0;
    const auto left = context.max_body - context.body.size();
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
                              const std::string& process_identity, Deadline shared_deadline,
                              const std::string& payload = "{}",
                              std::size_t max_body = ap::google_desktop_max_bytes) noexcept {
    try {
        static std::once_flag once;
        static CURLcode initialized = CURLE_FAILED_INIT;
        std::call_once(once,[] { initialized = curl_global_init(CURL_GLOBAL_DEFAULT); });
        if (initialized != CURLE_OK) return {};
        const auto started = Clock::now();
        const auto deadline = std::min(shared_deadline,started + std::chrono::milliseconds(3500));
        CurlRequestContext context{hub,process_identity,deadline,
            std::min(deadline,started + std::chrono::milliseconds(2500))};
        context.max_body = max_body;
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
            !option(CURLOPT_POST,1L) || !option(CURLOPT_POSTFIELDS,payload.data()) ||
            !option(CURLOPT_POSTFIELDSIZE,static_cast<long>(payload.size())) ||
            !option(CURLOPT_HTTPHEADER,headers.list) ||
            !option(CURLOPT_CONNECTTIMEOUT_MS,connect_ms) || !option(CURLOPT_TIMEOUT_MS,resource_ms) ||
            !option(CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(max_body)) ||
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
                                        const std::string& process_identity, Deadline deadline,
                                        const std::string& payload = "{}",
                                        std::size_t max_body = ap::google_desktop_max_bytes) {
    try {
        return std::async(std::launch::async,[hub,method = std::string(method),process_identity,deadline,
                                              payload,max_body] {
            return perform_request(hub,method,process_identity,deadline,payload,max_body);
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

// ---- Gemini 桌面 App「设置→用量限额」的 Accessibility 读取 ----
// 只碰设置窗（含 settings_search_field 标记的那扇窗），绝不遍历主窗口：主窗口里是聊天。
// 流程：没有设置窗时按菜单项的命令字符（"设置…" 的 ⌘,）触发打开 → 在边栏里按各语言
// 页名找到「用量限额」那一项、对它的 AXRow 设 AXSelected 切页 → 只收 AXStaticText →
// 自己打开的窗读完后关掉。Gemini 在前台时不动它的窗口（busy，稍后重试）。

struct GeminiUsageAx {
    bool attempted = false;
    bool ok = false;
    bool busy = false;
    bool refresh = false;   // 这次读数配了刷新动作（开窗/切到用量页/切行重进），不是被动读
    double seen_at = 0;
    std::string text;
};

// 自家按 Gemini 的「设置…」会让 Gemini 被激活成前台 App（实测 applicationDidBecomeActive）。
// >0 的这段里，面板的「失焦自动收」要认这是自家流程而不是用户切走了。
std::atomic<int> g_gemini_ax_focus{0};

NSString* ax_copy_string(AXUIElementRef el, CFStringRef attr) {
    CFTypeRef value = nullptr;
    NSString* out = nil;
    if (el && AXUIElementCopyAttributeValue(el, attr, &value) == kAXErrorSuccess && value) {
        if (CFGetTypeID(value) == CFStringGetTypeID()) out = [(__bridge NSString*)value copy];
        CFRelease(value);
    }
    return out;
}

bool ax_contains_identifier(AXUIElementRef el, NSString* identifier, int depth, int& nodes) {
    if (!el || depth > 24 || nodes >= 4000) return false;
    ++nodes;
    if ([ax_copy_string(el, (__bridge CFStringRef)@"AXIdentifier") isEqualToString:identifier])
        return true;
    CFTypeRef kids = nullptr;
    bool found = false;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) == kAXErrorSuccess && kids) {
        for (id child in (__bridge NSArray*)kids) {
            if ((found = ax_contains_identifier((__bridge AXUIElementRef)child, identifier,
                                                depth + 1, nodes))) break;
        }
        CFRelease(kids);
    }
    return found;
}

AXUIElementRef ax_copy_settings_window(AXUIElementRef app) {
    CFTypeRef wins = nullptr;
    AXUIElementRef found = nullptr;
    if (AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, &wins) == kAXErrorSuccess && wins) {
        for (id w in (__bridge NSArray*)wins) {
            AXUIElementRef win = (__bridge AXUIElementRef)w;
            NSString* title = ax_copy_string(win, kAXTitleAttribute);
            if ([title hasPrefix:@"Gemini - "] || [title hasPrefix:@"Gemini – "]) continue;
            int nodes = 0;
            if (ax_contains_identifier(win, @"settings_search_field", 0, nodes)) {
                found = (AXUIElementRef)CFRetain(win);
                break;
            }
        }
        CFRelease(wins);
    }
    return found;
}

AXUIElementRef ax_copy_labeled(AXUIElementRef el, NSArray<NSString*>* labels, int depth, int& nodes) {
    if (!el || depth > 24 || nodes >= 20000) return nullptr;
    ++nodes;
    CFStringRef attrs[4] = {kAXValueAttribute, kAXTitleAttribute, kAXDescriptionAttribute,
                            kAXHelpAttribute};
    for (int i = 0; i < 4; ++i) {
        NSString* value = ax_copy_string(el, attrs[i]);
        if (value && [labels containsObject:value]) return (AXUIElementRef)CFRetain(el);
    }
    CFTypeRef kids = nullptr;
    AXUIElementRef found = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) == kAXErrorSuccess && kids) {
        for (id child in (__bridge NSArray*)kids) {
            found = ax_copy_labeled((__bridge AXUIElementRef)child, labels, depth + 1, nodes);
            if (found) break;
        }
        CFRelease(kids);
    }
    return found;
}

AXUIElementRef ax_copy_row_ancestor(AXUIElementRef el) {
    AXUIElementRef cur = el ? (AXUIElementRef)CFRetain(el) : nullptr;
    for (int up = 0; cur && up < 6; ++up) {
        NSString* role = ax_copy_string(cur, kAXRoleAttribute);
        if ([role isEqualToString:@"AXRow"]) return cur;
        CFTypeRef parent = nullptr;
        AXUIElementRef next = nullptr;
        if (AXUIElementCopyAttributeValue(cur, kAXParentAttribute, &parent) == kAXErrorSuccess && parent) {
            next = (AXUIElementRef)parent;
            if (CFEqual(next, cur)) { CFRelease(parent); next = nullptr; }
        }
        CFRelease(cur);
        cur = next;
    }
    if (cur) CFRelease(cur);
    return nullptr;
}

NSString* ax_row_label(AXUIElementRef el, int depth, int& nodes) {
    if (!el || depth > 8 || nodes >= 200) return nil;
    ++nodes;
    NSString* role = ax_copy_string(el, kAXRoleAttribute);
    if ([role isEqualToString:@"AXUnknown"] || [role isEqualToString:@"AXStaticText"]) {
        NSString* value = ax_copy_string(el, kAXValueAttribute);
        if (value.length && value.length <= 64) return value;
    }
    CFTypeRef kids = nullptr;
    NSString* found = nil;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) == kAXErrorSuccess && kids) {
        for (id child in (__bridge NSArray*)kids) {
            found = ax_row_label((__bridge AXUIElementRef)child, depth + 1, nodes);
            if (found) break;
        }
        CFRelease(kids);
    }
    return found;
}

AXUIElementRef ax_copy_selected_row(AXUIElementRef el, int depth, int& nodes) {
    if (!el || depth > 30 || nodes >= 6000) return nullptr;
    ++nodes;
    NSString* role = ax_copy_string(el, kAXRoleAttribute);
    if ([role isEqualToString:@"AXOutline"]) {
        CFTypeRef rows = nullptr;
        AXUIElementRef picked = nullptr;
        if (AXUIElementCopyAttributeValue(el, kAXSelectedRowsAttribute, &rows) == kAXErrorSuccess && rows) {
            NSArray* arr = (__bridge NSArray*)rows;
            if (arr.count > 0) picked = (AXUIElementRef)CFRetain((__bridge AXUIElementRef)arr[0]);
            CFRelease(rows);
        }
        if (picked) return picked;
    } else if ([role isEqualToString:@"AXRow"]) {
        CFTypeRef selected = nullptr;
        bool on = false;
        if (AXUIElementCopyAttributeValue(el, kAXSelectedAttribute, &selected) == kAXErrorSuccess && selected) {
            on = CFGetTypeID(selected) == CFBooleanGetTypeID() &&
                 CFBooleanGetValue((CFBooleanRef)selected);
            CFRelease(selected);
        }
        return on ? (AXUIElementRef)CFRetain(el) : nullptr;
    }
    CFTypeRef kids = nullptr;
    AXUIElementRef found = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) == kAXErrorSuccess && kids) {
        for (id child in (__bridge NSArray*)kids) {
            found = ax_copy_selected_row((__bridge AXUIElementRef)child, depth + 1, nodes);
            if (found) break;
        }
        CFRelease(kids);
    }
    return found;
}

AXUIElementRef ax_copy_other_row(AXUIElementRef el, NSArray<NSString*>* skip, int depth, int& nodes) {
    if (!el || depth > 30 || nodes >= 6000) return nullptr;
    ++nodes;
    NSString* role = ax_copy_string(el, kAXRoleAttribute);
    if ([role isEqualToString:@"AXRow"]) {
        int label_nodes = 0;
        NSString* label = ax_row_label(el, 0, label_nodes);
        if (label.length && ![skip containsObject:label]) return (AXUIElementRef)CFRetain(el);
        return nullptr;
    }
    CFTypeRef kids = nullptr;
    AXUIElementRef found = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) == kAXErrorSuccess && kids) {
        for (id child in (__bridge NSArray*)kids) {
            found = ax_copy_other_row((__bridge AXUIElementRef)child, skip, depth + 1, nodes);
            if (found) break;
        }
        CFRelease(kids);
    }
    return found;
}

void ax_collect_usage_texts(AXUIElementRef el, NSMutableArray<NSString*>* out, int depth,
                            int& nodes, int& budget) {
    if (!el || depth > 40 || nodes >= 8000 || budget <= 0) return;
    ++nodes;
    NSString* role = ax_copy_string(el, kAXRoleAttribute);
    if ([role isEqualToString:@"AXStaticText"]) {
        NSString* value = ax_copy_string(el, kAXValueAttribute);
        if (value.length && value.length <= 240) {
            [out addObject:value];
            --budget;
        }
        return;
    }
    CFTypeRef kids = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) == kAXErrorSuccess && kids) {
        for (id child in (__bridge NSArray*)kids) {
            if (nodes >= 8000 || budget <= 0) break;
            ax_collect_usage_texts((__bridge AXUIElementRef)child, out, depth + 1, nodes, budget);
        }
        CFRelease(kids);
    }
}

AXUIElementRef ax_copy_menu_item(AXUIElementRef el, NSString* cmd, int depth, int& nodes) {
    if (!el || depth > 8 || nodes >= 6000) return nullptr;
    ++nodes;
    NSString* role = ax_copy_string(el, kAXRoleAttribute);
    if ([role isEqualToString:@"AXMenuItem"]) {
        if ([ax_copy_string(el, kAXMenuItemCmdCharAttribute) isEqualToString:cmd])
            return (AXUIElementRef)CFRetain(el);
        return nullptr;
    }
    CFTypeRef kids = nullptr;
    AXUIElementRef found = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) == kAXErrorSuccess && kids) {
        for (id child in (__bridge NSArray*)kids) {
            found = ax_copy_menu_item((__bridge AXUIElementRef)child, cmd, depth + 1, nodes);
            if (found) break;
        }
        CFRelease(kids);
    }
    return found;
}

bool ax_press_settings_menu(AXUIElementRef app) {
    CFTypeRef bar = nullptr;
    bool pressed = false;
    if (AXUIElementCopyAttributeValue(app, kAXMenuBarAttribute, &bar) == kAXErrorSuccess && bar) {
        int nodes = 0;
        AXUIElementRef item = ax_copy_menu_item((AXUIElementRef)bar, @",", 0, nodes);
        CFRelease(bar);
        if (item) {
            pressed = AXUIElementPerformAction(item, kAXPressAction) == kAXErrorSuccess;
            CFRelease(item);
        }
    }
    return pressed;
}

void ax_close_window(AXUIElementRef win) {
    CFTypeRef button = nullptr;
    if (AXUIElementCopyAttributeValue(win, kAXCloseButtonAttribute, &button) == kAXErrorSuccess && button) {
        AXUIElementPerformAction((AXUIElementRef)button, kAXPressAction);
        CFRelease(button);
    }
}

// 收集并判定这一页读没读全：expect_fresh 时等到「更新时间：刚刚」且两窗都在（给页面
// 渲染留 0.35s，最多 2.7s）；否则拿到能解析的文本就收。
bool ax_usage_reading(AXUIElementRef win, bool expect_fresh, double started_at, std::string& out_text) {
    std::string best;
    bool got = false;
    for (;;) {
        const double now = wall_time();
        @autoreleasepool {
            NSMutableArray<NSString*>* texts = [NSMutableArray array];
            int nodes = 0, budget = 160;
            ax_collect_usage_texts(win, texts, 0, nodes, budget);
            std::vector<std::string> lines;
            lines.reserve(texts.count);
            for (NSString* s in texts) {
                const char* utf8 = s.UTF8String;
                if (utf8) lines.emplace_back(utf8);
            }
            ap::GeminiUsageReading reading;
            if (ap::parse_gemini_usage_text(lines, now, reading) && reading.ok) {
                best.clear();
                for (const std::string& line : lines) {
                    if (!best.empty()) best += '\n';
                    best += line;
                }
                got = true;
                if (!expect_fresh) {
                    out_text = best;
                    return true;
                }
                const double elapsed = now - started_at;
                const bool fresh = reading.age_known && reading.age_seconds <= 0;
                if (fresh && reading.five_known && reading.week_known && elapsed >= 0.35) {
                    out_text = best;
                    return true;
                }
                if (elapsed >= 1.2) {
                    out_text = best;
                    return true;
                }
            }
        }
        if (now - started_at >= (expect_fresh ? 2.7 : 1.3)) break;
        usleep(110000);
    }
    if (got) {
        out_text = best;
        return true;
    }
    return false;
}

// 实时的前台 App pid：NSWorkspace.frontmostApplication 在扫描线程上读到的是旧缓存
//（21:09/21:10 实测：设置窗关掉后它仍报 Finder，lsappinfo 已是 Gemini），不能拿它判断
// 「现在前台是谁」。AX 的 focused application 是同步查询，拿到的才是当前前台。
pid_t ax_front_pid() {
    pid_t pid = 0;
    AXUIElementRef sys = AXUIElementCreateSystemWide();
    if (!sys) return 0;
    CFTypeRef fapp = nullptr;
    if (AXUIElementCopyAttributeValue(sys, kAXFocusedApplicationAttribute, &fapp) == kAXErrorSuccess && fapp) {
        if (AXUIElementGetPid((AXUIElementRef)fapp, &pid) != kAXErrorSuccess) pid = 0;
        CFRelease(fapp);
    }
    CFRelease(sys);
    return pid;
}

GeminiUsageAx read_gemini_usage(int pid, bool due) {
    GeminiUsageAx result;
    if (pid <= 0 || !AXIsProcessTrusted()) return result;
    pid_t front_pid = ax_front_pid();
    NSRunningApplication* front =
        front_pid > 0 ? [NSRunningApplication runningApplicationWithProcessIdentifier:front_pid] : nil;
    if (!front) {
        front = NSWorkspace.sharedWorkspace.frontmostApplication;
        front_pid = front ? front.processIdentifier : 0;
    }
    const bool gemini_front =
        front_pid == pid ||
        (front && [[front bundleIdentifier] isEqualToString:@"com.google.GeminiMacOS"]);
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    if (!app) return result;
    struct Release {
        AXUIElementRef ref;
        ~Release() { if (ref) CFRelease(ref); }
    } app_guard{app}, win_guard{nullptr};
    struct AxFocus {
        bool on = false;
        ~AxFocus() { if (on) g_gemini_ax_focus.fetch_sub(1); }
    } ax_focus;
    NSMutableArray<NSString*>* labels = [NSMutableArray array];
    for (const std::string& label : ap::gemini_usage_page_labels())
        [labels addObject:@(label.c_str())];

    AXUIElementRef win = ax_copy_settings_window(app);
    win_guard.ref = win;
    bool opened = false;
    bool switched = false;
    NSString* restore_label = nil;
    bool on_usage = false;
    // 把前台还给按菜单之前那家 App（AXPress 把 Gemini 顶成了前台，连正在打字的 Feishu
    // 都会被抢）。只有此刻前台仍是 Gemini 才还——用户自己切走了就别再抢回来。
    // [NSRunningApplication activateWithOptions:] 自 macOS 14 起在这台 26.x 上无效
    //（open_macos.mm 10-29 实测）；AX 设 AXFrontmost 对 Finder 这种目标实测会被静默忽略
    //（err=0 但前台不动）。改走 LaunchServices 的 openApplicationAtURL（在跑即带到前台，
    // 21:08 实测 Gemini→Finder 成功）。
    // 开窗后的失败早退（找不到窗/找不到行/切页没就绪）也得把前台还回去，不能只在大路尽头还。
    auto restore_front = [&]() {
        if (!opened) return;
        pid_t now_pid = ax_front_pid();
        if (now_pid <= 0) {
            NSRunningApplication* cur = NSWorkspace.sharedWorkspace.frontmostApplication;
            now_pid = cur ? cur.processIdentifier : 0;
        }
        if (!front || front.terminated) return;
        if (now_pid != pid) return;
        NSURL* url = front.bundleURL;
        if (!url) return;
        NSWorkspaceOpenConfiguration* cfg = [NSWorkspaceOpenConfiguration configuration];
        cfg.activates = YES;
        cfg.createsNewApplicationInstance = NO;
        cfg.addsToRecentItems = NO;
        cfg.promptsUserIfNeeded = NO;
        [[NSWorkspace sharedWorkspace] openApplicationAtURL:url configuration:cfg
                                           completionHandler:^(NSRunningApplication* a, NSError* e) {
                                               (void)a; (void)e;
                                           }];
        usleep(300000);
    };
    if (win) {
        NSString* title = ax_copy_string(win, kAXTitleAttribute);
        on_usage = title && [labels containsObject:title];
        if (!on_usage && (!due || gemini_front)) {
            if (due && gemini_front) result.busy = true;
            return result;
        }
        result.attempted = true;
    } else {
        if (!due) return result;
        if (gemini_front) {
            result.busy = true;
            return result;
        }
        // 一开窗 Gemini 就会被激活约 1.5 秒：正在打字的人敲的键会落进它的设置窗。
        // 等手停下来（≥2 秒没有输入事件）再开；busy 让下一轮扫描 15 秒后再看。
        if (CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState,
                                                   kCGAnyInputEventType) < 2.0) {
            result.busy = true;
            return result;
        }
        if (!ax_press_settings_menu(app)) return result;
        opened = true;
        result.refresh = true;
        ax_focus.on = true;
        g_gemini_ax_focus.fetch_add(1);
        for (int wait = 0; wait < 25 && !win; ++wait) {
            usleep(80000);
            win = ax_copy_settings_window(app);
        }
        if (!win) {
            result.attempted = true;
            restore_front();
            return result;
        }
        win_guard.ref = win;
        result.attempted = true;
        NSString* title = ax_copy_string(win, kAXTitleAttribute);
        on_usage = title && [labels containsObject:title];
    }
    if (!on_usage) {
        int nodes = 0;
        if (!opened) {
            AXUIElementRef selected = ax_copy_selected_row(win, 0, nodes);
            if (selected) {
                int label_nodes = 0;
                restore_label = ax_row_label(selected, 0, label_nodes);
                CFRelease(selected);
            }
        }
        AXUIElementRef item = ax_copy_labeled(win, labels, 0, nodes);
        AXUIElementRef row = ax_copy_row_ancestor(item);
        if (item) CFRelease(item);
        if (!row) {
            if (opened) ax_close_window(win);
            restore_front();
            return result;
        }
        AXUIElementSetAttributeValue(row, kAXSelectedAttribute, kCFBooleanTrue);
        CFRelease(row);
        switched = true;
        result.refresh = true;
        bool ready = false;
        for (int wait = 0; wait < 20 && !ready; ++wait) {
            usleep(60000);
            NSString* title = ax_copy_string(win, kAXTitleAttribute);
            ready = title && [labels containsObject:title];
        }
        if (!ready) {
            if (opened) ax_close_window(win);
            restore_front();
            return result;
        }
    } else if (due && !gemini_front) {
        // 已经停在用量页：切走再切回，让 App 自己「重进这一页」触发刷新。
        int nodes = 0;
        AXUIElementRef other = ax_copy_other_row(win, labels, 0, nodes);
        if (other) {
            AXUIElementSetAttributeValue(other, kAXSelectedAttribute, kCFBooleanTrue);
            CFRelease(other);
            result.attempted = true;
            usleep(200000);
            AXUIElementRef item = ax_copy_labeled(win, labels, 0, nodes);
            AXUIElementRef row = ax_copy_row_ancestor(item);
            if (item) CFRelease(item);
            if (row) {
                AXUIElementSetAttributeValue(row, kAXSelectedAttribute, kCFBooleanTrue);
                CFRelease(row);
                switched = true;
                result.refresh = true;
            }
        }
    }
    usleep(150000);
    std::string text;
    if (ax_usage_reading(win, opened || switched, wall_time(), text)) {
        result.ok = true;
        result.seen_at = wall_time();
        result.text = std::move(text);
    }
    if (opened) {
        ax_close_window(win);
        for (int wait = 0; wait < 15; ++wait) {
            usleep(60000);
            AXUIElementRef check = ax_copy_settings_window(app);
            if (!check) break;
            CFRelease(check);
        }
        restore_front();
    } else if (switched && restore_label.length) {
        int nodes = 0;
        AXUIElementRef item = ax_copy_labeled(win, @[restore_label], 0, nodes);
        AXUIElementRef row = ax_copy_row_ancestor(item);
        if (item) CFRelease(item);
        if (row) {
            AXUIElementSetAttributeValue(row, kAXSelectedAttribute, kCFBooleanTrue);
            CFRelease(row);
        }
    }
    return result;
}

}

namespace ap {

bool google_desktop_auto_refresh_active() { return g_gemini_ax_focus.load() > 0; }

GoogleDesktopPlatformResult google_desktop_platform(const std::string& home,
                                                   const std::string& cached_endpoint,
                                                   double quota_refresh_after,
                                                   double gemini_usage_refresh_after,
                                                   const std::vector<std::string>& trajectory_ids) {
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
        if (out.gemini_running && out.gemini_pid > 0) {
            GeminiUsageAx usage = read_gemini_usage(out.gemini_pid,
                                                    wall_time() >= gemini_usage_refresh_after);
            out.gemini_usage_attempted = usage.attempted;
            out.gemini_usage_ok = usage.ok;
            out.gemini_usage_busy = usage.busy;
            out.gemini_usage_refresh = usage.refresh;
            out.gemini_usage_seen_at = usage.seen_at;
            out.gemini_usage_text = std::move(usage.text);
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
        // 已用 tokens：上层挑好的几条 trajectory 逐条取 GetCascadeTrajectorySteps。
        // 请求体只含 cascadeId（字符集白名单，拒绝其它字符）；任何一条失败只丢那一条，
        // 不算进 antigravity_error，也不记录响应内容。
        std::vector<std::string> steps_ids;
        auto storable_id = [](const std::string& id) {
            if (id.empty() || id.size() > 128) return false;
            for (char c : id)
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
            return true;
        };
        for (const auto& id : trajectory_ids) {
            if (steps_ids.size() >= 8) break;
            if (!storable_id(id)) continue;
            if (std::find(steps_ids.begin(),steps_ids.end(),id) == steps_ids.end()) steps_ids.push_back(id);
        }
        const bool steps_endpoint_ok = process_context(hub.pid,checked_identity) &&
            checked_identity == process_identity && owns_listener(hub.pid,hub.http_port);
        if (steps_endpoint_ok && !steps_ids.empty()) {
            const auto steps_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3500);
            std::vector<std::pair<std::string,std::future<RequestResult>>> pending;
            pending.reserve(steps_ids.size());
            for (const auto& id : steps_ids) {
                pending.emplace_back(id, begin_request(hub,"GetCascadeTrajectorySteps",process_identity,
                                                       steps_deadline,
                                                       "{\"cascadeId\":\"" + id + "\"}",
                                                       ap::google_desktop_steps_max_bytes));
            }
            for (auto& item : pending) {
                if (!item.second.valid()) continue;
                try {
                    RequestResult result = item.second.get();
                    if (!result.ok || result.body.empty()) continue;
                    GoogleDesktopPlatformResult::TrajectorySteps steps;
                    steps.id = item.first; steps.body = std::move(result.body); steps.seen_at = result.seen_at;
                    out.trajectory_steps.push_back(std::move(steps));
                } catch (...) {}
            }
        }
        if (!process_context(hub.pid,checked_identity) || checked_identity != process_identity ||
            !owns_listener(hub.pid,hub.http_port)) {
            out.tasks_ok = false; out.quota_ok = false; out.summary_ok = false;
            out.tasks_json.clear(); out.quota_json.clear(); out.summary_json.clear();
            out.trajectory_steps.clear();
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
