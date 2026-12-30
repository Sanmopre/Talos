#include "ais_feed.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace talos {

namespace {

constexpr int kLook = 200;                 // ms at most until it notices that it has to end
constexpr std::size_t kLongestLine = 1024; // bytes
constexpr std::size_t kMostLines = 20000;  // that wait for the simulation

#ifdef _WIN32
using Handle = SOCKET;
const Handle kNone = INVALID_SOCKET;
void closeHandle(Handle h) { closesocket(h); }
bool wouldBlock() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
int pollOne(pollfd& one, int ms) { return WSAPoll(&one, 1, ms); }
void unblock(Handle h) { u_long on = 1; ioctlsocket(h, FIONBIO, &on); }
struct Network {
    Network() { WSADATA data; if (WSAStartup(MAKEWORD(2, 2), &data)) throw std::runtime_error("there is no network"); }
    ~Network() { WSACleanup(); }
};
#else
using Handle = int;
const Handle kNone = -1;
void closeHandle(Handle h) { ::close(h); }
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS; }
int pollOne(pollfd& one, int ms) { return ::poll(&one, 1, ms); }
void unblock(Handle h)
{
    fcntl(h, F_SETFL, fcntl(h, F_GETFL, 0) | O_NONBLOCK);
    fcntl(h, F_SETFD, FD_CLOEXEC);
}
struct Network {};
#endif

struct Socket {
    Handle handle = kNone;
    explicit Socket(Handle h) : handle(h) { if (handle != kNone) unblock(handle); }
    ~Socket() { if (handle != kNone) closeHandle(handle); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
};

} // namespace

class AisListener::Impl {
public:
    explicit Impl(const AisFeed& feed) : feed_(feed)
    {
        if (feed_.kind == AisFeedKind::none) throw std::runtime_error("there is no AIS receiver in the settings: aisFeed of surfaceManager");
        if (feed_.port < 1 || feed_.port > 65535 || (feed_.kind == AisFeedKind::tcp && feed_.host.empty())) throw std::runtime_error("aisFeed needs a host and a port from 1 to 65535");
        thread_ = std::thread([this] { run(); });
    }
    ~Impl()
    {
        end_ = true;
        thread_.join();
    }

    std::vector<std::string> takeLines()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return std::exchange(lines_, {});
    }
    bool connected() const { return connected_; }
    std::string problem() const
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return problem_;
    }

private:
    void run()
    {
        while (!end_) {
            const std::string why = feed_.kind == AisFeedKind::udp ? receive() : talk();
            connected_ = false;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                problem_ = why;
            }
            for (int waited = 0; waited < 5000 && !end_; waited += kLook) std::this_thread::sleep_for(std::chrono::milliseconds(kLook));
        }
    }

    void online()
    {
        connected_ = true;
        const std::lock_guard<std::mutex> lock(mutex_);
        problem_.clear();
    }

    // Both answer why it is over.
    std::string talk()
    {
        addrinfo wish {}, *found = nullptr;
        wish.ai_family = AF_UNSPEC;
        wish.ai_socktype = SOCK_STREAM;
        if (::getaddrinfo(feed_.host.c_str(), std::to_string(feed_.port).c_str(), &wish, &found) || !found) return "there is no computer " + feed_.host;
        const std::unique_ptr<addrinfo, void (*)(addrinfo*)> all(found, [](addrinfo* a) { ::freeaddrinfo(a); });
        for (const addrinfo* a = found; a && !end_; a = a->ai_next) {
            const Socket socket(::socket(a->ai_family, a->ai_socktype, a->ai_protocol));
            if (socket.handle == kNone) continue;
            if (::connect(socket.handle, a->ai_addr, static_cast<socklen_t>(a->ai_addrlen)) && !wouldBlock()) continue;
            bool there = false;
            for (int waited = 0; waited < 10000 && !end_ && !there; waited += kLook) {
                pollfd one {socket.handle, POLLOUT, 0};
                if (pollOne(one, kLook) > 0) {
                    if (one.revents & (POLLERR | POLLHUP)) break;
                    there = true;
                }
            }
            if (!there) continue;
            online();
            std::string rest;
            auto heard = std::chrono::steady_clock::now();
            while (!end_) {
                pollfd one {socket.handle, POLLIN, 0};
                const int ready = pollOne(one, kLook);
                if (ready <= 0) {
                    if (std::chrono::steady_clock::now() - heard > std::chrono::seconds(120)) return "the AIS receiver has been silent for two minutes";
                    continue;
                }
                char buffer[16384];
                const auto size = ::recv(socket.handle, buffer, sizeof buffer, 0);
                if (size < 0 && wouldBlock()) continue;
                if (size <= 0) return "the AIS receiver has closed the connection";
                heard = std::chrono::steady_clock::now();
                rest.append(buffer, static_cast<std::size_t>(size));
                take(rest, false);
            }
        }
        return "the AIS receiver at " + feed_.host + ":" + std::to_string(feed_.port) + " does not answer";
    }

    std::string receive()
    {
        const Socket socket(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        sockaddr_in at {};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_ANY);
        at.sin_port = htons(static_cast<std::uint16_t>(feed_.port));
        if (socket.handle == kNone || ::bind(socket.handle, reinterpret_cast<const sockaddr*>(&at), sizeof at)) return "another program uses the port " + std::to_string(feed_.port);
        online();
        while (!end_) {
            pollfd one {socket.handle, POLLIN, 0};
            if (pollOne(one, kLook) <= 0) continue;
            char buffer[65536];
            const auto size = ::recv(socket.handle, buffer, sizeof buffer, 0);
            if (size <= 0) continue;
            std::string text(buffer, static_cast<std::size_t>(size));
            take(text, true);
        }
        return {};
    }

    // Moves the whole lines out of the text. all: the last one counts even without its end.
    void take(std::string& text, bool all)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        std::size_t from = 0;
        for (std::size_t end; (end = text.find('\n', from)) != std::string::npos; from = end + 1)
            if (lines_.size() < kMostLines && end - from <= kLongestLine) lines_.push_back(text.substr(from, end - from));
        text.erase(0, from);
        if (all && !text.empty() && text.size() <= kLongestLine && lines_.size() < kMostLines) lines_.push_back(text);
        if (all || text.size() > kLongestLine) text.clear();
    }

    [[maybe_unused]] Network network_; // first, as the sockets need it
    AisFeed feed_;
    std::atomic<bool> end_ {false}, connected_ {false};
    mutable std::mutex mutex_;
    std::vector<std::string> lines_;
    std::string problem_;
    std::thread thread_; // last, as it uses all of them
};

AisListener::AisListener(const AisFeed& feed) : impl_(std::make_unique<Impl>(feed)) {}
AisListener::~AisListener() = default;
std::vector<std::string> AisListener::takeLines() { return impl_->takeLines(); }
bool AisListener::connected() const { return impl_->connected(); }
std::string AisListener::problem() const { return impl_->problem(); }

} // namespace talos
