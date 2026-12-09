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
  std::string user;    // filled in by the login check
  bool admin = false;  // filled in by the login check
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
  // Returns 200 to let the request in, 401 or 429 to refuse it.
  using Login = std::function<int(WebRequest&)>;
  // Wide enough for a socket on every system; keeps the system headers out of this file.
  using Socket = std::uintptr_t;
  static constexpr Socket NO_SOCKET = ~Socket{0};

  WebServer() = default;
  WebServer(const WebServer&) = delete;
  WebServer& operator=(const WebServer&) = delete;
  ~WebServer();

  bool Listen(unsigned short port, Login login, Handler handler);
  void Poll();

private:
  struct Connection
  {
    Socket socket = NO_SOCKET;
    std::string in;
    std::string out;
    std::size_t sent = 0;
    std::chrono::steady_clock::time_point since;
    std::optional<WebRequest> request;  // set once the head has been accepted
  };

  bool Serve(Connection& connection);  // false when finished
  // Reads the head and checks it; returns 200 if the request may continue.
  int Admit(const std::string& head, WebRequest& request) const;

  Socket m_listener = NO_SOCKET;
  Login m_login;
  Handler m_handler;
  unsigned short m_port = 0;
  std::vector<Connection> m_connections;
};
}  // namespace Relay
