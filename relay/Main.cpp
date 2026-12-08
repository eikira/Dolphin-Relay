// Dolphin-Relay - the window.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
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
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLockFile>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "Common/HttpRequest.h"
#include "Common/MsgHandler.h"
#include "Common/StringUtil.h"
#include "Common/Version.h"
#include "DiscIO/Enums.h"
#include "DolphinRelay/RelayCore.h"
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

class Window final : public QWidget
{
public:
  explicit Window(const QString& data_dir)
      : m_data_dir(data_dir),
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

  ~Window() override
  {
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

    // Games
    auto* games = new QGroupBox(QStringLiteral("Games"));
    auto* games_layout = new QVBoxLayout(games);
    m_games = Table({QStringLiteral("File"), QStringLiteral("ID"), QStringLiteral("Save")});
    connect(m_games, &QTableWidget::cellDoubleClicked, this, [this] { SelectGame(); });
    games_layout->addWidget(m_games);
    auto* game_row = new QHBoxLayout;
    Button(QStringLiteral("Select Game"), game_row, [this] { SelectGame(); });
    Button(QStringLiteral("Games Folder…"), game_row, [this] { ChooseGamesFolder(); });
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
    const QString default_games = m_data_dir + QStringLiteral("/games");
#else
    const QString default_games = QDir::homePath() + QStringLiteral("/games");
#endif
    m_games_dir = m_settings.value(QStringLiteral("games"), default_games).toString();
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
  }

  void SaveSettings()
  {
    m_settings.setValue(QStringLiteral("games"), m_games_dir);
    m_settings.setValue(QStringLiteral("name"), m_name->text());
    m_settings.setValue(QStringLiteral("port"), m_port->value());
    m_settings.setValue(QStringLiteral("listed"), m_listed->isChecked());
    m_settings.setValue(QStringLiteral("session"), m_session->text());
    m_settings.setValue(QStringLiteral("password"), m_password->text());
    m_settings.setValue(QStringLiteral("region"), m_region->currentData());
    m_settings.setValue(QStringLiteral("autoopen"), m_autoopen->isChecked());
    m_settings.setValue(QStringLiteral("buffer"), m_buffer->value());
    if (const auto game = m_core->Game())
      m_settings.setValue(QStringLiteral("game"), Q(game->GetFilePath()));
    m_settings.sync();
  }

  bool Confirm(const QString& question)
  {
    return QMessageBox::question(this, QStringLiteral("Dolphin-Relay"), question) ==
           QMessageBox::Yes;
  }

  void Warn(const QString& message)
  {
    Log(message);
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
    else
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
      {
        Warn(QStringLiteral("Enter a session name to list the room."));
        return;
      }
      SaveSettings();
      if (m_core->OpenRoom(options))
        m_core->Server()->SetRoomLocked(m_locked->isChecked());
    }
    Refresh();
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

  static inline Window* s_instance = nullptr;

  QString m_data_dir;
  QString m_games_dir;
  QSettings m_settings;
  QFile m_log_file;
  QTimer m_timer;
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

int main(int argc, char* argv[])
{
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
#ifdef _WIN32
  QString data_dir = QDir::homePath() + QStringLiteral("/Dolphin-Relay");
#else
  QString data_dir = QDir::homePath() + QStringLiteral("/relay");
#endif
  if (const int i = args.indexOf(QStringLiteral("--data")); i >= 0 && i + 1 < args.size())
    data_dir = args[i + 1];
  QDir().mkpath(data_dir);

  QLockFile lock(data_dir + QStringLiteral("/relay.lock"));
  if (!lock.tryLock(500))
  {
    QMessageBox::information(nullptr, QStringLiteral("Dolphin-Relay"),
                             QStringLiteral("Dolphin-Relay is already running."));
    return 0;
  }

  UICommon::SetUserDirectory((data_dir + QStringLiteral("/dolphin")).toStdString());
  UICommon::CreateDirectories();
  UICommon::Init();

  int result;
  {
    Window window(data_dir);
    window.show();
    result = app.exec();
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
