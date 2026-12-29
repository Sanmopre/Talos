#include "video_server.h"

#include "video_frames.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <deque>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace talos {

namespace {

using Clock = std::chrono::steady_clock;
using Bytes = std::shared_ptr<const std::string>;

constexpr auto kLinger = std::chrono::seconds(3);  // a picture goes on for a page that is loaded again
constexpr int kLook = 20;                          // ms at most between two looks at what others have asked for
constexpr std::size_t kBehind = 8 << 20;           // bytes that somebody slow may lag before pictures are left out
constexpr std::size_t kKept = 16 << 20;            // bytes kept for those who come later
constexpr std::size_t kLongestRequest = 16 << 10;
constexpr int kPorts = 200;                        // tried one after the other
constexpr std::size_t kMostClients = 64;

#ifdef _WIN32
using Handle = SOCKET;
const Handle kNone = INVALID_SOCKET;
void closeHandle(Handle h) { closesocket(h); }
bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
int pollAll(std::vector<pollfd>& all, int ms) { return WSAPoll(all.data(), static_cast<ULONG>(all.size()), ms); }
void unblock(Handle h) { u_long on = 1; ioctlsocket(h, FIONBIO, &on); }
constexpr int kSendFlags = 0;
struct Network {
    Network() { WSADATA data; if (WSAStartup(MAKEWORD(2, 2), &data)) throw std::runtime_error("there is no network"); }
    ~Network() { WSACleanup(); }
};
#else
using Handle = int;
const Handle kNone = -1;
void closeHandle(Handle h) { ::close(h); }
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
int pollAll(std::vector<pollfd>& all, int ms) { return ::poll(all.data(), all.size(), ms); }
void unblock(Handle h)
{
    fcntl(h, F_SETFL, fcntl(h, F_GETFL, 0) | O_NONBLOCK);
    fcntl(h, F_SETFD, FD_CLOEXEC);
}
constexpr int kSendFlags = MSG_NOSIGNAL;
struct Network {};
#endif

class Socket {
public:
    Socket() = default;
    explicit Socket(Handle handle) : handle_(handle) {}
    Socket(Socket&& other) noexcept : handle_(std::exchange(other.handle_, kNone)) {}
    Socket& operator=(Socket&& other) noexcept { std::swap(handle_, other.handle_); return *this; }
    ~Socket() { if (handle_ != kNone) closeHandle(handle_); }

    Handle handle() const { return handle_; }
    explicit operator bool() const { return handle_ != kNone; }

    Socket accept() const
    {
        Socket other(::accept(handle_, nullptr, nullptr));
        if (!other) return other;
        unblock(other.handle_);
        const int on = 1;
        setsockopt(other.handle_, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on);
        return other;
    }

private:
    Handle handle_ = kNone;
};

// The first port from `port` up that is free, and the socket that listens there.
std::pair<Socket, std::uint16_t> listenFrom(const std::string& address, std::uint16_t port)
{
    sockaddr_in at{};
    at.sin_family = AF_INET;
    if (inet_pton(AF_INET, address.c_str(), &at.sin_addr) != 1) throw std::runtime_error("\"" + address + "\" is not an address such as 127.0.0.1");
    for (int next = port; next < std::min(port + kPorts, 65536); ++next) {
        Socket socket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        if (!socket) break;
        // On Windows SO_REUSEADDR would let two programs have the same port.
#ifdef _WIN32
        constexpr int kHow = SO_EXCLUSIVEADDRUSE;
#else
        constexpr int kHow = SO_REUSEADDR;
#endif
        const int on = 1;
        setsockopt(socket.handle(), SOL_SOCKET, kHow, reinterpret_cast<const char*>(&on), sizeof on);
        at.sin_port = htons(static_cast<std::uint16_t>(next));
        if (::bind(socket.handle(), reinterpret_cast<const sockaddr*>(&at), sizeof at) || ::listen(socket.handle(), 8)) continue;
        unblock(socket.handle());
        return {std::move(socket), static_cast<std::uint16_t>(next)};
    }
    throw std::runtime_error("no port is free from " + std::to_string(port) + " up");
}

bool startsWith(const std::string& text, const char* start) { return text.rfind(start, 0) == 0; }

std::string decoded(const std::string& text)
{
    std::string all;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto digit = [&](std::size_t k) { return k < text.size() && std::isxdigit(static_cast<unsigned char>(text[k])); };
        if (text[i] == '%' && digit(i + 1) && digit(i + 2)) {
            all += static_cast<char>(std::strtol(text.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else {
            all += text[i];
        }
    }
    return all;
}

struct Request {
    std::string method, path, query, host, origin;
};

Request requestFrom(const std::string& text)
{
    Request r;
    std::size_t at = text.find("\r\n");
    const std::string first = text.substr(0, at);
    const auto space = first.find(' '), end = first.find(' ', space + 1);
    if (space == std::string::npos || end == std::string::npos) return r;
    r.method = first.substr(0, space);
    r.path = first.substr(space + 1, end - space - 1);
    if (const auto mark = r.path.find('?'); mark != std::string::npos) {
        r.query = r.path.substr(mark + 1);
        r.path.resize(mark);
    }
    while (at != std::string::npos && at + 2 < text.size()) {
        const auto next = text.find("\r\n", at + 2);
        std::string line = text.substr(at + 2, next == std::string::npos ? next : next - at - 2);
        at = next;
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = line.substr(0, colon), value = line.substr(line.find_first_not_of(' ', colon + 1) == std::string::npos ? line.size() : line.find_first_not_of(' ', colon + 1));
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == "host") r.host = value;
        if (name == "origin") r.origin = value;
    }
    return r;
}

std::string withoutPort(const std::string& host)
{
    const auto colon = host.rfind(':');
    return colon == std::string::npos || host.back() == ']' ? host : host.substr(0, colon);
}

// Other web sites that are open in the same browser must not see the videos: only pages from this computer, on whatever port.
bool mayWatch(const Request& r)
{
    if (r.origin.empty()) return true; // not a page
    const auto slashes = r.origin.find("://");
    return slashes != std::string::npos && !r.host.empty() && withoutPort(r.origin.substr(slashes + 3)) == withoutPort(r.host);
}

// Something as it goes to those who watch: its length, its kind, and itself.
void pack(std::string& all, FrameKind kind, const std::string& what)
{
    const auto n = static_cast<std::uint32_t>(what.size() + 1);
    for (const int shift : {24, 16, 8, 0}) all += static_cast<char>(n >> shift & 0xff);
    all += static_cast<char>(kind);
    all += what;
}

Bytes packed(const std::string& note)
{
    std::string all;
    pack(all, FrameKind::note, note);
    return std::make_shared<const std::string>(std::move(all));
}

// What belongs to a picture stays with it, whoever misses one or comes later.
Bytes packed(const Frame& frame)
{
    std::string all;
    all.reserve(frame.picture.size() + frame.klv.size() + 10);
    if (!frame.klv.empty()) pack(all, FrameKind::klv, frame.klv);
    pack(all, frame.kind, frame.picture);
    return std::make_shared<const std::string>(std::move(all));
}

} // namespace

class VideoServer::Loop {
public:
    explicit Loop(const Settings& settings) : settings_(settings)
    {
        std::tie(pages_, port_) = listenFrom(settings.listenAddress, settings.pagePort);
        thread_ = std::thread([this] { while (!over_) turn(); });
    }

    ~Loop()
    {
        over_ = true;
        thread_.join();
    }

    std::uint16_t port() const { return port_; }

    std::vector<Wanted> wanted() const
    {
        const std::lock_guard lock(mutex_);
        return wanted_;
    }

    void tell(const std::string& source, const std::string& note)
    {
        const std::lock_guard lock(mutex_);
        notes_[source] = note;
    }

private:
    struct Client {
        Socket socket;
        std::string request;     // until it is complete
        std::string source;      // that it watches
        bool jpeg = false, dead = false, last = false; // last: gone once everything is sent
        bool waits = true;       // for a picture that needs no other one before it
        std::deque<Bytes> queue;
        std::size_t sent = 0, queued = 0;
    };
    struct Feed {
        Socket door, iris;
        std::string url, note;
        FrameReader reader;
        std::vector<Bytes> kept; // since the last picture that needs no other one before it
        std::size_t keptBytes = 0;
        bool jpeg = false;
        Clock::time_point seen;  // when somebody last watched
    };

    void turn()
    {
        std::vector<pollfd> all;
        const auto add = [&](const Socket& socket, short events) {
            all.push_back({socket.handle(), events, 0});
            return all.size() - 1;
        };
        add(pages_, POLLIN);
        std::vector<std::size_t> ofClients, ofDoors, ofIris;
        for (const Client& c : clients_) ofClients.push_back(add(c.socket, static_cast<short>(c.queue.empty() ? POLLIN : POLLIN | POLLOUT)));
        for (const auto& [_, feed] : feeds_) {
            ofDoors.push_back(add(feed.door, POLLIN));
            ofIris.push_back(feed.iris ? add(feed.iris, POLLIN) : 0);
        }
        if (pollAll(all, kLook) < 0) std::this_thread::sleep_for(std::chrono::milliseconds(kLook));

        std::size_t i = 0;
        for (auto& [name, feed] : feeds_) {
            if (ofIris[i] && all[ofIris[i]].revents) receive(name, feed);
            if (all[ofDoors[i]].revents) {
                // Whoever comes last counts, as Iris connects again when something was cut.
                if (Socket next = feed.door.accept()) {
                    feed.iris = std::move(next);
                    forget(feed);
                }
            }
            ++i;
        }
        for (std::size_t k = 0; k < ofClients.size(); ++k)
            if (all[ofClients[k]].revents & ~POLLOUT) listen(clients_[k]);
        if (all[0].revents)
            if (Socket next = pages_.accept(); next && clients_.size() < kMostClients) {
                clients_.emplace_back();
                clients_.back().socket = std::move(next);
            }
        passNotes();
        for (Client& c : clients_) send(c);
        clients_.erase(std::remove_if(clients_.begin(), clients_.end(), [](const Client& c) { return c.dead; }), clients_.end());
        tidy();
    }

    static void forget(Feed& feed)
    {
        feed.reader = {};
        feed.kept.clear();
        feed.keptBytes = 0;
    }

    void receive(const std::string& name, Feed& feed)
    {
        char buffer[64 << 10];
        std::vector<Frame> frames;
        bool gone = false;
        for (int n = 0; n < 16; ++n) { // not for ever, so that the others get their turn
            const auto size = ::recv(feed.iris.handle(), buffer, sizeof buffer, 0);
            if (size < 0 && wouldBlock()) break;
            if (size <= 0 || !feed.reader.read(buffer, static_cast<std::size_t>(size), frames)) {
                gone = true;
                break;
            }
        }
        for (const Frame& frame : frames) {
            const bool whole = frame.kind != FrameKind::h264;
            const Bytes bytes = packed(frame);
            if (whole) {
                feed.kept.clear();
                feed.keptBytes = 0;
            }
            if (feed.kept.empty() ? whole : feed.keptBytes < kKept) {
                feed.kept.push_back(bytes);
                feed.keptBytes += bytes->size();
            } else {
                feed.kept.clear(); // incomplete is worse than none
                feed.keptBytes = 0;
            }
            for (Client& c : clients_)
                if (c.source == name && (!c.jpeg || frame.kind == FrameKind::jpeg)) show(c, bytes, whole);
        }
        if (gone) {
            feed.iris = Socket();
            forget(feed);
        }
    }

    static void show(Client& c, const Bytes& bytes, bool whole)
    {
        if (c.queued > kBehind && !c.waits) {
            // What has begun has to end. The rest is old by now.
            while (c.queue.size() > (c.sent ? 1u : 0u)) {
                c.queued -= c.queue.back()->size();
                c.queue.pop_back();
            }
            c.waits = true;
        }
        if (c.waits && !whole) return;
        c.waits = false;
        put(c, bytes);
    }

    static void put(Client& c, const Bytes& bytes)
    {
        c.queue.push_back(bytes);
        c.queued += bytes->size();
    }

    void listen(Client& c)
    {
        char buffer[4096];
        const auto size = ::recv(c.socket.handle(), buffer, sizeof buffer, 0);
        if (size < 0 && wouldBlock()) return;
        if (size <= 0) {
            c.dead = true;
            return;
        }
        if (!c.source.empty() || c.last) return; // it has asked already
        c.request.append(buffer, static_cast<std::size_t>(size));
        if (c.request.find("\r\n\r\n") != std::string::npos) answer(c, requestFrom(c.request));
        else if (c.request.size() > kLongestRequest) c.dead = true;
    }

    void answer(Client& c, const Request& r)
    {
        const auto refuse = [&](const char* status) {
            put(c, std::make_shared<const std::string>(std::string("HTTP/1.1 ") + status + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
            c.last = true;
        };
        if (!mayWatch(r)) return refuse("403 Forbidden");
        if (r.method != "GET") return refuse("405 Method Not Allowed");
        const std::string source = decoded(r.path.empty() ? "" : r.path.substr(1));
        if (source.empty()) return refuse("404 Not Found");

        auto it = feeds_.find(source);
        if (it == feeds_.end()) {
            Feed feed;
            try {
                const bool sameComputer = settings_.irisAddress == "localhost" || startsWith(settings_.irisAddress, "127.");
                std::uint16_t port = 0;
                std::tie(feed.door, port) = listenFrom(sameComputer ? "127.0.0.1" : "0.0.0.0", settings_.firstIrisPort);
                feed.url = "tcp://" + settings_.irisAddress + ":" + std::to_string(port) + "?tcp_nodelay=1&for=talos";
            } catch (const std::runtime_error&) {
                return refuse("503 Service Unavailable");
            }
            it = feeds_.emplace(source, std::move(feed)).first;
        }
        c.source = source;
        c.jpeg = r.query == "codec=mjpeg";
        put(c, std::make_shared<const std::string>("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nCache-Control: no-store\r\n" +
                                                   (r.origin.empty() ? std::string() : "Access-Control-Allow-Origin: " + r.origin + "\r\nVary: Origin\r\n") + "Connection: close\r\n\r\n"));
        put(c, packed(it->second.note));
        if (c.jpeg && !it->second.jpeg) return; // Iris is still sending H.264
        for (const Bytes& bytes : it->second.kept) {
            put(c, bytes);
            c.waits = false;
        }
    }

    static void send(Client& c)
    {
        while (!c.dead && !c.queue.empty()) {
            const std::string& bytes = *c.queue.front();
            const auto size = ::send(c.socket.handle(), bytes.data() + c.sent, static_cast<int>(std::min<std::size_t>(bytes.size() - c.sent, 1 << 20)), kSendFlags);
            if (size < 0 && wouldBlock()) return;
            if (size <= 0) {
                c.dead = true;
                return;
            }
            c.sent += static_cast<std::size_t>(size);
            if (c.sent < bytes.size()) continue;
            c.queued -= bytes.size();
            c.queue.pop_front();
            c.sent = 0;
        }
        if (c.last) c.dead = true;
    }

    void passNotes()
    {
        std::map<std::string, std::string> notes;
        {
            const std::lock_guard lock(mutex_);
            notes.swap(notes_);
        }
        for (const auto& [name, note] : notes) {
            const auto it = feeds_.find(name);
            if (it == feeds_.end() || it->second.note == note) continue;
            it->second.note = note;
            for (Client& c : clients_)
                if (c.source == name) put(c, packed(note));
        }
    }

    void tidy()
    {
        const auto now = Clock::now();
        std::vector<Wanted> wanted;
        for (auto it = feeds_.begin(); it != feeds_.end();) {
            auto& [name, feed] = *it;
            bool watched = false, jpeg = false;
            for (const Client& c : clients_) {
                if (c.source != name) continue;
                watched = true;
                jpeg = jpeg || c.jpeg;
            }
            if (watched) {
                feed.seen = now;
                feed.jpeg = jpeg;
            } else if (now - feed.seen > kLinger) {
                it = feeds_.erase(it);
                continue;
            }
            wanted.push_back({name, feed.url, feed.jpeg});
            ++it;
        }
        const std::lock_guard lock(mutex_);
        wanted_ = std::move(wanted);
    }

    [[maybe_unused]] Network network_; // first, as the sockets need it
    const Settings settings_;
    Socket pages_;
    std::uint16_t port_ = 0;
    std::vector<Client> clients_;
    std::map<std::string, Feed> feeds_; // by the name of the picture
    mutable std::mutex mutex_; // for the two below
    std::vector<Wanted> wanted_;
    std::map<std::string, std::string> notes_;
    std::atomic<bool> over_{false};
    std::thread thread_;
};

VideoServer::VideoServer(const Settings& settings) : loop_(std::make_unique<Loop>(settings)) {}
VideoServer::~VideoServer() = default;
std::uint16_t VideoServer::port() const { return loop_->port(); }
std::vector<VideoServer::Wanted> VideoServer::wanted() const { return loop_->wanted(); }
void VideoServer::tell(const std::string& source, const std::string& note) { loop_->tell(source, note); }

} // namespace talos
