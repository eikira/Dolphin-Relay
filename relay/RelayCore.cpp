// SPDX-License-Identifier: GPL-2.0-or-later
#include "DolphinRelay/RelayCore.h"

#include <algorithm>
#include <cctype>

#include "Common/Config/Config.h"
#include "Common/NandPaths.h"
#include "Common/StringUtil.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/NetplaySettings.h"
#include "Core/HW/EXI/EXI.h"
#include "Core/HW/EXI/EXI_Device.h"
#include "Core/HW/WiiSave.h"
#include "Core/HW/WiiSaveStructs.h"
#include "Core/IOS/ES/Formats.h"
#include "Core/IOS/FS/FileSystem.h"
#include "Core/IOS/IOS.h"
#include "Core/IOS/Uids.h"
#include "Core/TitleDatabase.h"
#include "DiscIO/Enums.h"
#include "DiscIO/Volume.h"

namespace fs = std::filesystem;

namespace Relay
{
static std::string LowerExtension(const fs::path& path)
{
  std::string ext = path.extension().string();
  std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return std::tolower(c); });
  return ext;
}

// Dolphin only imports a Wii save for a game its virtual console already knows. Booting a game
// registers it, but the relay never boots anything, so do the same from the disc file here.
// Then import the save. Returns an empty string on success.
static std::string InstallWiiSave(const UICommon::GameFile& game, const fs::path& data_bin)
{
  const auto volume = DiscIO::CreateVolume(game.GetFilePath());
  if (!volume)
    return "The game file could not be opened.";
  const IOS::ES::TMDReader& tmd = volume->GetTMD(volume->GetGamePartition());
  if (!tmd.IsValid())
    return "The game file has no readable title information.";
  const u64 title_id = tmd.GetTitleId();

  {
    IOS::HLE::Kernel ios;
    const auto header =
        WiiSave::MakeDataBinStorage(&ios.GetIOSC(), PathToString(data_bin), "rb")->ReadHeader();
    if (!header)
      return "This file is not a readable Wii save. Export it again.";
    if (header->tid != title_id)
    {
      return "This save belongs to a different game or region, not to " + game.GetGameID() + ".";
    }

    namespace HLEFS = IOS::HLE::FS;
    const auto nand = ios.GetFS();
    const std::string tmd_path = Common::GetTMDFileName(title_id);
    constexpr HLEFS::Modes parent_modes{HLEFS::Mode::ReadWrite, HLEFS::Mode::ReadWrite,
                                        HLEFS::Mode::Read};
    nand->CreateFullPath(IOS::PID_KERNEL, IOS::PID_KERNEL, tmd_path, 0, parent_modes);
    {
      const auto file = nand->CreateAndOpenFile(IOS::PID_KERNEL, IOS::PID_KERNEL, tmd_path,
                                                parent_modes);
      if (!file || !file->Write(tmd.GetBytes().data(), tmd.GetBytes().size()))
        return "Could not register the game on the server.";
    }

    IOS::ES::UIDSys uid_sys{ios.GetFSCore()};
    const u32 uid = uid_sys.GetOrInsertUIDForTitle(title_id);
    const std::string data_dir = Common::GetTitleDataPath(title_id);
    constexpr HLEFS::Modes data_modes{HLEFS::Mode::ReadWrite, HLEFS::Mode::None,
                                      HLEFS::Mode::None};
    // May already exist; the SetMetadata result tells whether the folder is usable.
    nand->CreateDirectory(IOS::PID_KERNEL, IOS::PID_KERNEL, data_dir, 0, data_modes);
    if (nand->SetMetadata(IOS::PID_KERNEL, data_dir, uid, tmd.GetGroupId(), 0, data_modes) !=
        HLEFS::ResultCode::Success)
    {
      return "Could not register the game on the server.";
    }
  }

  const auto result = WiiSave::Import(PathToString(data_bin), [] { return true; });
  if (result == WiiSave::CopyResult::Success)
    return {};
  if (result == WiiSave::CopyResult::CorruptedSource)
    return "This save file is damaged. Export it again.";
  return "Importing the save failed (code " + std::to_string(static_cast<int>(result)) + ").";
}

Core::Core(fs::path data_dir, Logger logger)
    : m_data_dir(std::move(data_dir)), m_log(std::move(logger))
{
  fs::create_directories(SavesDir());
}

Core::~Core()
{
  CloseRoom();
}

bool Core::OpenRoom(const RoomOptions& options)
{
  CloseRoom();

  Config::SetBaseOrCurrent(Config::NETPLAY_NICKNAME, options.name);
  Config::SetBaseOrCurrent(Config::NETPLAY_NETWORK_MODE, std::string("fixeddelay"));
  Config::SetBaseOrCurrent(Config::NETPLAY_USE_INDEX, options.list_in_browser);
  Config::SetBaseOrCurrent(Config::NETPLAY_INDEX_NAME, options.session_name);
  Config::SetBaseOrCurrent(Config::NETPLAY_INDEX_REGION, options.region);
  Config::SetBaseOrCurrent(Config::NETPLAY_INDEX_PASSWORD, options.password);

  auto server = std::make_unique<NetPlay::NetPlayServer>(options.port, false, this,
                                                         NetPlay::NetTraversalConfig{});
  if (!server->is_connected)
  {
    m_log("Could not open port " + std::to_string(options.port) + ". Is it already in use?");
    return false;
  }
  m_server = std::move(server);
  m_server->AdjustPadBufferSize(m_buffer);

  if (const auto game = Game())
    m_server->ChangeGame(game->GetSyncIdentifier(), GameName());

  m_log("Room open on port " + std::to_string(options.port) + " (UDP)");
  return true;
}

void Core::CloseRoom()
{
  if (!m_server)
    return;
  m_server.reset();
  m_log("Room closed");
}

std::vector<std::shared_ptr<const UICommon::GameFile>> Core::ScanGames(const std::string& folder)
{
  static const std::vector<std::string> extensions = {
      ".iso", ".gcm", ".gcz", ".rvz", ".wia", ".wbfs", ".ciso", ".tgc", ".wad", ".dol", ".elf"};

  std::vector<std::shared_ptr<const UICommon::GameFile>> games;
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(
           StringToPath(folder), fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
  {
    if (!it->is_regular_file(ec) ||
        std::ranges::find(extensions, LowerExtension(it->path())) == extensions.end())
    {
      continue;
    }
    // Dolphin takes the file name from after the last "/", also on Windows.
    auto game = std::make_shared<const UICommon::GameFile>(
        PathToString(fs::path(it->path().generic_u8string())));
    if (game->IsValid())
      games.push_back(std::move(game));
  }
  std::ranges::sort(games, {}, [](const auto& g) { return g->GetFileName(); });
  return games;
}

void Core::SetGame(std::shared_ptr<const UICommon::GameFile> game)
{
  const bool had_game = Game() != nullptr;
  const ::Core::TitleDatabase titles;
  const std::string name = game->GetNetPlayName(titles);

  if (m_server)
    m_server->RequestStopGame();
  {
    std::lock_guard lock(m_game_mutex);
    m_game = game;
    m_game_name = name;
  }
  if (m_server)
  {
    m_server->ChangeGame(game->GetSyncIdentifier(), name);
    Say((had_game ? "Game changed to: " : "Game selected: ") + name);
  }
}

std::shared_ptr<const UICommon::GameFile> Core::Game() const
{
  std::lock_guard lock(m_game_mutex);
  return m_game;
}

std::string Core::GameName() const
{
  std::lock_guard lock(m_game_mutex);
  return m_game_name;
}

std::shared_ptr<const UICommon::GameFile>
Core::FindGameFile(const NetPlay::SyncIdentifier& sync_identifier,
                   NetPlay::SyncIdentifierComparison* found)
{
  const auto game = Game();
  const auto result = game ? game->CompareSyncIdentifier(sync_identifier) :
                             NetPlay::SyncIdentifierComparison::DifferentGame;
  if (found)
    *found = result;
  return result == NetPlay::SyncIdentifierComparison::SameGame ? game : nullptr;
}

std::string Core::Start()
{
  const auto game = Game();
  if (!m_server)
    return "The room is closed.";
  if (!game)
    return "Select a game first.";
  if (m_server->IsGameRunning() || m_server->IsStartPending())
    return "A game is already running.";

  const auto players = m_server->GetRelayPlayers();
  if (players.empty())
    return "Nobody has joined yet.";
  for (const auto& player : players)
  {
    if (player.game_status != NetPlay::SyncIdentifierComparison::SameGame)
      return player.name + " does not have this exact game.";
  }
  const auto pads = m_server->GetPadMapping();
  const auto wiimotes = m_server->GetWiimoteMapping();
  const auto used = [](NetPlay::PlayerId id) { return id != 0; };
  if (!std::ranges::any_of(pads, used) && !std::ranges::any_of(wiimotes, used))
    return "No controller is assigned to anyone.";

  if (const std::string error = PrepareSaves(*game); !error.empty())
    return error;

  if (!m_server->RequestStartGame())
    return "Dolphin's server refused to start. See the log.";

  m_log("Starting: " + GameName());
  return {};
}

void Core::Stop()
{
  if (!m_server || (!m_server->IsGameRunning() && !m_server->IsStartPending()))
    return;
  m_server->RequestStopGame();
  Say("Server stopped the game.");
}

void Core::Say(const std::string& message)
{
  if (!m_server || message.empty())
    return;
  m_server->SendChatMessage(message);
  m_log(Config::Get(Config::NETPLAY_NICKNAME) + ": " + message);
}

void Core::SetBuffer(u32 frames)
{
  m_buffer = frames;
  if (m_server)
    m_server->AdjustPadBufferSize(frames);
}

u32 Core::SuggestedBuffer()
{
  if (!m_server)
    return 0;
  const auto pads = m_server->GetPadMapping();
  const auto wiimotes = m_server->GetWiimoteMapping();
  std::vector<u32> pings;
  for (const auto& player : m_server->GetRelayPlayers())
  {
    if (std::ranges::find(pads, player.pid) != pads.end() ||
        std::ranges::find(wiimotes, player.pid) != wiimotes.end())
    {
      pings.push_back(player.ping);
    }
  }
  if (pings.size() < 2)
    return 0;
  std::ranges::sort(pings, std::greater{});
  return std::min(BufferForPings(pings[0], pings[1]), MAX_BUFFER);
}

void Core::OnDesync(u32 frame, const std::string& player)
{
  m_log("Desync detected at frame " + std::to_string(frame) +
        (player.empty() ? std::string{} : " (" + player + ")"));
}

void Core::OnIndexAdded(bool success, std::string error)
{
  m_log(success ? "Listed in the server browser" : "Server list failed: " + error);
}

fs::path Core::SaveDirFor(const UICommon::GameFile& game) const
{
  std::string id = game.GetGameID();
  for (char& c : id)
  {
    if (!std::isalnum(static_cast<unsigned char>(c)))
      c = '_';
  }
  return SavesDir() / (id.empty() ? "unknown" : id);
}

bool Core::HasSave(const UICommon::GameFile& game) const
{
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(SaveDirFor(game), ec))
  {
    const std::string ext = LowerExtension(entry.path());
    if (ext == ".gci" || ext == ".bin")
      return true;
  }
  return false;
}

std::string Core::ImportSave(const UICommon::GameFile& game, const fs::path& file)
{
  const std::string ext = LowerExtension(file);
  const bool gamecube = game.GetPlatform() == DiscIO::Platform::GameCubeDisc;
  if (gamecube && ext != ".gci")
    return "GameCube saves are .gci files.";
  if (!gamecube && ext != ".bin")
    return "Wii saves are data.bin files (Dolphin: Export Wii Save).";

  if (!gamecube)
  {
    // Check it now, so a wrong file is reported at import time and not at game start.
    if (const std::string error = InstallWiiSave(game, file); !error.empty())
      return error;
  }

  std::error_code ec;
  fs::create_directories(SaveDirFor(game), ec);
  const fs::path target = SaveDirFor(game) / (gamecube ? file.filename() : fs::path("data.bin"));
  if (fs::exists(target) && fs::equivalent(file, target, ec))
    return {};
  fs::copy_file(file, target, fs::copy_options::overwrite_existing, ec);
  return ec ? "Could not copy the file: " + ec.message() : std::string{};
}

void Core::RemoveSave(const UICommon::GameFile& game)
{
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(SaveDirFor(game), ec))
  {
    const std::string ext = LowerExtension(entry.path());
    if (ext == ".gci" || ext == ".bin")
      fs::remove(entry.path(), ec);
  }
}

// The server's save is what every player receives. Nothing is ever written back.
std::string Core::PrepareSaves(const UICommon::GameFile& game)
{
  using ExpansionInterface::EXIDeviceType;
  using ExpansionInterface::Slot;

  const bool gamecube = game.GetPlatform() == DiscIO::Platform::GameCubeDisc;
  const fs::path card = m_data_dir / "work" / "card";

  Config::SetBaseOrCurrent(Config::NETPLAY_SYNC_CODES, false);
  Config::SetBaseOrCurrent(Config::NETPLAY_STRICT_SETTINGS_SYNC, false);
  Config::SetBaseOrCurrent(Config::NETPLAY_SAVEDATA_WRITE, false);
  Config::SetBaseOrCurrent(Config::NETPLAY_SAVEDATA_SYNC_ALL_WII, false);
  Config::SetBaseOrCurrent(Config::MAIN_ENABLE_CHEATS, false);
  Config::SetBaseOrCurrent(Config::GetInfoForEXIDevice(Slot::A), EXIDeviceType::MemoryCardFolder);
  Config::SetBaseOrCurrent(Config::GetInfoForEXIDevice(Slot::B), EXIDeviceType::None);
  Config::SetBaseOrCurrent(Config::MAIN_GCI_FOLDER_A_PATH, PathToString(card));

  std::error_code ec;
  fs::remove_all(card, ec);

  bool sync = false;
  if (gamecube)
  {
    // GameCube games always sync (an empty card if there is no save), so everyone starts equal.
    const fs::path folder = StringToPath(
        Config::GetGCIFolderPath(Slot::A, Config::ToGameCubeRegion(game.GetRegion())));
    fs::create_directories(folder, ec);
    for (const auto& entry : fs::directory_iterator(SaveDirFor(game), ec))
    {
      if (LowerExtension(entry.path()) == ".gci")
      {
        std::error_code copy_error;
        fs::copy_file(entry.path(), folder / entry.path().filename(), copy_error);
        if (copy_error)
          return "Could not prepare the save: " + copy_error.message();
      }
    }
    sync = true;
  }
  else if (const fs::path data_bin = SaveDirFor(game) / "data.bin"; fs::exists(data_bin))
  {
    if (const std::string error = InstallWiiSave(game, data_bin); !error.empty())
      return error;
    sync = true;
  }
  Config::SetBaseOrCurrent(Config::NETPLAY_SAVEDATA_LOAD, sync);
  m_log(sync ? "Players receive the server's save data" :
               "No save on the server: players start with a blank save");
  return {};
}
}  // namespace Relay
