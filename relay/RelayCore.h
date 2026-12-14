// Dolphin-Relay - a netplay room without emulation, built on Dolphin's NetPlayServer.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// This part has no window and no operating system specific code.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "Core/Boot/Boot.h"
#include "Core/NetPlayClient.h"
#include "Core/NetPlayServer.h"
#include "UICommon/GameFile.h"

namespace Relay
{
constexpr u32 MAX_BUFFER = 60;

struct RoomOptions
{
  std::string name = "Server";
  u16 port = 2626;
  bool list_in_browser = false;
  std::string session_name;
  std::string region = "EU";
  std::string password;
};

// Buffer that covers the trip from one player through the server to another: the two pings
// halved and added, in steps of 8 ms (a game reading its controllers 120 times a second), rounded
// up, plus 2 for jitter.
constexpr u32 BufferForPings(u32 ping_a, u32 ping_b)
{
  return (ping_a + ping_b + 15) / 16 + 2;
}

class Core final : public NetPlay::NetPlayUI
{
public:
  using Logger = std::function<void(const std::string&)>;  // may be called from any thread

  Core(std::filesystem::path data_dir, Logger logger);
  ~Core() override;

  bool OpenRoom(const RoomOptions& options);
  void CloseRoom();
  bool IsOpen() const { return m_server != nullptr; }
  NetPlay::NetPlayServer* Server() { return m_server.get(); }

  std::vector<std::shared_ptr<const UICommon::GameFile>> ScanGames(const std::string& folder);
  void SetGame(std::shared_ptr<const UICommon::GameFile> game);
  std::shared_ptr<const UICommon::GameFile> Game() const;
  std::string GameName() const;

  // Returns an empty string on success, otherwise the reason.
  std::string Start();
  void Stop();
  void Say(const std::string& message);
  void SetBuffer(u32 frames);
  // Buffer for the players who hold a controller, from their pings. 0 if fewer than two do.
  u32 SuggestedBuffer();

  std::filesystem::path SavesDir() const { return m_data_dir / "saves"; }
  std::filesystem::path SaveDirFor(const UICommon::GameFile& game) const;
  bool HasSave(const UICommon::GameFile& game) const;
  std::string ImportSave(const UICommon::GameFile& game, const std::filesystem::path& file);
  void RemoveSave(const UICommon::GameFile& game);

  // NetPlayUI
  void BootGame(const std::string&, std::unique_ptr<BootSessionData>) override {}
  void StopGame() override {}
  bool IsHosting() const override { return true; }
  void Update() override {}
  void AppendChat(const std::string& msg) override { m_log(msg); }
  void OnMsgChangeGame(const NetPlay::SyncIdentifier&, const std::string&) override {}
  void OnMsgChangeGBARom(int, const NetPlay::GBAConfig&) override {}
  void OnMsgStartGame() override {}
  void OnMsgStopGame() override {}
  void OnMsgPowerButton() override {}
  void OnPlayerConnect(const std::string& player) override { m_log(player + " joined"); }
  void OnPlayerDisconnect(const std::string& player) override { m_log(player + " left"); }
  void OnPadBufferChanged(u32) override {}
  void OnHostInputAuthorityChanged(bool) override {}
  void OnDesync(u32 frame, const std::string& player) override;
  void OnConnectionLost() override {}
  void OnConnectionError(const std::string& message) override { m_log("Error: " + message); }
  void OnTraversalError(Common::TraversalClient::FailureReason) override {}
  void OnTraversalStateChanged(Common::TraversalClient::State) override {}
  void OnGameStartAborted() override { m_log("Game start was aborted"); }
  void OnGolferChanged(bool, const std::string&) override {}
  void OnTtlDetermined(u8) override {}
  bool IsRecording() override { return false; }
  std::shared_ptr<const UICommon::GameFile>
  FindGameFile(const NetPlay::SyncIdentifier& sync_identifier,
               NetPlay::SyncIdentifierComparison* found = nullptr) override;
  std::string FindGBARomPath(const std::array<u8, 20>&, std::string_view, int) override
  {
    return {};
  }
  void ShowGameDigestDialog(const std::string&) override {}
  void SetGameDigestProgress(int, int) override {}
  void SetGameDigestResult(int, const std::string&) override {}
  void AbortGameDigest() override {}
  void OnIndexAdded(bool success, std::string error) override;
  void OnIndexRefreshFailed(std::string error) override { m_log("Server list: " + error); }
  void ShowChunkedProgressDialog(const std::string& title, u64, std::span<const int>) override
  {
    m_log("Sending to players: " + title);
  }
  void HideChunkedProgressDialog() override {}
  void SetChunkedProgress(int, u64) override {}
  void SetHostWiiSyncData(std::vector<u64>, std::string) override {}

private:
  std::string PrepareSaves(const UICommon::GameFile& game);

  std::filesystem::path m_data_dir;
  Logger m_log;
  std::unique_ptr<NetPlay::NetPlayServer> m_server;
  mutable std::mutex m_game_mutex;
  std::shared_ptr<const UICommon::GameFile> m_game;
  std::string m_game_name;
  u32 m_buffer = 5;
};
}  // namespace Relay
