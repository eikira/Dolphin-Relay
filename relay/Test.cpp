// End-to-end test: the relay core against Dolphin's unmodified netplay client.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>

#include "Common/CommonPaths.h"
#include "Common/FileUtil.h"
#include "Common/NandPaths.h"
#include "Common/SFMLHelper.h"
#include "Core/HW/WiiSave.h"
#include "Core/IOS/FS/FileSystem.h"
#include "Core/IOS/IOS.h"
#include "Core/Boot/Boot.h"
#include "Core/NetPlayClient.h"
#include "DolphinRelay/RelayCore.h"
#include "InputCommon/GCPadStatus.h"
#include "DiscIO/Enums.h"
#include "UICommon/UICommon.h"

using namespace std::chrono_literals;

struct FakePlayer final : NetPlay::NetPlayUI
{
  std::shared_ptr<const UICommon::GameFile> game;
  std::unique_ptr<NetPlay::NetPlayClient> client;
  std::atomic<int> started = 0, stopped = 0, booted = 0;
  std::mutex mutex;
  std::string chat;

  void BootGame(const std::string&, std::unique_ptr<BootSessionData>) override { ++booted; }
  void StopGame() override {}
  bool IsHosting() const override { return false; }
  void Update() override {}
  void AppendChat(const std::string& msg) override
  {
    std::lock_guard l(mutex);
    chat += msg + "\n";
  }
  void OnMsgChangeGame(const NetPlay::SyncIdentifier&, const std::string&) override {}
  void OnMsgChangeGBARom(int, const NetPlay::GBAConfig&) override {}
  void OnMsgStartGame() override { ++started; }
  void OnMsgStopGame() override { ++stopped; }
  void OnMsgPowerButton() override {}
  void OnPlayerConnect(const std::string&) override {}
  void OnPlayerDisconnect(const std::string&) override {}
  void OnPadBufferChanged(u32) override {}
  void OnHostInputAuthorityChanged(bool) override {}
  void OnDesync(u32, const std::string&) override {}
  void OnConnectionLost() override {}
  void OnConnectionError(const std::string&) override {}
  void OnTraversalError(Common::TraversalClient::FailureReason) override {}
  void OnTraversalStateChanged(Common::TraversalClient::State) override {}
  void OnGameStartAborted() override {}
  void OnGolferChanged(bool, const std::string&) override {}
  void OnTtlDetermined(u8) override {}
  bool IsRecording() override { return false; }
  std::shared_ptr<const UICommon::GameFile>
  FindGameFile(const NetPlay::SyncIdentifier& id, NetPlay::SyncIdentifierComparison* found) override
  {
    const auto result = game->CompareSyncIdentifier(id);
    if (found)
      *found = result;
    return result == NetPlay::SyncIdentifierComparison::SameGame ? game : nullptr;
  }
  std::string FindGBARomPath(const std::array<u8, 20>&, std::string_view, int) override
  {
    return {};
  }
  void ShowGameDigestDialog(const std::string&) override {}
  void SetGameDigestProgress(int, int) override {}
  void SetGameDigestResult(int, const std::string&) override {}
  void AbortGameDigest() override {}
  void OnIndexAdded(bool, std::string) override {}
  void OnIndexRefreshFailed(std::string) override {}
  void ShowChunkedProgressDialog(const std::string&, u64, std::span<const int>) override {}
  void HideChunkedProgressDialog() override {}
  void SetChunkedProgress(int, u64) override {}
  void SetHostWiiSyncData(std::vector<u64>, std::string) override {}
};

static_assert(Relay::BufferForPings(100, 35) == 11);
static_assert(Relay::BufferForPings(0, 0) == 2);

static int s_failures = 0;
static void Check(bool ok, const char* what)
{
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  std::fflush(stdout);
  s_failures += !ok;
}
template <typename F>
static bool Wait(F condition)
{
  for (int i = 0; i < 400; ++i)
  {
    if (condition())
      return true;
    std::this_thread::sleep_for(25ms);
  }
  return false;
}

// Builds a made-up save for a made-up game in a scratch console and exports it as data.bin.
static bool MakeSave(u64 tid, const std::string& out)
{
  namespace HLEFS = IOS::HLE::FS;
  IOS::HLE::Kernel ios;
  const auto nand = ios.GetFS();
  const std::string dir = Common::GetTitleDataPath(tid);
  constexpr HLEFS::Modes modes{HLEFS::Mode::ReadWrite, HLEFS::Mode::ReadWrite, HLEFS::Mode::Read};
  nand->CreateFullPath(0, 0, dir + "/banner.bin", 0, modes);
  std::vector<u8> banner(0x72a0, 0);
  std::copy_n("WIBN", 4, banner.begin());
  const std::string data = "EVERYTHING-UNLOCKED";
  {  // the files must be closed (flushed) before exporting
  const auto b = nand->CreateAndOpenFile(0, 0, dir + "/banner.bin", modes);
  const auto s = nand->CreateAndOpenFile(0, 0, dir + "/rksys.dat", modes);
  if (!b || !b->Write(banner.data(), banner.size()) || !s ||
      !s->Write(reinterpret_cast<const u8*>(data.data()), data.size()))
  {
    return false;
  }
  }
  return WiiSave::Export(tid, out) == WiiSave::CopyResult::Success;
}

int main(int argc, char** argv)
{
  const std::filesystem::path dir = argv[1];
  const std::string game_path = argv[2];
  UICommon::SetUserDirectory((dir / "dolphin").string());
  UICommon::CreateDirectories();
  UICommon::Init();

  // demo [port] [seconds]: four clients join an already running relay and stay a while
  if (argc > 3 && std::string(argv[3]) == "demo")
  {
    std::vector<std::unique_ptr<FakePlayer>> demo;
    for (const char* name : {"Anna", "Ben", "Carl", "Dora"})
    {
      auto p = std::make_unique<FakePlayer>();
      p->game = std::make_shared<const UICommon::GameFile>(game_path);
      p->client = std::make_unique<NetPlay::NetPlayClient>(
          "127.0.0.1", static_cast<u16>(argc > 4 ? std::stoi(argv[4]) : 2626), p.get(), name,
          NetPlay::NetTraversalConfig{});
      demo.push_back(std::move(p));
    }
    std::this_thread::sleep_for(std::chrono::seconds(argc > 5 ? std::stoi(argv[5]) : 9));
    std::_Exit(0);
  }

  if (argc > 4 && std::string(argv[3]) == "makesave")
  {
    const bool ok = MakeSave(std::stoull(argv[4], nullptr, 16), (dir / "export").string());
    std::fflush(stdout);
    std::_Exit(ok ? 0 : 1);
  }

  if (argc > 4 && std::string(argv[3]) == "wiisave")  // argv[4] = data.bin, argv[5] = foreign one
  {
    Relay::Core relay(dir, [](const std::string& line) {
      std::printf("   relay: %s\n", line.c_str());
    });
    const auto game = std::make_shared<const UICommon::GameFile>(game_path);
    Check(game->IsValid() && game->GetPlatform() == DiscIO::Platform::WiiDisc, "test Wii disc");
    const std::string foreign = relay.ImportSave(*game, argv[5]);
    std::printf("   %s\n", foreign.c_str());
    Check(foreign.find("different game") != std::string::npos, "save of another game is refused");
    Check(!relay.HasSave(*game), "refused save is not stored");
    const std::string error = relay.ImportSave(*game, argv[4]);
    std::printf("   %s\n", error.c_str());
    Check(error.empty() && relay.HasSave(*game), "save imports on a server that never ran the game");

    relay.SetGame(game);
    Relay::RoomOptions options;
    options.port = 26262;
    Check(relay.OpenRoom(options), "room opens");
    FakePlayer p;
    p.game = game;
    p.client = std::make_unique<NetPlay::NetPlayClient>("127.0.0.1", 26262, &p, "Anna",
                                                        NetPlay::NetTraversalConfig{});
    Check(Wait([&] {
            const auto list = relay.Server()->GetRelayPlayers();
            return list.size() == 1 &&
                   list[0].game_status == NetPlay::SyncIdentifierComparison::SameGame;
          }),
          "player joined");
    for (int round = 1; round <= 2; ++round)
    {
      const std::string started = relay.Start();
      std::printf("   %s\n", started.c_str());
      Check(started.empty() && Wait([&] { return p.started >= round; }), "game starts with save");
      std::string received;
      File::ReadFileToString(File::GetUserPath(D_USER_IDX) + "WiiNetPlayTemp/title/00010000/525a5a50/"
                                                             "data/rksys.dat",
                             received);
      Check(received == "EVERYTHING-UNLOCKED", "player received the server's save, unchanged");
      relay.Stop();
      std::this_thread::sleep_for(300ms);
    }
    p.client.reset();
    relay.CloseRoom();
    std::printf("%d failure(s)\n", s_failures);
    std::fflush(stdout);
    std::_Exit(s_failures != 0);
  }

  Relay::Core relay(dir, [](const std::string& line) { std::printf("   relay: %s\n", line.c_str()); });
  const auto game = std::make_shared<const UICommon::GameFile>(game_path);
  Check(game->IsValid(), "test game is readable");
  relay.SetGame(game);
  Relay::RoomOptions options;
  options.port = 26261;
  Check(relay.OpenRoom(options), "room opens");
  auto* server = relay.Server();
  Check(server->GetRelayPlayers().empty(), "no real players in an empty room");

  std::vector<std::unique_ptr<FakePlayer>> players;
  const auto join = [&](const std::string& name) {
    auto p = std::make_unique<FakePlayer>();
    p->game = game;
    p->client = std::make_unique<NetPlay::NetPlayClient>("127.0.0.1", 26261, p.get(), name,
                                                         NetPlay::NetTraversalConfig{});
    players.push_back(std::move(p));
    return players.back()->client->IsConnected();
  };
  for (int i = 1; i <= 5; ++i)
    Check(join("Player" + std::to_string(i)), "client joins");

  Check(Wait([&] {
          const auto list = server->GetRelayPlayers();
          return list.size() == 5 && std::ranges::all_of(list, [](const auto& p) {
                   return p.game_status == NetPlay::SyncIdentifierComparison::SameGame;
                 });
        }),
        "five players, all report the same game");
  Check(Wait([&] {
          return std::ranges::any_of(players[0]->client->GetPlayers(), [](const auto* p) {
            return p->pid == 1 && p->revision.find("-dirty") == std::string::npos;
          });
        }),
        "the relay's version in the players list has no -dirty");

  const auto pads = server->GetPadMapping();
  Check(pads == NetPlay::PadMappingArray{2, 3, 4, 5}, "GameCube ports 1-4 go to the first four");
  Check(server->GetWiimoteMapping() == NetPlay::PadMappingArray{}, "no Wii Remotes assigned");
  const u32 suggested = relay.SuggestedBuffer();
  Check(suggested >= 2 && suggested <= 6, "buffer suggested for players on the same machine");

  server->SetRoomLocked(true);
  Check(!join("Late"), "locked room refuses a new player");
  players.pop_back();
  server->SetRoomLocked(false);

  Check(relay.Start().empty(), "game start accepted");
  Check(Wait([&] {
          return std::ranges::all_of(players, [](const auto& p) { return p->started > 0; });
        }),
        "every client receives the start signal (including save sync)");

  for (auto& p : players)
    p->client->StartGame(game->GetFilePath());
  Check(std::ranges::all_of(players, [](const auto& p) { return p->booted > 0; }),
        "every client would boot the game");
  std::this_thread::sleep_for(500ms);

  // Player1 (in-game port 1) presses buttons; the others must receive exactly that.
  sf::Packet input;
  GCPadStatus sent{};
  sent.button = 0x0100;
  sent.stickX = 200;
  sent.stickY = 55;
  sent.isConnected = true;
  input << NetPlay::MessageID::PadData << NetPlay::PadIndex{0} << sent.button << sent.analogA
        << sent.analogB << sent.stickX << sent.stickY << sent.substickX << sent.substickY
        << sent.triggerLeft << sent.triggerRight << sent.isConnected;
  players[0]->client->SendAsync(std::move(input));
  std::this_thread::sleep_for(500ms);
  for (int i = 1; i < 5; ++i)
  {
    GCPadStatus got{};
    std::atomic<bool> done = false;
    std::thread reader([&] {
      players[i]->client->GetNetPads(0, false, &got);
      done = true;
    });
    const bool arrived = Wait([&] { return done.load(); });
    if (!arrived)
    {
      Check(false, "input arrives at the other player");
      std::_Exit(1);
    }
    reader.join();
    Check(got.button == sent.button && got.stickX == 200 && got.stickY == 55,
          "input arrives unchanged at another player");
  }

  Check(!join("Latecomer"), "nobody can join while a game runs");
  players.pop_back();

  relay.Stop();
  Check(Wait([&] {
          return std::ranges::all_of(players, [](const auto& p) { return p->stopped > 0; });
        }),
        "Stop Game reaches everyone");
  Check(Wait([&] {
          std::lock_guard l(players[0]->mutex);
          return players[0]->chat.find("Server stopped the game.") != std::string::npos;
        }),
        "chat announcement arrives");
  for (auto& p : players)
    p->client->StopGame();
  Check(server->GetRelayPlayers().size() == 5, "players stay in the lobby");

  relay.SetGame(game);
  Check(Wait([&] {
          std::lock_guard l(players[1]->mutex);
          return players[1]->chat.find("Game changed to:") != std::string::npos;
        }),
        "Change Game is announced");

  server->KickPlayer(6);
  players.pop_back();
  Check(Wait([&] { return server->GetRelayPlayers().size() == 4; }), "player removed");

  // All test clients live in one process and share D_GCUSER_IDX. Leave one client connected for
  // the second start so multiple threads do not reset GC/NetPlay/Card A concurrently.
  while (players.size() > 1)
    players.pop_back();
  Check(Wait([&] { return server->GetRelayPlayers().size() == 1; }), "extra test clients left");
  File::DeleteDirRecursively(File::GetUserPath(D_GCUSER_IDX) + GC_MEMCARD_NETPLAY DIR_SEP "Card A");

  Check(relay.Start().empty(), "second game starts");
  Check(Wait([&] { return players[0]->started > 1; }), "second start reaches the client");
  relay.Stop();
  std::this_thread::sleep_for(300ms);

  for (auto& p : players)
    p->client.reset();
  players.clear();
  Check(Wait([&] { return server->GetRelayPlayers().empty(); }), "everyone left cleanly");
  relay.CloseRoom();

  std::printf("%d failure(s)\n", s_failures);
  std::fflush(stdout);
  std::_Exit(s_failures != 0);
}
