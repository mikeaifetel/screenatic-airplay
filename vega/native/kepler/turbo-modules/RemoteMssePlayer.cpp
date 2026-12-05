// The AirPlay core's player, in the service process: implements the MssePlayer interface
// (MssePlayer.h) by forwarding every call over the media socket (protocol/vega.md) to the app's UI
// process, where the real MSSE player draws into the app's video surface. AirPlayTest.cpp calls it
// exactly as it called the in-process player.

#include "MssePlayer.h"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <sstream>
#include <thread>

namespace ProbeNativeTurboModule {

namespace {

constexpr uint8_t kVideo = 0x10, kAudio = 0x11, kNewStream = 0x12, kAudioOnly = 0x13, kCommand = 0x14;
constexpr uint8_t kStatus = 0x20;
constexpr size_t kHeader = 4 + 1 + 8;
constexpr size_t kQueueCap = 24u << 20;  // bytes waiting for a slow app
constexpr size_t kCacheCap = 0;  // replay cache off: the core is only visible while the app is connected (see service.ts)
const char kAddr[] = "@screenatic-media";

uint64_t monoNs() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return uint64_t(ts.tv_sec) * 1000000000ull + ts.tv_nsec;
}

std::vector<uint8_t> frame(uint8_t type, const void* pre, size_t preLen, const uint8_t* p, size_t n) {
  std::vector<uint8_t> f(kHeader + preLen + n);
  uint32_t len = static_cast<uint32_t>(preLen + n);
  uint64_t t = monoNs();
  memcpy(&f[0], &len, 4);
  f[4] = type;
  memcpy(&f[5], &t, 8);
  if (preLen) memcpy(&f[kHeader], pre, preLen);
  if (n) memcpy(&f[kHeader + preLen], p, n);
  return f;
}

// IDR slice (NAL type 5) anywhere in an Annex-B access unit.
bool isKeyframe(const uint8_t* p, size_t n) {
  for (size_t i = 0; i + 3 < n; i++) {
    if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 && (p[i + 3] & 0x1f) == 5) return true;
  }
  return false;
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

std::string jsonEsc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (static_cast<unsigned char>(c) < 0x20) continue;
    o += c;
  }
  return o;
}

}  // namespace

// One per process (AirPlayTest owns one MssePlayer; a second would share the socket).
struct MssePlayer::Impl {
  std::mutex mu;
  std::condition_variable cv;
  int listenFd = -1;
  int client = -1;
  std::string listenError;
  std::deque<std::vector<uint8_t>> queue;
  size_t queued = 0;
  bool waitKey = false;  // queue overflowed: skip video until the next keyframe
  std::deque<std::vector<uint8_t>> cache;  // VIDEO frames since the last keyframe
  size_t cacheBytes = 0;
  bool audioOnly = false;
  bool active = false;
  uint64_t videoFrames = 0, audioFrames = 0, commands = 0, connects = 0, dropped = 0, sentBytes = 0;
  std::string appStatus = "null";

  void start() {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    memcpy(a.sun_path, kAddr, sizeof kAddr - 1);
    a.sun_path[0] = '\0';
    socklen_t len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + sizeof kAddr - 1);
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&a), len) < 0 || listen(fd, 2) < 0) {
      listenError = std::string("listen ") + kAddr + ": " + strerror(errno);
      if (fd >= 0) close(fd);
      return;
    }
    listenFd = fd;
    std::thread([this] { acceptLoop(); }).detach();
    std::thread([this] { sendLoop(); }).detach();
  }

  void acceptLoop() {
    while (true) {
      int c = accept(listenFd, nullptr, nullptr);
      if (c < 0) continue;
      std::lock_guard<std::mutex> g(mu);
      if (client >= 0) shutdown(client, SHUT_RDWR);
      client = c;
      connects++;
      // A fresh app player: new stream, current mode, then the frames since the last keyframe.
      queue.clear();
      queued = 0;
      waitKey = false;
      enqueueLocked(frame(kNewStream, nullptr, 0, nullptr, 0));
      uint8_t on = audioOnly ? 1 : 0;
      enqueueLocked(frame(kAudioOnly, &on, 1, nullptr, 0));
      for (auto& f : cache) enqueueLocked(std::vector<uint8_t>(f));
      std::thread([this, c] { readLoop(c); }).detach();
      cv.notify_all();
    }
  }

  // App -> core: STATUS frames.
  void readLoop(int c) {
    uint8_t hdr[kHeader];
    while (true) {
      size_t got = 0;
      while (got < kHeader) {
        ssize_t r = recv(c, hdr + got, kHeader - got, 0);
        if (r <= 0) goto done;
        got += r;
      }
      uint32_t len;
      memcpy(&len, hdr, 4);
      if (len > (1u << 20)) goto done;
      std::string body(len, '\0');
      got = 0;
      while (got < len) {
        ssize_t r = recv(c, &body[got], len - got, 0);
        if (r <= 0) goto done;
        got += r;
      }
      if (hdr[4] == kStatus) {
        std::lock_guard<std::mutex> g(mu);
        appStatus = body.empty() ? "null" : body;
      }
    }
  done:
    std::lock_guard<std::mutex> g(mu);
    if (client == c) {
      client = -1;
      queue.clear();
      queued = 0;
    }
    close(c);
  }

  void sendLoop() {
    while (true) {
      std::vector<uint8_t> f;
      int fd;
      {
        std::unique_lock<std::mutex> g(mu);
        cv.wait(g, [&] { return client >= 0 && !queue.empty(); });
        f = std::move(queue.front());
        queue.pop_front();
        queued -= f.size();
        fd = client;
      }
      if (sendAll(fd, f.data(), f.size())) {
        std::lock_guard<std::mutex> g(mu);
        sentBytes += f.size();
      }
    }
  }

  void enqueueLocked(std::vector<uint8_t>&& f) {
    if (client < 0) return;
    queued += f.size();
    queue.push_back(std::move(f));
    cv.notify_all();
  }

  void video(const uint8_t* p, size_t n, int64_t ptsUs, bool fromCache) {
    bool key = isKeyframe(p, n);
    auto f = frame(kVideo, &ptsUs, 8, p, n);
    std::lock_guard<std::mutex> g(mu);
    videoFrames++;
    active = true;
    if (!fromCache) {
      if (key) {
        cache.clear();
        cacheBytes = 0;
      }
      if (cacheBytes + f.size() <= kCacheCap) {
        cacheBytes += f.size();
        cache.push_back(f);
      }
    }
    if (client < 0) return;
    if (waitKey && !key) {
      dropped++;
      return;
    }
    waitKey = false;
    if (queued + f.size() > kQueueCap) {
      // The app is not keeping up: drop everything queued and resume at the next keyframe.
      dropped += queue.size();
      queue.clear();
      queued = 0;
      waitKey = !key;
      if (waitKey) return;
    }
    enqueueLocked(std::move(f));
  }

  void control(uint8_t type, const void* p, size_t n) {
    std::lock_guard<std::mutex> g(mu);
    enqueueLocked(frame(type, p, n, nullptr, 0));
  }
};

MssePlayer::MssePlayer() : impl_(std::make_shared<Impl>()) { impl_->start(); }
MssePlayer::~MssePlayer() = default;

std::string MssePlayer::attach(const std::string&) {
  return "remote: the player runs in the UI process (media socket @screenatic-media)";
}

void MssePlayer::push(const uint8_t* data, size_t size, int64_t ptsUs) { impl_->video(data, size, ptsUs, false); }

void MssePlayer::pushFrame(const uint8_t* data, size_t size, bool fromCache) {
  impl_->video(data, size, 0, fromCache);
}

void MssePlayer::pushAudio(const uint8_t* frame, size_t size, uint32_t samples) {
  {
    std::lock_guard<std::mutex> g(impl_->mu);
    impl_->audioFrames++;
  }
  std::vector<uint8_t> payload(4 + size);
  memcpy(payload.data(), &samples, 4);
  memcpy(payload.data() + 4, frame, size);
  impl_->control(kAudio, payload.data(), payload.size());
}

void MssePlayer::newStream() {
  {
    std::lock_guard<std::mutex> g(impl_->mu);
    impl_->cache.clear();
    impl_->cacheBytes = 0;
  }
  impl_->control(kNewStream, nullptr, 0);
}

void MssePlayer::setAudioOnly(bool on) {
  {
    std::lock_guard<std::mutex> g(impl_->mu);
    impl_->audioOnly = on;
  }
  uint8_t b = on ? 1 : 0;
  impl_->control(kAudioOnly, &b, 1);
}

bool MssePlayer::active() const {
  std::lock_guard<std::mutex> g(impl_->mu);
  return impl_->active;
}

std::string MssePlayer::command(const std::string& query) {
  {
    std::lock_guard<std::mutex> g(impl_->mu);
    impl_->commands++;
  }
  impl_->control(kCommand, query.data(), query.size());
  return "forwarded to the UI player: " + query;
}

std::string MssePlayer::statusJson() const {
  std::lock_guard<std::mutex> g(impl_->mu);
  std::ostringstream o;
  o << "{\"remote\":true,\"listen\":\"" << (impl_->listenFd >= 0 ? std::string(kAddr + 1) : jsonEsc(impl_->listenError))
    << "\",\"appConnected\":" << (impl_->client >= 0 ? "true" : "false") << ",\"connects\":" << impl_->connects
    << ",\"videoFrames\":" << impl_->videoFrames << ",\"audioFrames\":" << impl_->audioFrames
    << ",\"commands\":" << impl_->commands << ",\"queuedBytes\":" << impl_->queued
    << ",\"cacheFrames\":" << impl_->cache.size() << ",\"cacheBytes\":" << impl_->cacheBytes
    << ",\"dropped\":" << impl_->dropped << ",\"sentBytes\":" << impl_->sentBytes << ",\"app\":" << impl_->appStatus
    << "}";
  return o.str();
}

}  // namespace ProbeNativeTurboModule
