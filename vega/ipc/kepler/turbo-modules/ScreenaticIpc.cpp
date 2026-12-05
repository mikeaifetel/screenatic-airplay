// SPDX-License-Identifier: MIT
//
// Control link between the app (UI process, client) and the AirPlay core (service process,
// server); see ScreenaticIpc.ts and protocol/vega.md.
//
// One process-wide State (the module may be instantiated more than once).

#include "ScreenaticIpc.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

using namespace com::amazon::kepler::turbomodule;

namespace ScreenaticIpcTurboModule {

namespace {

constexpr uint8_t kRequest = 2;  // client -> server, answered with a frame of the same type
constexpr uint8_t kNotify = 4;   // server -> client line for the client's pollControl()
constexpr size_t kHeader = 4 + 1 + 8;
constexpr size_t kMaxFrame = 8 * 1024 * 1024;

uint64_t monoNs() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return uint64_t(ts.tv_sec) * 1000000000ull + ts.tv_nsec;
}

std::string jsonEsc(const std::string& s) {
  std::string o;
  for (char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char b[8];
          snprintf(b, sizeof b, "\\u%04x", c);
          o += b;
        } else {
          o += c;
        }
    }
  }
  return o;
}

std::string slurp(const std::string& path, size_t max) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return "";
  std::string s;
  s.resize(max);
  f.read(&s[0], max);
  s.resize(f.gcount());
  return s;
}

bool sendAll(int fd, const uint8_t* p, size_t n) {
  while (n > 0) {
    ssize_t w = ::send(fd, p, n, MSG_NOSIGNAL);
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) return false;
    p += w;
    n -= w;
  }
  return true;
}

bool recvAll(int fd, uint8_t* p, size_t n, const std::atomic<bool>& stop) {
  while (n > 0) {
    pollfd pfd{fd, POLLIN, 0};
    int r = poll(&pfd, 1, 200);
    if (stop) return false;
    if (r == 0) continue;
    if (r < 0 && errno == EINTR) continue;
    ssize_t got = ::recv(fd, p, n, 0);
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) return false;
    p += got;
    n -= got;
  }
  return true;
}

std::vector<uint8_t> frame(uint8_t type, const uint8_t* p, size_t n) {
  std::vector<uint8_t> f(kHeader + n);
  uint32_t len = static_cast<uint32_t>(n);
  uint64_t t = monoNs();
  memcpy(&f[0], &len, 4);  // armv7/aarch64/x86_64 are little-endian
  f[4] = type;
  memcpy(&f[5], &t, 8);
  if (n) memcpy(&f[kHeader], p, n);
  return f;
}

// "tcp" "host:port" or "unix" "/path" | "@abstract". Fills addr; returns length or 0.
socklen_t makeAddr(const std::string& kind, const std::string& a, sockaddr_storage& ss, std::string& err) {
  memset(&ss, 0, sizeof ss);
  if (kind == "tcp") {
    auto* in = reinterpret_cast<sockaddr_in*>(&ss);
    size_t c = a.rfind(':');
    if (c == std::string::npos) { err = "tcp addr must be host:port"; return 0; }
    in->sin_family = AF_INET;
    in->sin_port = htons(static_cast<uint16_t>(atoi(a.c_str() + c + 1)));
    if (inet_pton(AF_INET, a.substr(0, c).c_str(), &in->sin_addr) != 1) { err = "bad ip"; return 0; }
    return sizeof(sockaddr_in);
  }
  if (kind == "unix") {
    auto* un = reinterpret_cast<sockaddr_un*>(&ss);
    un->sun_family = AF_UNIX;
    if (a.empty() || a.size() >= sizeof(un->sun_path)) { err = "bad unix path"; return 0; }
    memcpy(un->sun_path, a.data(), a.size());
    if (a[0] == '@') un->sun_path[0] = '\0';  // abstract namespace
    return static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + a.size());
  }
  err = "kind must be tcp or unix";
  return 0;
}

struct State {
  std::mutex mu;
  std::condition_variable cv;
  std::atomic<bool> stop{false};
  std::deque<std::string> control;  // for pollControl()

  // server side
  std::string serverDesc;
  int clientFd = -1;  // the connected client
  uint64_t accepts = 0;

  // client side
  std::string clientDesc;
  int connFd = -1;
  std::thread readerThread;
  std::deque<std::string> replies;
};

State& S() {
  static State* s = new State();  // never destroyed: threads outlive module instances
  return *s;
}

void serverHandleControl(State& s, int fd, const std::string& line) {
  std::string reply;
  if (line.rfind("ping", 0) == 0) {
    reply = "pong" + line.substr(4);
  } else {
    {
      std::lock_guard<std::mutex> g(s.mu);
      s.control.push_back(line);
    }
    reply = "queued " + line;
  }
  auto f = frame(kRequest, reinterpret_cast<const uint8_t*>(reply.data()), reply.size());
  std::lock_guard<std::mutex> g(s.mu);  // serialized with notify()
  if (s.clientFd == fd) sendAll(fd, f.data(), f.size());
}

void serverReadLoop(int fd) {
  State& s = S();
  std::vector<uint8_t> hdr(kHeader);
  while (!s.stop) {
    if (!recvAll(fd, hdr.data(), kHeader, s.stop)) break;
    uint32_t len;
    memcpy(&len, &hdr[0], 4);
    if (len > kMaxFrame) break;
    std::vector<uint8_t> p(len);
    if (len && !recvAll(fd, p.data(), len, s.stop)) break;
    if (hdr[4] == kRequest) serverHandleControl(s, fd, std::string(p.begin(), p.end()));
  }
  {
    std::lock_guard<std::mutex> g(s.mu);
    if (s.clientFd == fd) s.clientFd = -1;
  }
  close(fd);
}

void acceptLoop(int lfd) {
  State& s = S();
  while (!s.stop) {
    pollfd pfd{lfd, POLLIN, 0};
    if (poll(&pfd, 1, 200) <= 0) continue;
    int c = accept(lfd, nullptr, nullptr);
    if (c < 0) continue;
    int one = 1;
    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);  // fails harmlessly on unix
    int old;
    {
      std::lock_guard<std::mutex> g(s.mu);
      old = s.clientFd;
      s.clientFd = c;
      s.accepts++;
    }
    if (old >= 0) shutdown(old, SHUT_RDWR);
    std::thread(serverReadLoop, c).detach();
  }
}

void clientReadLoop(int fd) {
  State& s = S();
  std::vector<uint8_t> hdr(kHeader);
  while (!s.stop) {
    if (!recvAll(fd, hdr.data(), kHeader, s.stop)) break;
    uint32_t len;
    memcpy(&len, &hdr[0], 4);
    if (len > kMaxFrame) break;
    std::vector<uint8_t> p(len);
    if (len && !recvAll(fd, p.data(), len, s.stop)) break;
    std::lock_guard<std::mutex> g(s.mu);
    if (hdr[4] == kNotify) {
      s.control.emplace_back(p.begin(), p.end());
    } else {
      s.replies.emplace_back(p.begin(), p.end());
      s.cv.notify_all();
    }
  }
  {
    std::lock_guard<std::mutex> g(s.mu);
    if (s.connFd == fd) s.connFd = -1;
    s.cv.notify_all();
  }
  close(fd);
}

}  // namespace

ScreenaticIpc::ScreenaticIpc() { S(); }
ScreenaticIpc::~ScreenaticIpc() noexcept {}

std::string ScreenaticIpc::serverStart(std::string kind, std::string addr) {
  State& s = S();
  {
    std::lock_guard<std::mutex> g(s.mu);
    if (s.serverDesc.find(kind + " " + addr) != std::string::npos) return "ok already " + kind + " " + addr;
  }
  sockaddr_storage ss;
  std::string err;
  socklen_t len = makeAddr(kind, addr, ss, err);
  if (!len) return "error " + err;
  int fd = socket(ss.ss_family, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return std::string("error socket: ") + strerror(errno);
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  if (kind == "unix" && addr[0] != '@') unlink(addr.c_str());
  if (bind(fd, reinterpret_cast<sockaddr*>(&ss), len) < 0 || listen(fd, 4) < 0) {
    std::string e = std::string("error bind/listen ") + kind + " " + addr + ": " + strerror(errno);
    close(fd);
    return e;
  }
  {
    std::lock_guard<std::mutex> g(s.mu);
    s.serverDesc += (s.serverDesc.empty() ? "" : "; ") + kind + " " + addr;
  }
  std::thread(acceptLoop, fd).detach();
  return "ok listening " + kind + " " + addr;
}

bool ScreenaticIpc::notify(std::string line) {
  State& s = S();
  auto f = frame(kNotify, reinterpret_cast<const uint8_t*>(line.data()), line.size());
  std::lock_guard<std::mutex> g(s.mu);  // serialized with request replies
  if (s.clientFd < 0) return false;
  return sendAll(s.clientFd, f.data(), f.size());
}

bool ScreenaticIpc::clientConnected() {
  std::lock_guard<std::mutex> g(S().mu);
  return S().clientFd >= 0;
}

std::string ScreenaticIpc::connect(std::string kind, std::string addr) {
  State& s = S();
  {
    std::lock_guard<std::mutex> g(s.mu);
    if (s.connFd >= 0 && s.clientDesc == kind + " " + addr) return "ok already " + s.clientDesc;
    if (s.connFd >= 0) {  // another address: drop the old link (its reader closes the fd)
      shutdown(s.connFd, SHUT_RDWR);
      s.connFd = -1;
    }
  }
  sockaddr_storage ss;
  std::string err;
  socklen_t len = makeAddr(kind, addr, ss, err);
  if (!len) return "error " + err;
  int fd = socket(ss.ss_family, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return std::string("error socket: ") + strerror(errno);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&ss), len) < 0) {
    std::string e = std::string("error connect ") + kind + " " + addr + ": " + strerror(errno);
    close(fd);
    return e;
  }
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  {
    std::lock_guard<std::mutex> g(s.mu);
    s.connFd = fd;
    s.clientDesc = kind + " " + addr;
  }
  if (s.readerThread.joinable()) s.readerThread.detach();
  s.readerThread = std::thread(clientReadLoop, fd);
  return "ok connected " + kind + " " + addr;
}

bool ScreenaticIpc::connected() {
  std::lock_guard<std::mutex> g(S().mu);
  return S().connFd >= 0;
}

std::string ScreenaticIpc::rpc(std::string line, double timeoutMs) {
  State& s = S();
  int fd;
  {
    std::lock_guard<std::mutex> g(s.mu);
    fd = s.connFd;
    s.replies.clear();
  }
  if (fd < 0) return "{\"error\":\"not connected\"}";
  auto f = frame(kRequest, reinterpret_cast<const uint8_t*>(line.data()), line.size());
  uint64_t t = monoNs();
  if (!sendAll(fd, f.data(), f.size())) return "{\"error\":\"send failed\"}";
  std::unique_lock<std::mutex> g(s.mu);
  bool got = s.cv.wait_for(g, std::chrono::milliseconds(static_cast<int>(timeoutMs)),
                           [&] { return !s.replies.empty() || s.connFd != fd; });
  if (!got || s.replies.empty()) return "{\"error\":\"timeout or disconnected\"}";
  std::string r = s.replies.front();
  s.replies.pop_front();
  std::ostringstream o;
  o << "{\"rttUs\":" << static_cast<long>((monoNs() - t) / 1000) << ",\"reply\":\"" << jsonEsc(r) << "\"}";
  return o.str();
}

std::string ScreenaticIpc::pollControl() {
  State& s = S();
  std::lock_guard<std::mutex> g(s.mu);
  std::string o = "[";
  bool first = true;
  for (auto& c : s.control) {
    o += (first ? "\"" : ",\"") + jsonEsc(c) + "\"";
    first = false;
  }
  s.control.clear();
  return o + "]";
}

std::string ScreenaticIpc::readFile(std::string path) { return slurp(path, 256 * 1024); }

}  // namespace ScreenaticIpcTurboModule
