// Dolphin-Relay - the window.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <deque>
#include <iostream>
#include <filesystem>
#include <memory>
#include <string_view>
#include <thread>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLockFile>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "Common/HttpRequest.h"
#include "Common/MsgHandler.h"
#include "Common/StringUtil.h"
#include "Common/Version.h"
#include "DiscIO/Enums.h"
#include "DolphinRelay/RelayCore.h"
#include "DolphinRelay/Users.h"
#include "DolphinRelay/Web.h"
#include "DolphinRelay/WebPage.h"
#include "UICommon/NetPlayIndex.h"
#include "UICommon/UICommon.h"

namespace fs = std::filesystem;

// Exit code that asks the start script to launch the relay again.
constexpr int EXIT_RESTART = 42;

static QString Q(const std::string& s)
{
  return QString::fromStdString(s);
}

static QString DolphinVersion()
{
  QString version = Q(Common::GetScmDescStr());
  version.remove(QStringLiteral("-dirty"));
  return version;
}

// A table where clicking the empty area unselects.
class UnselectableTable final : public QTableWidget
{
public:
  using QTableWidget::QTableWidget;

protected:
  void mousePressEvent(QMouseEvent* event) override
  {
    if (!indexAt(event->position().toPoint()).isValid())
    {
      clearSelection();
      setCurrentIndex(QModelIndex());
      return;
    }
    QTableWidget::mousePressEvent(event);
  }
};

static QString DefaultDataDir()
{
#ifdef _WIN32
  return QDir::homePath() + QStringLiteral("/Dolphin-Relay");
#else
  return QDir::homePath() + QStringLiteral("/relay");
#endif
}

static QString UsersFile(const QString& data_dir)
{
  return data_dir + QStringLiteral("/web-users.json");
}

class Window final : public QWidget
{
public:
  Window(const QString& data_dir, bool headless)
      : m_data_dir(data_dir), m_headless(headless), m_users(UsersFile(data_dir)),
        m_settings(data_dir + QStringLiteral("/relay.ini"), QSettings::IniFormat)
  {
    BuildUi();
    OpenLogFile();
    m_core = std::make_unique<Relay::Core>(
        StringToPath(data_dir.toStdString()), [self = QPointer<Window>(this)](const std::string& line) {
          if (!self)
            return;
          QMetaObject::invokeMethod(self, [self, line] {
            if (self)
              self->Log(Q(line));
          });
        });
    s_instance = this;
    Common::RegisterMsgAlertHandler(&Window::Alert);

    LoadSettings();
    Log(QStringLiteral("Dolphin-Relay started. Players need Dolphin %1.").arg(DolphinVersion()));
    ScanGames();

    connect(&m_timer, &QTimer::timeout, this, [this] { Refresh(); });
    m_timer.start(500);

    if (m_autoopen->isChecked())
      ToggleRoom();
    Refresh();
  }

  // The control page. Listens on this machine only.
  bool StartWeb(u16 port)
  {
    if (!m_web.Listen(port, [this](Relay::WebRequest& r) { return Login(r); },
                      [this](const Relay::WebRequest& r) { return HandleWeb(r); },
                      [this](const Relay::WebRequest& r, std::uint64_t length) {
                        return PrepareUpload(r, length);
                      }))
    {
      Log(QStringLiteral("Web control: port %1 is not available.").arg(port));
      return false;
    }
    connect(&m_web_timer, &QTimer::timeout, this, [this] { m_web.Poll(); });
    m_web_timer.start(30);
    Log(QStringLiteral("Web control on http://127.0.0.1:%1").arg(port));
    return true;
  }

  ~Window() override
  {
    m_web_timer.stop();
    m_timer.stop();
    s_instance = nullptr;
    m_core.reset();
  }

protected:
  void closeEvent(QCloseEvent* event) override
  {
    if (!m_restarting && PlayerCount() > 0 &&
        !Confirm(QStringLiteral("Close the relay? Everyone will be disconnected.")))
    {
      event->ignore();
      return;
    }
    SaveSettings();
    event->accept();
  }

private:
  static bool Alert(const char* caption, const char* text, bool, Common::MsgType)
  {
    if (Window* window = s_instance)
    {
      const QString line = QStringLiteral("%1: %2").arg(QString::fromUtf8(caption),
                                                        QString::fromUtf8(text));
      QMetaObject::invokeMethod(window, [window, line] { window->Log(line); });
    }
    return true;
  }

  QPushButton* Button(const QString& text, QLayout* layout, std::function<void()> action)
  {
    auto* button = new QPushButton(text);
    connect(button, &QPushButton::clicked, this, [action] { action(); });
    layout->addWidget(button);
    return button;
  }

  static QTableWidget* Table(const QStringList& headers)
  {
    auto* table = new UnselectableTable(0, headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    return table;
  }

  void BuildUi()
  {
    setWindowTitle(QStringLiteral("Dolphin-Relay  ·  for Dolphin %1").arg(DolphinVersion()));
    auto* root = new QVBoxLayout(this);

    // Room
    auto* room = new QGroupBox(QStringLiteral("Room"));
    auto* room_layout = new QVBoxLayout(room);
    auto* row1 = new QHBoxLayout;
    row1->addWidget(new QLabel(QStringLiteral("Name")));
    m_name = new QLineEdit(QStringLiteral("Server"));
    m_name->setMaxLength(30);
    m_name->setFixedWidth(130);
    row1->addWidget(m_name);
    row1->addWidget(new QLabel(QStringLiteral("Port")));
    m_port = new QSpinBox;
    m_port->setRange(1024, 65535);
    m_port->setValue(2626);
    row1->addWidget(m_port);
    m_copy_ip = Button(QStringLiteral("Copy IP"), row1, [this] { CopyIp(); });
    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("status"));
    row1->addWidget(m_status, 1, Qt::AlignCenter);
    m_open = Button(QStringLiteral("Open Room"), row1, [this] { ToggleRoom(); });
    Button(QStringLiteral("Restart Relay"), row1, [this] { Restart(); });
    room_layout->addLayout(row1);

    auto* row2 = new QHBoxLayout;
    m_listed = new QCheckBox(QStringLiteral("List in server browser (close room to change)"));
    row2->addWidget(m_listed);
    m_session = new QLineEdit;
    m_session->setPlaceholderText(QStringLiteral("Session name"));
    row2->addWidget(m_session, 1);
    m_region = new QComboBox;
    for (const auto& [code, label] : NetPlayIndex::GetRegions())
      m_region->addItem(Q(label), Q(code));
    m_region->setCurrentIndex(m_region->findData(QStringLiteral("EU")));
    row2->addWidget(m_region);
    m_password = new QLineEdit;
    m_password->setPlaceholderText(QStringLiteral("List password (optional)"));
    row2->addWidget(m_password, 1);
    m_autoopen = new QCheckBox(QStringLiteral("Open room on start"));
    m_autoopen->setChecked(true);
    row2->addWidget(m_autoopen);
    room_layout->addLayout(row2);
    root->addWidget(room);

    auto* middle = new QHBoxLayout;

    // Files
    auto* games = new QGroupBox(QStringLiteral("Files"));
    auto* games_layout = new QVBoxLayout(games);
    m_games = Table({QStringLiteral("File"), QStringLiteral("ID"), QStringLiteral("Save")});
    connect(m_games, &QTableWidget::cellDoubleClicked, this, [this] { SelectGame(); });
    games_layout->addWidget(m_games);
    auto* game_row = new QHBoxLayout;
    Button(QStringLiteral("Select Game"), game_row, [this] { SelectGame(); });
    Button(QStringLiteral("Files Folder…"), game_row, [this] { ChooseGamesFolder(); });
    Button(QStringLiteral("Rescan"), game_row, [this] { ScanGames(); });
    games_layout->addLayout(game_row);
    auto* save_row = new QHBoxLayout;
    Button(QStringLiteral("Import Save…"), save_row, [this] { ImportSave(); });
    Button(QStringLiteral("Remove Save"), save_row, [this] { RemoveSave(); });
    Button(QStringLiteral("Open Saves Folder"), save_row, [this] { OpenSavesFolder(); });
    games_layout->addLayout(save_row);
    middle->addWidget(games, 1);

    // Session
    auto* session = new QGroupBox(QStringLiteral("Session"));
    auto* session_layout = new QVBoxLayout(session);
    m_current = new QLabel;
    m_current->setObjectName(QStringLiteral("current"));
    m_current->setWordWrap(true);
    session_layout->addWidget(m_current);
    auto* play_row = new QHBoxLayout;
    m_start = Button(QStringLiteral("▶  Start Game"), play_row, [this] { StartGame(); });
    m_stop = Button(QStringLiteral("■  Stop Game"), play_row, [this] { m_core->Stop(); });
    session_layout->addLayout(play_row);

    m_players = Table({QStringLiteral("Player"), QStringLiteral("Ping"), QStringLiteral("Game")});
    session_layout->addWidget(m_players);

    auto* player_row = new QHBoxLayout;
    Button(QStringLiteral("Kick"), player_row, [this] { Kick(); });
    m_locked = new QCheckBox(QStringLiteral("Lock room"));
    player_row->addWidget(m_locked);
    player_row->addStretch();
    player_row->addWidget(new QLabel(QStringLiteral("Buffer")));
    m_buffer = new QSpinBox;
    m_buffer->setRange(1, 60);
    m_buffer->setValue(5);
    connect(m_buffer, &QSpinBox::valueChanged, this,
            [this](int value) { m_core->SetBuffer(value); });
    player_row->addWidget(m_buffer);
    session_layout->addLayout(player_row);

    for (int kind = 0; kind < 2; ++kind)
    {
      auto* row = new QHBoxLayout;
      auto* title = new QLabel(kind == 0 ? QStringLiteral("GameCube") : QStringLiteral("Wii Remote"));
      title->setFixedWidth(80);
      row->addWidget(title);
      for (int slot = 0; slot < 4; ++slot)
      {
        row->addWidget(new QLabel(QString::number(slot + 1)));
        auto* combo = new QComboBox;
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(5);
        connect(combo, &QComboBox::activated, this, [this, kind, slot] { Assign(kind, slot); });
        row->addWidget(combo, 1);
        m_ports[kind][slot] = combo;
      }
      session_layout->addLayout(row);
    }
    middle->addWidget(session, 1);
    root->addLayout(middle, 3);

    // Chat and log
    auto* chat = new QGroupBox(QStringLiteral("Chat and log"));
    auto* chat_layout = new QVBoxLayout(chat);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    chat_layout->addWidget(m_log);
    auto* say_row = new QHBoxLayout;
    m_say = new QLineEdit;
    m_say->setPlaceholderText(QStringLiteral("Message to all players"));
    say_row->addWidget(m_say, 1);
    connect(m_say, &QLineEdit::returnPressed, this, [this] { Send(); });
    Button(QStringLiteral("Send"), say_row, [this] { Send(); });
    Button(QStringLiteral("Open Log File"), say_row, [this] {
      QDesktopServices::openUrl(QUrl::fromLocalFile(m_data_dir + QStringLiteral("/relay.log")));
    });
    chat_layout->addLayout(say_row);
    root->addWidget(chat, 2);

    resize(1100, 640);
  }

  void OpenLogFile()
  {
    const QString path = m_data_dir + QStringLiteral("/relay.log");
    if (QFile(path).size() > 5 * 1024 * 1024)
    {
      QFile::remove(path + QStringLiteral(".old"));
      QFile::rename(path, path + QStringLiteral(".old"));
    }
    m_log_file.setFileName(path);
    if (!m_log_file.open(QIODevice::Append | QIODevice::Text))
      Log(QStringLiteral("Cannot write the log file."));
  }

  void Log(const QString& line)
  {
    const QDateTime now = QDateTime::currentDateTime();
    m_recent.push_back(now.toString(QStringLiteral("HH:mm:ss  ")) + line);
    if (m_recent.size() > 200)
      m_recent.pop_front();
    if (m_headless)  // ends up in the system journal
    {
      std::printf("%s\n", line.toUtf8().constData());
      std::fflush(stdout);
    }
    m_log->appendPlainText(now.toString(QStringLiteral("HH:mm:ss  ")) + line);
    if (m_log_file.isOpen())
    {
      m_log_file.write(
          (now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss  ")) + line + u'\n').toUtf8());
      m_log_file.flush();
    }
  }

  void LoadSettings()
  {
#ifdef _WIN32
    const QString default_files = m_data_dir + QStringLiteral("/Files");
#else
    const QString default_files = QDir::homePath() + QStringLiteral("/Files");
#endif
    m_games_dir = m_settings.value(QStringLiteral("files"), default_files).toString();
    QDir().mkpath(m_games_dir);
    m_name->setText(m_settings.value(QStringLiteral("name"), QStringLiteral("Server")).toString());
    m_port->setValue(m_settings.value(QStringLiteral("port"), 2626).toInt());
    m_listed->setChecked(m_settings.value(QStringLiteral("listed"), false).toBool());
    m_session->setText(m_settings.value(QStringLiteral("session")).toString());
    m_password->setText(m_settings.value(QStringLiteral("password")).toString());
    const int region = m_region->findData(
        m_settings.value(QStringLiteral("region"), QStringLiteral("EU")).toString());
    if (region >= 0)
      m_region->setCurrentIndex(region);
    m_autoopen->setChecked(m_settings.value(QStringLiteral("autoopen"), true).toBool());
    m_buffer->setValue(m_settings.value(QStringLiteral("buffer"), 5).toInt());
    m_core->SetBuffer(m_buffer->value());
    const int dl_mbps = std::clamp(
        m_settings.value(QStringLiteral("download_mbps"), Relay::WebServer::MAX_DOWNLOAD_MBPS)
            .toInt(),
        Relay::WebServer::MIN_DOWNLOAD_MBPS, Relay::WebServer::MAX_DOWNLOAD_MBPS);
    m_web.SetDownloadLimitMBps(dl_mbps);
  }

  void SaveSettings()
  {
    m_settings.setValue(QStringLiteral("files"), m_games_dir);
    m_settings.setValue(QStringLiteral("name"), m_name->text());
    m_settings.setValue(QStringLiteral("port"), m_port->value());
    m_settings.setValue(QStringLiteral("listed"), m_listed->isChecked());
    m_settings.setValue(QStringLiteral("session"), m_session->text());
    m_settings.setValue(QStringLiteral("password"), m_password->text());
    m_settings.setValue(QStringLiteral("region"), m_region->currentData());
    m_settings.setValue(QStringLiteral("autoopen"), m_autoopen->isChecked());
    m_settings.setValue(QStringLiteral("buffer"), m_buffer->value());
    m_settings.setValue(QStringLiteral("download_mbps"), m_web.DownloadLimitMBps());
    if (const auto game = m_core->Game())
      m_settings.setValue(QStringLiteral("game"), Q(game->GetFilePath()));
    m_settings.sync();
  }

  bool Confirm(const QString& question)
  {
    if (m_headless)  // nobody could answer; the control page asks its own questions
      return false;
    return QMessageBox::question(this, QStringLiteral("Dolphin-Relay"), question) ==
           QMessageBox::Yes;
  }

  void Warn(const QString& message)
  {
    Log(message);
    if (!m_headless)
      QMessageBox::warning(this, QStringLiteral("Dolphin-Relay"), message);
  }

  int PlayerCount()
  {
    return m_core->IsOpen() ? static_cast<int>(m_core->Server()->GetRelayPlayers().size()) : 0;
  }

  void ToggleRoom()
  {
    if (m_core->IsOpen())
    {
      if (PlayerCount() > 0 &&
          !Confirm(QStringLiteral("Close the room? Everyone will be disconnected.")))
      {
        return;
      }
      m_core->CloseRoom();
    }
    else if (const QString error = OpenRoom(); !error.isEmpty())
    {
      Warn(error);
    }
    Refresh();
  }

  QString OpenRoom()
  {
    Relay::RoomOptions options;
    options.name = m_name->text().trimmed().toStdString();
    if (options.name.empty())
      options.name = "Server";
    options.port = static_cast<u16>(m_port->value());
    options.list_in_browser = m_listed->isChecked();
    options.session_name = m_session->text().trimmed().toStdString();
    options.region = m_region->currentData().toString().toStdString();
    options.password = m_password->text().toStdString();
    if (options.list_in_browser && options.session_name.empty())
      return QStringLiteral("Enter a session name to list the room.");
    SaveSettings();
    if (!m_core->OpenRoom(options))
      return QStringLiteral("The room could not be opened. Is port %1 in use?").arg(options.port);
    m_core->Server()->SetRoomLocked(m_locked->isChecked());
    return {};
  }

  // Asks Dolphin's own address service for this machine's public IP.
  void CopyIp()
  {
    m_copy_ip->setEnabled(false);
    std::thread([self = QPointer<Window>(this)] {
      Common::HttpRequest request{std::chrono::seconds{8}};
      const auto response = request.Get("https://ip.dolphin-emu.org/", {{"X-Is-Dolphin", "1"}});
      std::string ip;
      if (response)
        ip.assign(response->begin(), response->end());
      QMetaObject::invokeMethod(qApp, [self, ip] {
        if (!self)
          return;
        self->m_copy_ip->setEnabled(true);
        const QString address = Q(ip).trimmed();
        if (address.isEmpty() || address.size() > 45)
        {
          self->Warn(QStringLiteral("Could not find out the public IP. Try again."));
          return;
        }
        QApplication::clipboard()->setText(address);
        self->Log(QStringLiteral("Copied public IP %1 (port %2)")
                      .arg(address)
                      .arg(self->m_port->value()));
      });
    }).detach();
  }

  void Restart()
  {
    if (!Confirm(QStringLiteral("Restart the relay? Everyone will be disconnected.")))
      return;
    SaveSettings();
    m_restarting = true;
    QApplication::exit(EXIT_RESTART);
  }

  void ScanGames()
  {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_list = m_core->ScanGames(m_games_dir.toStdString());
    QApplication::restoreOverrideCursor();
    FillGames();
    Log(QStringLiteral("%1 game(s) in %2").arg(m_list.size()).arg(m_games_dir));

    if (!m_core->Game())
    {
      const std::string last = m_settings.value(QStringLiteral("game")).toString().toStdString();
      for (const auto& game : m_list)
      {
        if (game->GetFilePath() == last)
          UseGame(game);
      }
    }
  }

  int SelectedRow() const
  {
    const auto rows = m_games->selectionModel()->selectedRows();
    const int row = rows.isEmpty() ? -1 : rows.front().row();
    return row < static_cast<int>(m_list.size()) ? row : -1;
  }

  void FillGames()
  {
    const int selected = SelectedRow();
    m_games->setRowCount(static_cast<int>(m_list.size()));
    for (int row = 0; row < static_cast<int>(m_list.size()); ++row)
    {
      const auto& game = m_list[row];
      m_games->setItem(row, 0, new QTableWidgetItem(Q(game->GetFileName())));
      m_games->setItem(row, 1, new QTableWidgetItem(Q(game->GetGameID())));
      m_games->setItem(row, 2, new QTableWidgetItem(m_core->HasSave(*game) ?
                                                        QStringLiteral("yes") :
                                                        QStringLiteral("–")));
    }
    if (selected >= 0)
      m_games->selectRow(selected);
  }

  std::shared_ptr<const UICommon::GameFile> Highlighted()
  {
    const int row = SelectedRow();
    if (row < 0)
    {
      Warn(QStringLiteral("Click a game in the list first."));
      return nullptr;
    }
    return m_list[row];
  }

  void UseGame(const std::shared_ptr<const UICommon::GameFile>& game)
  {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_core->SetGame(game);
    QApplication::restoreOverrideCursor();
    Refresh();
  }

  void SelectGame()
  {
    const auto game = Highlighted();
    if (!game)
      return;
    if (m_core->IsOpen() && m_core->Server()->IsGameRunning() &&
        !Confirm(QStringLiteral("This stops the running game for everyone. Continue?")))
    {
      return;
    }
    UseGame(game);
    SaveSettings();
  }

  void ChooseGamesFolder()
  {
    const QString folder =
        QFileDialog::getExistingDirectory(this, QStringLiteral("Games folder"), m_games_dir);
    if (folder.isEmpty())
      return;
    m_games_dir = folder;
    SaveSettings();
    ScanGames();
  }

  void ImportSave()
  {
    const auto game = Highlighted();
    if (!game)
      return;
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Save file for %1").arg(Q(game->GetFileName())), QDir::homePath(),
        QStringLiteral("Save files (*.bin *.gci);;All files (*)"));
    if (file.isEmpty())
      return;
    const std::string error = m_core->ImportSave(*game, StringToPath(file.toStdString()));
    if (!error.empty())
      Warn(Q(error));
    else
      Log(QStringLiteral("Save imported for %1").arg(Q(game->GetGameID())));
    FillGames();
  }

  void RemoveSave()
  {
    const auto game = Highlighted();
    if (!game || !m_core->HasSave(*game) ||
        !Confirm(QStringLiteral("Delete the server's save for this game?")))
    {
      return;
    }
    m_core->RemoveSave(*game);
    FillGames();
  }

  void OpenSavesFolder()
  {
    // Opens the folder of the highlighted game, or the top folder if none is highlighted.
    // Click the empty part of the list to unselect.
    fs::path folder = m_core->SavesDir();
    const int row = SelectedRow();
    if (row >= 0)
    {
      folder = m_core->SaveDirFor(*m_list[row]);
      std::error_code ec;
      fs::create_directories(folder, ec);
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(Q(PathToString(folder)))))
      Warn(QStringLiteral("Saves are in: %1").arg(Q(PathToString(folder))));
  }

  void StartGame()
  {
    const std::string error = m_core->Start();
    if (!error.empty())
      Warn(Q(error));
    Refresh();
  }

  void Kick()
  {
    const int row = m_players->currentRow();
    if (!m_core->IsOpen() || row < 0)
      return;
    m_core->Server()->KickPlayer(
        static_cast<NetPlay::PlayerId>(m_players->item(row, 0)->data(Qt::UserRole).toInt()));
  }

  void Assign(int kind, int slot)
  {
    if (!m_core->IsOpen() || m_core->Server()->IsGameRunning())
      return;
    auto* server = m_core->Server();
    auto mapping = kind == 0 ? server->GetPadMapping() : server->GetWiimoteMapping();
    mapping[slot] =
        static_cast<NetPlay::PlayerId>(m_ports[kind][slot]->currentData().toInt());
    if (kind == 0)
      server->SetPadMapping(mapping);
    else
      server->SetWiimoteMapping(mapping);
  }

  void Send()
  {
    m_core->Say(m_say->text().trimmed().toStdString());
    m_say->clear();
  }

  // --- control page -------------------------------------------------------

  int Login(Relay::WebRequest& request)
  {
    // Shareable file download links carry a secret 6-hour token instead of portal login.
    if (request.method == "GET" && request.path == "/download")
      return 200;

    // Explicit logout returns 401 so the browser drops cached Basic Auth credentials
    // without counting as a failed password attempt.
    if (request.path == "/api/logout")
      return 401;

    // The web server in front (Caddy) tells who is connecting; the last entry is its own.
    std::string address = request.headers["x-forwarded-for"];
    if (const auto comma = address.rfind(','); comma != std::string::npos)
      address = address.substr(address.find_first_not_of(' ', comma + 1));

    QString name;
    bool admin = false;
    const auto result =
        m_users.Check(request.headers["authorization"], address, &name, &admin);
    if (result == Relay::Users::Result::LockedOut)
      return 429;
    if (result != Relay::Users::Result::Ok)
      return 401;
    request.user = name.toStdString();
    request.admin = admin;
    return 200;
  }

  static Relay::WebResponse ReplyJson(QJsonObject reply)
  {
    return {200, "application/json",
            QJsonDocument(reply).toJson(QJsonDocument::Compact).toStdString()};
  }

  static Relay::WebResponse Reply(const QString& error = {})
  {
    QJsonObject reply;
    reply[QStringLiteral("error")] = error;
    return ReplyJson(std::move(reply));
  }

  // Keeps only harmless ASCII filename characters, no folders or leading dots.
  static QString SafeFileName(const QString& name, int max_len = 120)
  {
    QString safe;
    for (const QChar c : name.section(u'/', -1).section(u'\\', -1).right(max_len))
    {
      const bool plain = c.unicode() < 128 && (c.isLetterOrNumber() || c == u'.' || c == u'-' ||
                                               c == u'_' || c == u' ');
      safe += plain ? c : QChar(u'_');
    }
    while (safe.startsWith(u'.'))
      safe.remove(0, 1);
    return safe.trimmed();
  }

  static std::string RandomTokenHex()
  {
    static constexpr char hex[] = "0123456789abcdef";
    std::string token;
    token.reserve(64);
    for (int i = 0; i < 8; ++i)
    {
      const quint32 word = QRandomGenerator::system()->generate();
      for (int shift = 28; shift >= 0; shift -= 4)
        token += hex[(word >> shift) & 0xF];
    }
    return token;
  }

  void PruneDownloadTokens()
  {
    const auto now = std::chrono::steady_clock::now();
    std::erase_if(m_download_tokens, [now](const auto& item) { return item.second.expires <= now; });
  }

  std::string PrepareUpload(const Relay::WebRequest& request, std::uint64_t length)
  {
    if (request.method != "POST" || request.path != "/api/file")
      return {};
    if (length > 10ULL * 1024 * 1024 * 1024)
      return {};
    const auto name = request.query.find("name");
    if (name == request.query.end() || SafeFileName(Q(name->second)).isEmpty())
      return {};
    QDir().mkpath(m_games_dir);
    const QString temp =
        m_games_dir + QStringLiteral("/.upload-") + Q(RandomTokenHex()) + QStringLiteral(".tmp");
    return temp.toStdString();
  }

  Relay::WebResponse HandleWeb(const Relay::WebRequest& request)
  {
    if (request.method == "GET" && (request.path == "/" || request.path == "/index.html"))
      return {200, "text/html; charset=utf-8", std::string(WEB_PAGE, sizeof(WEB_PAGE))};
    if (request.method == "GET" && request.path == "/download")
    {
      PruneDownloadTokens();
      const auto token = request.query.find("token");
      if (token == request.query.end())
        return {404, "text/plain; charset=utf-8", "This download link is invalid or has expired."};
      const auto it = m_download_tokens.find(token->second);
      if (it == m_download_tokens.end())
        return {404, "text/plain; charset=utf-8", "This download link is invalid or has expired."};
      const QFileInfo info(it->second.path);
      if (!info.exists() || !info.isFile())
        return {404, "text/plain; charset=utf-8", "This file is no longer available."};
      Relay::WebResponse response;
      response.status = 200;
      response.type = "application/octet-stream";
      response.file_path = it->second.path.toStdString();
      response.download_name = it->second.name.toStdString();
      response.file_size = static_cast<std::uint64_t>(info.size());
      return response;
    }
    if (request.method == "GET" && request.path == "/api/state")
      return {200, "application/json", State(request)};
    if (request.method == "POST" && request.path == "/api/action")
    {
      const QJsonDocument json = QJsonDocument::fromJson(QByteArray::fromStdString(request.body));
      if (!json.isObject())
        return {400, "text/plain", "bad request"};
      QJsonObject extra;
      const QString error = Action(request, json.object(), &extra);
      Refresh();
      extra[QStringLiteral("error")] = error;
      return ReplyJson(std::move(extra));
    }
    if (request.method == "POST" && request.path == "/api/file")
    {
      const auto name = request.query.find("name");
      if (name == request.query.end())
        return {400, "text/plain", "bad request"};
      const QString error = FinishUploadFile(request, Q(name->second));
      if (error.isEmpty())
        Refresh();
      return Reply(error);
    }
    if (request.method == "POST" && request.path == "/api/save")
    {
      const auto game = request.query.find("game");
      const auto name = request.query.find("name");
      if (game == request.query.end() || name == request.query.end())
        return {400, "text/plain", "bad request"};
      const QString error = UploadSave(Q(game->second), Q(name->second), request.body);
      if (error.isEmpty())
        Log(QStringLiteral("(web) %1 uploaded a save").arg(Q(request.user)));
      return Reply(error);
    }
    return {404, "text/plain", "not found"};
  }

  std::string State(const Relay::WebRequest& request)
  {
    if (action == QStringLiteral("change_password"))
    {
      const QString error = m_users.ChangePassword(
          Q(who.user), request[QStringLiteral("old_password")].toString(),
          request[QStringLiteral("new_password")].toString());
      if (error.isEmpty())
        Announce(who, QStringLiteral("changed their password"), false);
      return error;
    }
    const bool open = m_core->IsOpen();
    auto* server = m_core->Server();
    const auto current = m_core->Game();

    QJsonObject s;
    s[QStringLiteral("version")] = QStringLiteral(RELAY_VERSION);
    s[QStringLiteral("dolphin")] = DolphinVersion();
    s[QStringLiteral("open")] = open;
    s[QStringLiteral("running")] =
        open && (server->IsGameRunning() || server->IsStartPending());
    s[QStringLiteral("locked")] = m_locked->isChecked();
    s[QStringLiteral("buffer")] = m_buffer->value();
    s[QStringLiteral("game")] = current ? Q(m_core->GameName()) : QString();

    QJsonArray games;
    for (const auto& game : m_list)
    {
      QJsonObject g;
      g[QStringLiteral("path")] = Q(game->GetFilePath());
      g[QStringLiteral("name")] = Q(game->GetFileName());
      g[QStringLiteral("id")] = Q(game->GetGameID());
      g[QStringLiteral("save")] = m_core->HasSave(*game);
      g[QStringLiteral("current")] = current && current->GetFilePath() == game->GetFilePath();
      games.append(g);
    }
    s[QStringLiteral("games")] = games;

    QJsonArray files;
    const QFileInfoList entries =
        QDir(m_games_dir)
            .entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& info : entries)
    {
      const QString fname = info.fileName();
      if (fname.startsWith(QStringLiteral(".upload-")) && fname.endsWith(QStringLiteral(".tmp")))
        continue;
      const QString fpath = info.absoluteFilePath();
      const auto game = ListedGameByCanonical(info.canonicalFilePath());
      QJsonObject f;
      f[QStringLiteral("path")] = game ? Q(game->GetFilePath()) : fpath;
      f[QStringLiteral("name")] = fname;
      f[QStringLiteral("size")] = static_cast<qint64>(info.size());
      f[QStringLiteral("is_game")] = static_cast<bool>(game);
      f[QStringLiteral("id")] = game ? Q(game->GetGameID()) : QString();
      f[QStringLiteral("save")] = game && m_core->HasSave(*game);
      f[QStringLiteral("current")] =
          game && current && current->GetFilePath() == game->GetFilePath();
      files.append(f);
    }
    s[QStringLiteral("files")] = files;

    PruneDownloadTokens();
    const auto now = std::chrono::steady_clock::now();
    struct ActiveLink
    {
      std::string token;
      QString name;
      qint64 remaining;
    };
    std::vector<ActiveLink> active_links;
    for (auto it = m_download_tokens.begin(); it != m_download_tokens.end();)
    {
      const QFileInfo info(it->second.path);
      if (!info.exists() || !info.isFile())
      {
        it = m_download_tokens.erase(it);
        continue;
      }
      const qint64 remaining =
          std::chrono::duration_cast<std::chrono::seconds>(it->second.expires - now).count();
      if (remaining > 0)
        active_links.push_back({it->first, it->second.name, remaining});
      ++it;
    }
    std::ranges::sort(active_links, std::greater{}, &ActiveLink::remaining);
    QJsonArray links;
    for (const auto& item : active_links)
    {
      QJsonObject link;
      link[QStringLiteral("token")] = Q(item.token);
      link[QStringLiteral("url")] = QStringLiteral("/download?token=") + Q(item.token);
      link[QStringLiteral("name")] = item.name;
      link[QStringLiteral("expires_in")] = item.remaining;
      links.append(link);
    }
    s[QStringLiteral("links")] = links;
    s[QStringLiteral("download_mbps")] = m_web.DownloadLimitMBps();

    QJsonArray players;
    if (open)
    {
      for (const auto& player : server->GetRelayPlayers())
      {
        QJsonObject p;
        p[QStringLiteral("pid")] = player.pid;
        p[QStringLiteral("name")] = Q(player.name);
        p[QStringLiteral("ping")] = static_cast<int>(player.ping);
        p[QStringLiteral("ok")] =
            player.game_status == NetPlay::SyncIdentifierComparison::SameGame;
        players.append(p);
      }
    }
    s[QStringLiteral("players")] = players;

    for (int kind = 0; kind < 2; ++kind)
    {
      const auto mapping = !open ? NetPlay::PadMappingArray{} :
                           kind == 0 ? server->GetPadMapping() :
                                       server->GetWiimoteMapping();
      QJsonArray ports;
      for (const auto pid : mapping)
        ports.append(static_cast<int>(pid));
      s[kind == 0 ? QStringLiteral("pads") : QStringLiteral("wiimotes")] = ports;
    }

    QJsonObject settings;
    settings[QStringLiteral("name")] = m_name->text();
    settings[QStringLiteral("port")] = m_port->value();
    settings[QStringLiteral("listed")] = m_listed->isChecked();
    settings[QStringLiteral("session")] = m_session->text();
    settings[QStringLiteral("region")] = m_region->currentData().toString();
    settings[QStringLiteral("password")] = m_password->text();
    s[QStringLiteral("settings")] = settings;

    QJsonArray regions;
    for (int i = 0; i < m_region->count(); ++i)
      regions.append(QJsonArray{m_region->itemData(i).toString(), m_region->itemText(i)});
    s[QStringLiteral("regions")] = regions;

    s[QStringLiteral("me")] = Q(request.user);
    s[QStringLiteral("admin")] = request.admin;
    s[QStringLiteral("users")] =
        request.admin ? QJsonArray::fromStringList(m_users.Players()) : QJsonArray();

    QJsonArray log;
    for (const QString& line : m_recent)
      log.append(line);
    s[QStringLiteral("log")] = log;
    return QJsonDocument(s).toJson(QJsonDocument::Compact).toStdString();
  }

  // Only games found in the Files folder can be named by the page.
  std::shared_ptr<const UICommon::GameFile> ListedGame(const QString& path) const
  {
    for (const auto& game : m_list)
    {
      if (Q(game->GetFilePath()) == path)
        return game;
    }
    return nullptr;
  }

  std::shared_ptr<const UICommon::GameFile> ListedGameByCanonical(const QString& canonical) const
  {
    if (canonical.isEmpty())
      return nullptr;
    for (const auto& game : m_list)
    {
      if (QFileInfo(Q(game->GetFilePath())).canonicalFilePath() == canonical)
        return game;
    }
    return nullptr;
  }

  // Only regular files directly inside m_games_dir can be accessed or deleted.
  QFileInfo ListedFile(const QString& path) const
  {
    if (path.isEmpty())
      return {};
    const QFileInfo info(path);
    const QString root = QDir(m_games_dir).canonicalPath();
    if (root.isEmpty() || !info.exists() || !info.isFile())
      return {};
    if (info.dir().canonicalPath() != root)
      return {};
    const QString fname = info.fileName();
    if (fname.startsWith(QStringLiteral(".upload-")) && fname.endsWith(QStringLiteral(".tmp")))
      return {};
    return info;
  }

  // Says in the log (and for the big things also in the room chat) who did what.
  void Announce(const Relay::WebRequest& who, const QString& what, bool chat)
  {
    const QString line = QStringLiteral("%1 %2").arg(Q(who.user), what);
    Log(QStringLiteral("(web) ") + line);
    if (chat && m_core->IsOpen())
      m_core->Say(line.toStdString());
  }

  QString Action(const Relay::WebRequest& who, const QJsonObject& request,
                 QJsonObject* extra = nullptr)
  {
    const QString action = request[QStringLiteral("action")].toString();
    if (action == QStringLiteral("user_add") || action == QStringLiteral("user_remove"))
    {
      if (!who.admin)
        return QStringLiteral("Only the administrator can manage users.");
      const QString name = request[QStringLiteral("name")].toString().trimmed();
      const bool add = action == QStringLiteral("user_add");
      const QString error =
          add ? m_users.SetPlayer(name, request[QStringLiteral("password")].toString()) :
                m_users.Remove(name);
      if (error.isEmpty())
      {
        Announce(who, (add ? QStringLiteral("saved user %1") : QStringLiteral("removed user %1"))
                          .arg(name),
                 false);
      }
      return error;
    }
    const bool open = m_core->IsOpen();
    auto* server = m_core->Server();

    if (action == QStringLiteral("start"))
    {
      const QString error = Q(m_core->Start());
      if (error.isEmpty())
        Announce(who, QStringLiteral("started the game"), true);
      return error;
    }
    if (action == QStringLiteral("stop"))
    {
      Announce(who, QStringLiteral("stopped the game"), true);
      m_core->Stop();
      return {};
    }
    if (action == QStringLiteral("rescan"))
    {
      ScanGames();
      return {};
    }
    if (action == QStringLiteral("create_link"))
    {
      const QFileInfo info = ListedFile(request[QStringLiteral("path")].toString());
      if (!info.exists())
        return QStringLiteral("That file is not in the list. Press Rescan.");
      PruneDownloadTokens();
      const std::string token = RandomTokenHex();
      const auto expires = std::chrono::steady_clock::now() + std::chrono::hours{6};
      m_download_tokens[token] = {info.canonicalFilePath(), info.fileName(), expires};
      Announce(who, QStringLiteral("created a 6-hour download link for %1").arg(info.fileName()),
               false);
      if (extra)
      {
        (*extra)[QStringLiteral("url")] = QStringLiteral("/download?token=") + Q(token);
        (*extra)[QStringLiteral("expires_in")] = 6 * 3600;
      }
      return {};
    }
    if (action == QStringLiteral("delete_link"))
    {
      PruneDownloadTokens();
      const std::string token = request[QStringLiteral("token")].toString().toStdString();
      const auto it = m_download_tokens.find(token);
      if (it == m_download_tokens.end())
        return QStringLiteral("That download link has already expired or been deleted.");
      const QString fname = it->second.name;
      m_download_tokens.erase(it);
      Announce(who, QStringLiteral("deleted the download link for %1").arg(fname), false);
      return {};
    }
    if (action == QStringLiteral("download_speed"))
    {
      const int requested = request[QStringLiteral("value")].toInt(m_web.DownloadLimitMBps());
      const int clamped = std::clamp(requested, Relay::WebServer::MIN_DOWNLOAD_MBPS,
                                     Relay::WebServer::MAX_DOWNLOAD_MBPS);
      m_web.SetDownloadLimitMBps(clamped);
      SaveSettings();
      Announce(who, QStringLiteral("set download speed limit to %1 MB/s").arg(clamped), false);
      return {};
    }
    if (action == QStringLiteral("delete_file"))
    {
      const QFileInfo info = ListedFile(request[QStringLiteral("path")].toString());
      if (!info.exists())
        return QStringLiteral("That file is not in the list. Press Rescan.");
      const auto current = m_core->Game();
      if (current &&
          QFileInfo(Q(current->GetFilePath())).canonicalFilePath() == info.canonicalFilePath() &&
          open && (server->IsGameRunning() || server->IsStartPending()))
      {
        return QStringLiteral("Stop the running game before deleting this file.");
      }
      const QString canonical = info.canonicalFilePath();
      const QString fname = info.fileName();
      if (!QFile::remove(info.absoluteFilePath()))
        return QStringLiteral("The file could not be deleted.");
      std::erase_if(m_download_tokens,
                    [&canonical](const auto& item) { return item.second.path == canonical; });
      Announce(who, QStringLiteral("deleted %1").arg(fname), false);
      ScanGames();
      return {};
    }
    if (action == QStringLiteral("select") || action == QStringLiteral("remove_save"))
    {
      const auto game = ListedGame(request[QStringLiteral("path")].toString());
      if (!game)
        return QStringLiteral("That game is not in the list. Press Rescan.");
      if (action == QStringLiteral("select"))
      {
        Announce(who, QStringLiteral("changed the game"), true);
        UseGame(game);
        SaveSettings();
      }
      else
      {
        m_core->RemoveSave(*game);
        Announce(who, QStringLiteral("removed the save for %1").arg(Q(game->GetGameID())), false);
        FillGames();
      }
      return {};
    }
    if (action == QStringLiteral("lock"))
    {
      m_locked->setChecked(request[QStringLiteral("value")].toBool());
      return {};
    }
    if (action == QStringLiteral("buffer"))
    {
      m_buffer->setValue(request[QStringLiteral("value")].toInt(m_buffer->value()));
      SaveSettings();
      return {};
    }
    if (action == QStringLiteral("say"))
    {
      m_core->Say(request[QStringLiteral("text")].toString().trimmed().left(200).toStdString());
      return {};
    }
    if (action == QStringLiteral("kick"))
    {
      const int pid = request[QStringLiteral("pid")].toInt();
      if (open)
      {
        for (const auto& player : server->GetRelayPlayers())
        {
          if (player.pid == pid)
          {
            Announce(who, QStringLiteral("removed %1").arg(Q(player.name)), true);
            server->KickPlayer(player.pid);
          }
        }
      }
      return {};
    }
    if (action == QStringLiteral("assign"))
    {
      const QString kind = request[QStringLiteral("kind")].toString();
      const int slot = request[QStringLiteral("slot")].toInt(-1);
      const int pid = request[QStringLiteral("pid")].toInt(-1);
      if (!open || server->IsGameRunning() || server->IsStartPending())
        return QStringLiteral("Controllers can only be changed in the lobby.");
      bool known = pid == 0;
      for (const auto& player : server->GetRelayPlayers())
        known |= player.pid == pid;
      if (!known || slot < 0 || slot > 3 ||
          (kind != QStringLiteral("pads") && kind != QStringLiteral("wiimotes")))
      {
        return QStringLiteral("That player is no longer there.");
      }
      const bool pads = kind == QStringLiteral("pads");
      auto mapping = pads ? server->GetPadMapping() : server->GetWiimoteMapping();
      mapping[slot] = static_cast<NetPlay::PlayerId>(pid);
      if (pads)
        server->SetPadMapping(mapping);
      else
        server->SetWiimoteMapping(mapping);
      return {};
    }
    if (action == QStringLiteral("close"))
    {
      Announce(who, QStringLiteral("closed the room"), false);
      m_core->CloseRoom();
      return {};
    }
    if (action == QStringLiteral("open"))
    {
      if (open)
        return {};
      const int port = request[QStringLiteral("port")].toInt();
      if (port < m_port->minimum() || port > m_port->maximum())
        return QStringLiteral("The port must be between 1024 and 65535.");
      m_name->setText(request[QStringLiteral("name")].toString().left(30));
      m_port->setValue(port);
      m_listed->setChecked(request[QStringLiteral("listed")].toBool());
      m_session->setText(request[QStringLiteral("session")].toString().left(100));
      const int region = m_region->findData(request[QStringLiteral("region")].toString());
      if (region >= 0)
        m_region->setCurrentIndex(region);
      m_password->setText(request[QStringLiteral("password")].toString().left(100));
      return OpenRoom();
    }
    if (action == QStringLiteral("restart"))
    {
      Announce(who, QStringLiteral("restarted the relay"), true);
      SaveSettings();
      m_restarting = true;
      // Give the answer time to reach the browser first.
      QTimer::singleShot(500, this, [] { QApplication::exit(EXIT_RESTART); });
      return {};
    }
    return QStringLiteral("Unknown action.");
  }

  QString FinishUploadFile(const Relay::WebRequest& request, const QString& name)
  {
    const QString safe = SafeFileName(name);
    const QString temp_path = Q(request.body_file);
    auto remove_temp = [&] {
      if (!temp_path.isEmpty())
        QFile::remove(temp_path);
    };
    if (safe.isEmpty())
    {
      remove_temp();
      return QStringLiteral("Choose a valid file name.");
    }
    const QString dest = m_games_dir + QStringLiteral("/") + safe;
    if (temp_path.isEmpty())
    {
      QDir().mkpath(m_games_dir);
      QFile file(dest);
      if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
          file.write(request.body.data(), static_cast<qint64>(request.body.size())) !=
              static_cast<qint64>(request.body.size()))
      {
        return QStringLiteral("The server could not store the file.");
      }
      file.close();
    }
    else
    {
      if (QFileInfo::exists(dest) && !QFile::remove(dest))
      {
        remove_temp();
        return QStringLiteral("The existing file could not be replaced.");
      }
      if (!QFile::rename(temp_path, dest))
      {
        remove_temp();
        return QStringLiteral("The server could not store the file.");
      }
    }
    Announce(request, QStringLiteral("uploaded %1").arg(safe), false);
    ScanGames();
    return {};
  }

  QString UploadSave(const QString& game_path, const QString& name, const std::string& bytes)
  {
    const auto game = ListedGame(game_path);
    if (!game)
      return QStringLiteral("That game is not in the list. Press Rescan.");

    const QString safe = SafeFileName(name, 80);
    if (!safe.endsWith(QStringLiteral(".gci"), Qt::CaseInsensitive) &&
        !safe.endsWith(QStringLiteral(".bin"), Qt::CaseInsensitive))
    {
      return QStringLiteral("Choose a .gci (GameCube) or data.bin (Wii) file.");
    }

    QTemporaryDir folder;
    if (!folder.isValid())
      return QStringLiteral("The server could not store the file.");
    const QString path = folder.filePath(safe);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(bytes.data(), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size()))
    {
      return QStringLiteral("The server could not store the file.");
    }
    file.close();

    const std::string error = m_core->ImportSave(*game, StringToPath(path.toStdString()));
    if (!error.empty())
    {
      Log(Q(error));
      return Q(error);
    }
    Log(QStringLiteral("Save imported for %1").arg(Q(game->GetGameID())));
    FillGames();
    return {};
  }

  // ------------------------------------------------------------------------

  void Refresh()
  {
    const bool open = m_core->IsOpen();
    auto* server = m_core->Server();
    if (open)
      server->SetRoomLocked(m_locked->isChecked());
    const bool running = open && (server->IsGameRunning() || server->IsStartPending());
    const auto players =
        open ? server->GetRelayPlayers() : std::vector<NetPlay::NetPlayServer::RelayPlayer>{};

    m_open->setText(open ? QStringLiteral("Close Room") : QStringLiteral("Open Room"));
    for (QWidget* w : std::initializer_list<QWidget*>{m_name, m_port, m_listed, m_session,
                                                      m_region, m_password})
    {
      w->setEnabled(!open);
      w->setToolTip(open ? QStringLiteral("Close the room to change this") : QString());
    }
    m_status->setText(!open ? QStringLiteral("● Room closed") :
                      running ? QStringLiteral("● In game (nobody can join)") :
                      m_locked->isChecked() ? QStringLiteral("● Locked") :
                                              QStringLiteral("● Waiting for players"));
    m_status->setStyleSheet(!open ? QStringLiteral("color:#a33") :
                            running ? QStringLiteral("color:#b60") :
                                      QStringLiteral("color:#277a3e"));
    m_current->setText(m_core->Game() ? Q(m_core->GameName()) :
                                        QStringLiteral("No game selected"));
    m_start->setEnabled(open && !running && !players.empty() && m_core->Game());
    m_stop->setEnabled(running);

    // Save column, so files copied in by hand show up too
    for (int row = 0; row < m_games->rowCount() && row < static_cast<int>(m_list.size()); ++row)
    {
      m_games->item(row, 2)->setText(m_core->HasSave(*m_list[row]) ? QStringLiteral("yes") :
                                                                     QStringLiteral("–"));
    }

    // Players
    int selected_pid = 0;
    if (m_players->currentRow() >= 0)
      selected_pid = m_players->item(m_players->currentRow(), 0)->data(Qt::UserRole).toInt();
    m_players->setRowCount(static_cast<int>(players.size()));
    for (int row = 0; row < static_cast<int>(players.size()); ++row)
    {
      const auto& player = players[row];
      auto* name = new QTableWidgetItem(Q(player.name));
      name->setData(Qt::UserRole, player.pid);
      m_players->setItem(row, 0, name);
      m_players->setItem(row, 1, new QTableWidgetItem(QStringLiteral("%1 ms").arg(player.ping)));
      const bool same = player.game_status == NetPlay::SyncIdentifierComparison::SameGame;
      m_players->setItem(row, 2, new QTableWidgetItem(!m_core->Game() ? QStringLiteral("–") :
                                                      same ? QStringLiteral("ok") :
                                                             QStringLiteral("missing")));
      if (player.pid == selected_pid)
        m_players->selectRow(row);
    }

    // Controller ports
    for (int kind = 0; kind < 2; ++kind)
    {
      const auto mapping = !open ? NetPlay::PadMappingArray{} :
                           kind == 0 ? server->GetPadMapping() :
                                       server->GetWiimoteMapping();
      for (int slot = 0; slot < 4; ++slot)
      {
        QComboBox* combo = m_ports[kind][slot];
        combo->setEnabled(open && !running);
        if (combo->view()->isVisible())
          continue;
        combo->clear();
        combo->addItem(QStringLiteral("–"), 0);
        for (const auto& player : players)
          combo->addItem(Q(player.name), player.pid);
        combo->setCurrentIndex(std::max(0, combo->findData(mapping[slot])));
      }
    }
  }

  struct DownloadToken
  {
    QString path;
    QString name;
    std::chrono::steady_clock::time_point expires;
  };

  static inline Window* s_instance = nullptr;

  QString m_data_dir;
  bool m_headless;
  Relay::Users m_users;
  QString m_games_dir;
  QSettings m_settings;
  QFile m_log_file;
  QTimer m_timer;
  QTimer m_web_timer;
  Relay::WebServer m_web;
  std::map<std::string, DownloadToken> m_download_tokens;
  std::deque<QString> m_recent;
  bool m_restarting = false;
  std::unique_ptr<Relay::Core> m_core;
  std::vector<std::shared_ptr<const UICommon::GameFile>> m_list;

  QLineEdit *m_name, *m_session, *m_password, *m_say;
  QSpinBox *m_port, *m_buffer;
  QCheckBox *m_listed, *m_autoopen, *m_locked;
  QComboBox* m_region;
  QLabel *m_status, *m_current;
  QPushButton *m_open, *m_start, *m_stop, *m_copy_ip;
  QTableWidget *m_games, *m_players;
  QPlainTextEdit* m_log;
  std::array<std::array<QComboBox*, 4>, 2> m_ports{};
};

// --set-admin <name>: stores the web page's administrator; the password comes from standard input,
// so it never appears in the process list.
static int SetAdmin(int argc, char* argv[])
{
  QCoreApplication app(argc, argv);
  const QStringList args = app.arguments();
  const int at = args.indexOf(QStringLiteral("--set-admin"));
  const int data = args.indexOf(QStringLiteral("--data"));
  const QString data_dir = data >= 0 && data + 1 < args.size() ? args[data + 1] : DefaultDataDir();
  std::string password;
  std::getline(std::cin, password);
  Relay::Users users(UsersFile(data_dir));
  const QString error = users.SetAdmin(at + 1 < args.size() ? args[at + 1] : QString(),
                                       QString::fromStdString(password));
  if (!error.isEmpty())
    std::fprintf(stderr, "%s\n", error.toUtf8().constData());
  return error.isEmpty() ? 0 : 1;
}

int main(int argc, char* argv[])
{
  for (int i = 1; i < argc; ++i)
  {
    if (std::string_view(argv[i]) == "--set-admin")
      return SetAdmin(argc, argv);
  }

  // --headless: no window at all, controlled through the web page.
  bool headless = false;
#ifndef _WIN32
  for (int i = 1; i < argc; ++i)
    headless |= std::string_view(argv[i]) == "--headless";
  if (headless)
    qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
  QApplication app(argc, argv);
  app.setStyle(QStringLiteral("Fusion"));
  app.setStyleSheet(QStringLiteral(
      "QWidget { font-size: 10pt; }"
      "QGroupBox { font-weight: bold; border: 1px solid #c9cdd3; border-radius: 8px;"
      " margin-top: 10px; padding-top: 6px; }"
      "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }"
      "QPushButton { padding: 5px 12px; }"
      "QLabel#current { font-size: 13pt; font-weight: bold; }"
      "QLabel#status { font-weight: bold; }"));

  const QStringList args = app.arguments();
  QString data_dir = DefaultDataDir();
  if (const int i = args.indexOf(QStringLiteral("--data")); i >= 0 && i + 1 < args.size())
    data_dir = args[i + 1];
  QDir().mkpath(data_dir);

  // --web [port] switches the control page on.
  int web_port = 0;
  if (const int i = args.indexOf(QStringLiteral("--web")); i >= 0)
  {
    web_port = i + 1 < args.size() ? args[i + 1].toInt() : 0;
    if (web_port <= 0 || web_port > 65535)
      web_port = 8080;
  }
  if (headless && web_port == 0)
    web_port = 8080;

  QLockFile lock(data_dir + QStringLiteral("/relay.lock"));
  if (!lock.tryLock(500))
  {
    if (headless)
    {
      std::fprintf(stderr, "Dolphin-Relay is already running.\n");
      return 1;
    }
    QMessageBox::information(nullptr, QStringLiteral("Dolphin-Relay"),
                             QStringLiteral("Dolphin-Relay is already running."));
    return 0;
  }

  UICommon::SetUserDirectory((data_dir + QStringLiteral("/dolphin")).toStdString());
  UICommon::CreateDirectories();
  UICommon::Init();

  int result;
  {
    Window window(data_dir, headless);
    const bool web_ok = web_port == 0 || window.StartWeb(static_cast<u16>(web_port));
    if (!headless)
      window.show();
    // Without a window and without the web page there would be no way to control it.
    result = headless && !web_ok ? 1 : app.exec();
  }
  UICommon::Shutdown();
  // The Linux start script restarts us itself; elsewhere we start the new copy here.
  if (result == EXIT_RESTART && !qEnvironmentVariableIsSet("DOLPHIN_RELAY_WRAPPER"))
  {
    lock.unlock();
    QProcess::startDetached(QApplication::applicationFilePath(), args.mid(1));
    return 0;
  }
  return result;
}
