// Dolphin-Relay - a very small web server for the control page.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// It listens on this machine only (127.0.0.1). For access from outside, a web server in front of
// it (Caddy) provides HTTPS and the password.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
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
};

struct WebResponse
{
  int status = 200;
  std::string type = "text/plain; charset=utf-8";
  std::string body;
};

// Everything happens inside Poll(), on the caller's thread, and never blocks.
class WebServer
{
public:
  using Handler = std::function<WebResponse(const WebRequest&)>;
  // Wide enough for a socket on every system; keeps the system headers out of this file.
  using Socket = std::uintptr_t;
  static constexpr Socket NO_SOCKET = ~Socket{0};

  WebServer() = default;
  WebServer(const WebServer&) = delete;
  WebServer& operator=(const WebServer&) = delete;
  ~WebServer();

  bool Listen(unsigned short port, Handler handler);
  void Poll();

private:
  struct Connection
  {
    Socket socket = NO_SOCKET;
    std::string in;
    std::string out;
    std::size_t sent = 0;
    std::chrono::steady_clock::time_point since;
  };

  bool Serve(Connection& connection);  // false when finished
  WebResponse Handle(const std::string& head, std::string body) const;

  Socket m_listener = NO_SOCKET;
  Handler m_handler;
  unsigned short m_port = 0;
  std::vector<Connection> m_connections;
};
}  // namespace Relay
