// Dolphin-Relay - accounts for the web control page.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// One administrator (set on the server with --set-admin) and any number of players, who may do
// everything except manage accounts. Passwords are stored only as salted, slow hashes.
#pragma once

#include <chrono>
#include <map>
#include <string>

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace Relay
{
class Users
{
public:
  enum class Result
  {
    Ok,
    Denied,
    LockedOut,  // too many wrong passwords from this address
  };

  static constexpr int MIN_PASSWORD = 12;

  explicit Users(QString file);

  // authorization: the value of the HTTP "Authorization" header (may be empty).
  Result Check(const std::string& authorization, const std::string& address, QString* name,
               bool* admin);

  // Each returns an error text, or nothing on success.
  QString SetAdmin(const QString& name, const QString& password);
  QString SetPlayer(const QString& name, const QString& password);  // adds or changes
  QString ChangePassword(const QString& name, const QString& old_password,
                         const QString& new_password);
  QString Remove(const QString& name);                             // players only

  QStringList Players() const;

private:
  QJsonObject Load() const;
  QString Save(const QJsonObject& users) const;
  QString Set(const QString& name, const QString& password, bool admin);

  struct Failures
  {
    int count = 0;
    std::chrono::steady_clock::time_point last;
  };

  QString m_file;
  // Passwords already verified, so the slow hash runs once and not on every page refresh.
  std::map<QString, QByteArray> m_verified;
  std::map<std::string, Failures> m_failures;
};
}  // namespace Relay
