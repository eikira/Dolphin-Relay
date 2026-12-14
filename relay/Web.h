// Dolphin-Relay - a very small web server for the control page.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// It listens on this machine only (127.0.0.1). For access from outside, a web server in front of
// it (Caddy) provides HTTPS. The login is checked by the program itself.
#pragma once

#include <chrono>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Relay
{
struct WebRequest
{
  std::string method;
  std::string path;
  std::map<std::string, std::string> query;    // values are URL-decoded
  std::map<std::string, std::string> headers;  // names are lower case
  std::string body;
  std::string body_file;  // set when the body was streamed to a file on disk
  std::string address;    // who is connecting, as told by the web server in front; may be empty
  std::string user;       // filled in by the login check
  bool admin = false;     // filled in by the login check
};

struct WebResponse
{
  int status = 200;
  std::string type = "text/plain; charset=utf-8";
  std::string body;
  std::string file_path;      // if set, stream this file instead of body
  std::string download_name;  // optional filename for Content-Disposition
  std::uint64_t file_size = 0;
};

// Everything happens inside Poll(), on the caller's thread, and never blocks.
class WebServer
{
public:
  using Handler = std::function<WebResponse(const WebRequest&)>;
  // Returns 200 to let the request in, 401 or 429 to refuse it.
  using Login = std::function<int(WebRequest&)>;
  // Optional: return a file path to stream the request body directly to disk,
  // or empty to buffer in memory (capped at 20 MB).
  using UploadTarget = std::function<std::string(const WebRequest&)>;
  // Wide enough for a socket on every system; keeps the system headers out of this file.
  using Socket = std::uintptr_t;
  static constexpr Socket NO_SOCKET = ~Socket{0};

  static constexpr int MIN_DOWNLOAD_MBPS = 1;
  static constexpr int MAX_DOWNLOAD_MBPS = 10;

  WebServer() = default;
  WebServer(const WebServer&) = delete;
  WebServer& operator=(const WebServer&) = delete;
  ~WebServer();

  bool Listen(unsigned short port, Login login, Handler handler, UploadTarget upload_target = {});
  void Poll();
  void SetDownloadLimitMBps(int mbps);
  int DownloadLimitMBps() const { return m_download_limit_mbps; }

private:
  struct Connection
  {
    Socket socket = NO_SOCKET;
    std::string in;
    std::string out;
    std::size_t sent = 0;
    std::chrono::steady_clock::time_point since;
    std::optional<WebRequest> request;  // set once the head has been accepted
    std::uint64_t content_length = 0;
    std::uint64_t body_received = 0;
    std::ofstream upload_stream;
    std::ifstream download_stream;
    std::uint64_t download_remaining = 0;
    std::string download_buffer;
    std::size_t download_offset = 0;
  };

  struct RateBucket
  {
    double tokens = 0.0;
    std::chrono::steady_clock::time_point last;
  };

  bool Serve(Connection& connection);  // false when finished
  // Reads the head and checks it; returns 200 if the request may continue.
  int Admit(const std::string& head, WebRequest& request) const;
  std::size_t TakeBandwidth(const std::string& ip, std::size_t wanted);
  void CleanupConnection(Connection& connection);

  Socket m_listener = NO_SOCKET;
  Login m_login;
  Handler m_handler;
  UploadTarget m_upload_target;
  unsigned short m_port = 0;
  int m_download_limit_mbps = MAX_DOWNLOAD_MBPS;
  std::vector<Connection> m_connections;
  std::map<std::string, RateBucket> m_rate_buckets;
};
}  // namespace Relay
