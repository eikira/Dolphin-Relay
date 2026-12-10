// SPDX-License-Identifier: GPL-2.0-or-later
#include "DolphinRelay/Web.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

#include <enet/enet.h>

namespace Relay
{
constexpr std::size_t MAX_HEAD = 16 * 1024;
constexpr std::size_t MAX_BODY = 20 * 1024 * 1024;  // in-memory requests (e.g. save files)
constexpr std::uint64_t MAX_UPLOAD_BODY = 10ULL * 1024 * 1024 * 1024;  // 10 GiB streamed uploads
constexpr std::size_t MAX_CONNECTIONS = 32;
constexpr auto TIMEOUT = std::chrono::seconds{30};
constexpr double BYTES_PER_MIB = 1024.0 * 1024.0;
constexpr double MAX_DOWNLOAD_BURST = 1024.0 * 1024.0;  // 1 MiB burst

static std::string Lower(std::string text)
{
  std::ranges::transform(text, text.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

static std::string Trim(const std::string& text)
{
  const auto from = text.find_first_not_of(" \t\r");
  if (from == std::string::npos)
    return {};
  return text.substr(from, text.find_last_not_of(" \t\r") - from + 1);
}

static std::string UrlDecode(const std::string& text)
{
  const auto hex = [](char c) {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  };
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i)
  {
    if (text[i] == '%' && i + 2 < text.size() && hex(text[i + 1]) >= 0 && hex(text[i + 2]) >= 0)
    {
      out += static_cast<char>(hex(text[i + 1]) * 16 + hex(text[i + 2]));
      i += 2;
    }
    else
    {
      out += text[i];
    }
  }
  return out;
}

// -1 if there is no usable number.
static long long ContentLength(const std::string& head)
{
  const std::string lower = Lower(head);
  const auto at = lower.find("\r\ncontent-length:");
  if (at == std::string::npos)
    return 0;
  const auto end = lower.find("\r\n", at + 2);
  const std::string value = Trim(lower.substr(at + 17, end - at - 17));
  if (value.empty() || value.size() > 12 || value.find_first_not_of("0123456789") != std::string::npos)
    return -1;
  return std::stoll(value);
}

static std::string SafeDispositionName(const std::string& name)
{
  std::string out;
  for (unsigned char c : name)
  {
    if (c >= 32 && c < 127 && c != '"' && c != '\\')
      out += static_cast<char>(c);
  }
  return out.empty() ? "download" : out;
}

static std::string RenderHeaders(const WebResponse& response, std::uint64_t length)
{
  const char* reason = response.status == 200 ? "OK" :
                       response.status == 401 ? "Unauthorized" :
                       response.status == 429 ? "Too Many Requests" :
                       response.status == 403 ? "Forbidden" :
                       response.status == 404 ? "Not Found" :
                       response.status == 413 ? "Too Large" :
                       response.status == 500 ? "Internal Server Error" :
                                                "Bad Request";
  std::ostringstream out;
  out << "HTTP/1.1 " << response.status << ' ' << reason << "\r\n"
      << "Content-Type: " << response.type << "\r\n";
  if (!response.download_name.empty())
  {
    out << "Content-Disposition: attachment; filename=\""
        << SafeDispositionName(response.download_name) << "\"\r\n";
  }
  if (response.status == 401)
    out << "WWW-Authenticate: Basic realm=\"Dolphin-Relay\", charset=\"UTF-8\"\r\n";
  out
      << "Content-Length: " << length << "\r\n"
      << "Connection: close\r\n"
      << "Cache-Control: no-store\r\n"
      << "X-Content-Type-Options: nosniff\r\n"
      << "X-Frame-Options: DENY\r\n"
      << "Referrer-Policy: no-referrer\r\n"
      << "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; "
         "style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'\r\n"
      << "\r\n";
  return out.str();
}

static std::string Render(const WebResponse& response)
{
  return RenderHeaders(response, response.body.size()) + response.body;
}

static ENetSocket Native(WebServer::Socket socket)
{
  return static_cast<ENetSocket>(socket);
}

static void Close(WebServer::Socket socket)
{
  if (socket != WebServer::NO_SOCKET)
    enet_socket_destroy(Native(socket));
}

// True if data (or a new connection, or the end of one) is waiting.
static bool Readable(WebServer::Socket socket)
{
  enet_uint32 condition = ENET_SOCKET_WAIT_RECEIVE;
  return enet_socket_wait(Native(socket), &condition, 0) == 0 &&
         (condition & ENET_SOCKET_WAIT_RECEIVE) != 0;
}

WebServer::~WebServer()
{
  for (Connection& c : m_connections)
    CleanupConnection(c);
  Close(m_listener);
}

void WebServer::CleanupConnection(Connection& c)
{
  if (c.upload_stream.is_open())
  {
    c.upload_stream.close();
    if (c.request && !c.request->body_file.empty())
    {
      std::error_code ec;
      std::filesystem::remove(c.request->body_file, ec);
    }
  }
  if (c.download_stream.is_open())
    c.download_stream.close();
  Close(c.socket);
  c.socket = NO_SOCKET;
}

bool WebServer::Listen(unsigned short port, Login login, Handler handler, UploadTarget upload_target)
{
  m_login = std::move(login);
  m_handler = std::move(handler);
  m_upload_target = std::move(upload_target);
  m_port = port;

  ENetAddress address{};
  address.port = port;
  if (enet_initialize() != 0 || enet_address_set_host_ip(&address, "127.0.0.1") != 0)
    return false;
  const ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_STREAM);
  if (socket == ENET_SOCKET_NULL)
    return false;
#ifndef _WIN32
  // Without this the port stays blocked for a minute after a restart.
  enet_socket_set_option(socket, ENET_SOCKOPT_REUSEADDR, 1);
#endif
  if (enet_socket_bind(socket, &address) != 0 || enet_socket_listen(socket, 16) != 0 ||
      enet_socket_set_option(socket, ENET_SOCKOPT_NONBLOCK, 1) != 0)
  {
    enet_socket_destroy(socket);
    return false;
  }
  m_listener = static_cast<Socket>(socket);
  return true;
}

void WebServer::Poll()
{
  while (m_connections.size() < MAX_CONNECTIONS && Readable(m_listener))
  {
    ENetAddress peer{};
    const ENetSocket socket = enet_socket_accept(Native(m_listener), &peer);
    if (socket == ENET_SOCKET_NULL)
      break;
    enet_socket_set_option(socket, ENET_SOCKOPT_NONBLOCK, 1);
    char ip_buf[64]{};
    enet_address_get_host_ip(&peer, ip_buf, sizeof(ip_buf));
    Connection conn;
    conn.socket = static_cast<Socket>(socket);
    conn.peer_ip = ip_buf;
    conn.since = std::chrono::steady_clock::now();
    m_connections.push_back(std::move(conn));
  }
  std::erase_if(m_connections, [this](Connection& c) {
    if (Serve(c))
      return false;
    CleanupConnection(c);
    return true;
  });

  // Prune stale per-IP rate buckets so the map never grows unboundedly.
  const auto now = std::chrono::steady_clock::now();
  std::erase_if(m_rate_buckets, [now](const auto& item) {
    return now - item.second.last > std::chrono::minutes{5};
  });
}

void WebServer::SetDownloadLimitMBps(int mbps)
{
  m_download_limit_mbps = std::clamp(mbps, MIN_DOWNLOAD_MBPS, MAX_DOWNLOAD_MBPS);
}

std::size_t WebServer::TakeBandwidth(const std::string& ip, std::size_t wanted)
{
  const int mbps = std::clamp(m_download_limit_mbps, MIN_DOWNLOAD_MBPS, MAX_DOWNLOAD_MBPS);
  const double rate_limit = static_cast<double>(mbps) * BYTES_PER_MIB;
  const double burst = std::min(MAX_DOWNLOAD_BURST, rate_limit);
  const auto now = std::chrono::steady_clock::now();
  const std::string& key = ip.empty() ? std::string("127.0.0.1") : ip;
  auto [it, inserted] = m_rate_buckets.try_emplace(key, RateBucket{burst, now});
  if (!inserted)
  {
    const double elapsed = std::chrono::duration<double>(now - it->second.last).count();
    it->second.tokens = std::min(burst, it->second.tokens + elapsed * rate_limit);
    it->second.last = now;
  }
  const std::size_t allowed =
      static_cast<std::size_t>(std::min<double>(it->second.tokens, static_cast<double>(wanted)));
  it->second.tokens -= static_cast<double>(allowed);
  return allowed;
}

bool WebServer::Serve(Connection& c)
{
  const auto now = std::chrono::steady_clock::now();
  if (now - c.since > TIMEOUT)
    return false;

  auto prepare_response = [&](WebResponse response) {
    if (!response.file_path.empty())
    {
      c.download_stream.open(response.file_path, std::ios::binary);
      if (!c.download_stream.is_open())
      {
        c.out = Render({404, "text/plain", "file not found"});
        return;
      }
      c.download_remaining = response.file_size;
      c.out = RenderHeaders(response, response.file_size);
    }
    else
    {
      c.out = Render(response);
    }
  };

  if (c.out.empty())
  {
    char buffer[64 * 1024];
    // A limited number of reads per turn, so one upload cannot stall the window.
    for (int i = 0; i < 64 && Readable(c.socket); ++i)
    {
      ENetBuffer piece{};
      piece.data = buffer;
      piece.dataLength = sizeof(buffer);
      const int received = enet_socket_receive(Native(c.socket), nullptr, &piece, 1);
      if (received <= 0)  // readable but nothing there: the other side has closed
        return false;
      c.since = now;

      if (c.upload_stream.is_open())
      {
        const std::uint64_t need =
            c.content_length > c.body_received ? c.content_length - c.body_received : 0;
        const std::size_t take =
            static_cast<std::size_t>(std::min<std::uint64_t>(need, static_cast<std::uint64_t>(received)));
        if (take > 0)
        {
          c.upload_stream.write(buffer, static_cast<std::streamsize>(take));
          if (c.upload_stream.fail())
          {
            prepare_response({500, "text/plain", "could not store file"});
            break;
          }
          c.body_received += take;
        }
        if (c.body_received >= c.content_length)
          break;
      }
      else
      {
        c.in.append(buffer, static_cast<std::size_t>(received));
        if (c.in.size() > MAX_HEAD + MAX_BODY)
          return false;
      }
    }

    if (c.out.empty() && c.upload_stream.is_open())
    {
      if (c.body_received < c.content_length)
        return true;  // wait for more upload bytes
      c.upload_stream.close();
      if (c.upload_stream.fail())
        prepare_response({500, "text/plain", "could not store file"});
      else
        prepare_response(m_handler(*c.request));
    }
    else if (c.out.empty())
    {
      const auto end = c.in.find("\r\n\r\n");
      if (end == std::string::npos)
        return c.in.size() <= MAX_HEAD;
      if (end > MAX_HEAD)
        return false;
      const std::string head = c.in.substr(0, end + 2);
      const long long length = ContentLength(head);
      if (length < 0)
      {
        c.out = Render({400, "text/plain", "bad length"});
      }
      else if (static_cast<std::uint64_t>(length) > MAX_UPLOAD_BODY ||
               (static_cast<std::uint64_t>(length) > MAX_BODY &&
                head.rfind("POST /api/file", 0) != 0))
      {
        c.out = Render({413, "text/plain", "too large"});
      }
      else
      {
        // Refuse strangers before accepting anything they want to send.
        if (!c.request)
        {
          WebRequest request;
          if (const int status = Admit(head, request); status != 200)
          {
            const char* why = status == 401 ? "Log in. (After an update run setup-web.sh once.)" :
                              status == 429 ? "Too many wrong passwords. Try again in 10 minutes." :
                                              "forbidden";
            c.out = Render({status, "text/plain", why});
          }
          else
          {
            c.request = std::move(request);
            c.content_length = static_cast<std::uint64_t>(length);
            std::string forwarded = c.request->headers["x-forwarded-for"];
            if (const auto comma = forwarded.rfind(','); comma != std::string::npos)
              forwarded = forwarded.substr(comma + 1);
            forwarded = Trim(forwarded);
            c.client_ip = forwarded.empty() ? c.peer_ip : forwarded;

            std::string target;
            if (c.content_length > 0 && m_upload_target)
              target = m_upload_target(*c.request, c.content_length);

            if (!target.empty())
            {
              if (c.content_length > MAX_UPLOAD_BODY)
              {
                c.out = Render({413, "text/plain", "too large"});
              }
              else
              {
                c.upload_stream.open(target, std::ios::binary | std::ios::trunc);
                if (!c.upload_stream.is_open())
                {
                  c.out = Render({500, "text/plain", "could not store file"});
                }
                else
                {
                  c.request->body_file = target;
                  const std::size_t already = c.in.size() - end - 4;
                  const std::size_t take = static_cast<std::size_t>(
                      std::min<std::uint64_t>(c.content_length, already));
                  if (take > 0)
                  {
                    c.upload_stream.write(c.in.data() + end + 4, static_cast<std::streamsize>(take));
                    if (c.upload_stream.fail())
                      c.out = Render({500, "text/plain", "could not store file"});
                    else
                      c.body_received = take;
                  }
                  c.in.clear();
                  if (c.out.empty())
                  {
                    if (c.body_received < c.content_length)
                      return true;
                    c.upload_stream.close();
                    prepare_response(m_handler(*c.request));
                  }
                }
              }
            }
            else if (c.content_length > MAX_BODY)
            {
              c.out = Render({413, "text/plain", "too large"});
            }
          }
        }
        if (c.out.empty() && c.request && !c.upload_stream.is_open())
        {
          if (c.in.size() - end - 4 < static_cast<std::size_t>(length))
            return true;  // wait for the rest
          c.request->body = c.in.substr(end + 4, static_cast<std::size_t>(length));
          prepare_response(m_handler(*c.request));
        }
      }
      c.in.clear();
    }
  }

  while (c.sent < c.out.size())
  {
    ENetBuffer piece{};
    piece.data = c.out.data() + c.sent;
    piece.dataLength = static_cast<decltype(piece.dataLength)>(c.out.size() - c.sent);
    const int sent = enet_socket_send(Native(c.socket), nullptr, &piece, 1);
    if (sent < 0)
      return false;
    if (sent == 0)  // the other side is not ready for more yet
      return true;
    c.sent += static_cast<std::size_t>(sent);
    c.since = now;
  }

  while (c.download_stream.is_open() && c.download_remaining > 0)
  {
    if (c.download_offset >= c.download_buffer.size())
    {
      const std::size_t to_read = static_cast<std::size_t>(
          std::min<std::uint64_t>(c.download_remaining, 64 * 1024));
      c.download_buffer.resize(to_read);
      c.download_stream.read(c.download_buffer.data(), static_cast<std::streamsize>(to_read));
      const std::streamsize got = c.download_stream.gcount();
      if (got <= 0)
        return false;
      c.download_buffer.resize(static_cast<std::size_t>(got));
      c.download_offset = 0;
    }

    const std::size_t avail = c.download_buffer.size() - c.download_offset;
    const std::size_t allowed = TakeBandwidth(c.client_ip, avail);
    if (allowed == 0)
      return true;

    ENetBuffer piece{};
    piece.data = c.download_buffer.data() + c.download_offset;
    piece.dataLength = static_cast<decltype(piece.dataLength)>(allowed);
    const int sent = enet_socket_send(Native(c.socket), nullptr, &piece, 1);
    if (sent < 0)
      return false;
    if (sent == 0)
      return true;
    c.download_offset += static_cast<std::size_t>(sent);
    c.download_remaining -= static_cast<std::uint64_t>(sent);
    c.since = now;
  }

  return false;
}

int WebServer::Admit(const std::string& head, WebRequest& request) const
{
  std::istringstream lines(head);
  std::string line;
  std::getline(lines, line);
  std::istringstream first(line);
  std::string target;
  first >> request.method >> target;
  while (std::getline(lines, line))
  {
    const auto colon = line.find(':');
    if (colon != std::string::npos)
      request.headers[Lower(line.substr(0, colon))] = Trim(line.substr(colon + 1));
  }

  // Only answer requests addressed to this machine by name. This stops a web site opened in a
  // browser on this machine from reaching the relay under its own domain name.
  const std::string& host = request.headers["host"];
  const std::string port = ":" + std::to_string(m_port);
  if (host != "127.0.0.1" + port && host != "localhost" + port)
    return 403;

  const auto question = target.find('?');
  request.path = target.substr(0, question);
  if (question != std::string::npos)
  {
    std::istringstream pairs(target.substr(question + 1));
    std::string pair;
    while (std::getline(pairs, pair, '&'))
    {
      const auto equals = pair.find('=');
      if (equals != std::string::npos)
        request.query[pair.substr(0, equals)] = UrlDecode(pair.substr(equals + 1));
    }
  }

  // Changing anything needs a header that other web sites cannot send without permission.
  if (request.method == "POST" && request.headers["x-dolphin-relay"] != "1")
    return 403;

  return m_login(request);
}
}  // namespace Relay
