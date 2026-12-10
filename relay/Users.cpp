// SPDX-License-Identifier: GPL-2.0-or-later
#include "DolphinRelay/Users.h"

#include <algorithm>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QSaveFile>

namespace Relay
{
constexpr int ROUNDS = 100000;
constexpr int MAX_FAILURES = 5;
constexpr auto LOCK_TIME = std::chrono::minutes{10};

// PBKDF2 with HMAC-SHA256, one block.
static QByteArray Hash(const QByteArray& password, const QByteArray& salt)
{
  QMessageAuthenticationCode code(QCryptographicHash::Sha256, password);
  code.addData(salt + QByteArray("\0\0\0\1", 4));
  QByteArray step = code.result();
  QByteArray result = step;
  for (int i = 1; i < ROUNDS; ++i)
  {
    code.reset();
    code.addData(step);
    step = code.result();
    for (qsizetype j = 0; j < result.size(); ++j)
      result[j] = static_cast<char>(result[j] ^ step[j]);
  }
  return result;
}

static bool Equal(const QByteArray& a, const QByteArray& b)
{
  if (a.size() != b.size())
    return false;
  int difference = 0;
  for (qsizetype i = 0; i < a.size(); ++i)
    difference |= a[i] ^ b[i];
  return difference == 0;
}

Users::Users(QString file) : m_file(std::move(file))
{
}

// Read from disk every time, so changes (also from --set-admin) count immediately.
QJsonObject Users::Load() const
{
  QFile file(m_file);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  return QJsonDocument::fromJson(file.readAll()).object();
}

QString Users::Save(const QJsonObject& users) const
{
  QDir().mkpath(QFileInfo(m_file).absolutePath());
  QSaveFile file(m_file);
  if (!file.open(QIODevice::WriteOnly))
    return QStringLiteral("The user list could not be saved.");
  file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  file.write(QJsonDocument(users).toJson());
  if (!file.commit())
    return QStringLiteral("The user list could not be saved.");
  return {};
}

Users::Result Users::Check(const std::string& authorization, const std::string& address,
                           QString* name, bool* admin)
{
  const auto now = std::chrono::steady_clock::now();
  std::erase_if(m_failures, [now](const auto& f) { return now - f.second.last > LOCK_TIME; });
  if (const auto it = m_failures.find(address);
      it != m_failures.end() && it->second.count >= MAX_FAILURES)
  {
    return Result::LockedOut;
  }

  // A browser's first request carries no password; that is not a failed attempt.
  if (authorization.rfind("Basic ", 0) != 0)
    return Result::Denied;
  const QString pair = QString::fromUtf8(
      QByteArray::fromBase64(QByteArray::fromStdString(authorization.substr(6))));
  const qsizetype colon = pair.indexOf(u':');
  const QString given_name = pair.left(colon).toLower();
  const QByteArray password = pair.mid(colon + 1).toUtf8();

  const QJsonObject users = Load();
  const auto user = colon < 0 ? users.end() : users.find(given_name);
  if (user != users.end())
  {
    const QJsonObject entry = user->toObject();
    const QByteArray stored =
        QByteArray::fromHex(entry[QStringLiteral("hash")].toString().toLatin1());
    const QByteArray salt =
        QByteArray::fromHex(entry[QStringLiteral("salt")].toString().toLatin1());
    const QByteArray quick =
        QCryptographicHash::hash(salt + password, QCryptographicHash::Sha256);
    const auto cached = m_verified.find(given_name);
    bool ok = cached != m_verified.end() && Equal(cached->second, quick);
    if (!ok && Equal(Hash(password, salt), stored))
    {
      m_verified[given_name] = quick;
      ok = true;
    }
    if (ok)
    {
      m_failures.erase(address);
      *name = entry[QStringLiteral("name")].toString();
      *admin = entry[QStringLiteral("admin")].toBool();
      return Result::Ok;
    }
  }

  if (m_failures.size() > 10000)
    m_failures.clear();
  Failures& failures = m_failures[address];
  failures.count++;
  failures.last = now;
  return Result::Denied;
}

QString Users::Set(const QString& name, const QString& password, bool admin)
{
  const bool plain = !name.isEmpty() && name.size() <= 24 &&
                     std::all_of(name.begin(), name.end(), [](QChar c) {
                       return c.unicode() < 128 && (c.isLetterOrNumber() || c == u'_' ||
                                                    c == u'-' || c == u'.');
                     });
  if (!plain)
    return QStringLiteral("A user name is 1 to 24 letters and digits.");
  if (password.size() < MIN_PASSWORD)
    return QStringLiteral("The password needs at least %1 characters.").arg(MIN_PASSWORD);

  QJsonObject users = Load();
  const QString key = name.toLower();
  if (admin)
  {
    for (const QString& other : users.keys())
    {
      if (users[other].toObject()[QStringLiteral("admin")].toBool())
        users.remove(other);
    }
  }
  else if (users[key].toObject()[QStringLiteral("admin")].toBool())
  {
    return QStringLiteral("That is the administrator's name.");
  }

  QByteArray salt(16, '\0');
  for (char& c : salt)
    c = static_cast<char>(QRandomGenerator::system()->bounded(256));
  QJsonObject entry;
  entry[QStringLiteral("name")] = name;
  entry[QStringLiteral("admin")] = admin;
  entry[QStringLiteral("salt")] = QString::fromLatin1(salt.toHex());
  entry[QStringLiteral("hash")] = QString::fromLatin1(Hash(password.toUtf8(), salt).toHex());
  users[key] = entry;
  m_verified.erase(key);
  return Save(users);
}

QString Users::SetAdmin(const QString& name, const QString& password)
{
  return Set(name, password, true);
}

QString Users::SetPlayer(const QString& name, const QString& password)
{
  return Set(name, password, false);
}

QString Users::ChangePassword(const QString& name, const QString& old_password,
                              const QString& new_password)
{
  if (new_password.size() < MIN_PASSWORD)
    return QStringLiteral("The password needs at least %1 characters.").arg(MIN_PASSWORD);

  QJsonObject users = Load();
  const QString key = name.toLower();
  if (!users.contains(key))
    return QStringLiteral("There is no such user.");

  QJsonObject entry = users[key].toObject();
  const QByteArray stored =
      QByteArray::fromHex(entry[QStringLiteral("hash")].toString().toLatin1());
  const QByteArray salt =
      QByteArray::fromHex(entry[QStringLiteral("salt")].toString().toLatin1());
  if (!Equal(Hash(old_password.toUtf8(), salt), stored))
    return QStringLiteral("Current password is incorrect.");

  QByteArray new_salt(16, '\0');
  for (char& c : new_salt)
    c = static_cast<char>(QRandomGenerator::system()->bounded(256));
  entry[QStringLiteral("salt")] = QString::fromLatin1(new_salt.toHex());
  entry[QStringLiteral("hash")] =
      QString::fromLatin1(Hash(new_password.toUtf8(), new_salt).toHex());
  users[key] = entry;
  m_verified.erase(key);
  return Save(users);
}

QString Users::Remove(const QString& name)
{
  QJsonObject users = Load();
  const QString key = name.toLower();
  if (!users.contains(key))
    return QStringLiteral("There is no such user.");
  if (users[key].toObject()[QStringLiteral("admin")].toBool())
    return QStringLiteral("The administrator cannot be removed here.");
  users.remove(key);
  m_verified.erase(key);
  return Save(users);
}

QStringList Users::Players() const
{
  QStringList names;
  for (const auto& value : Load())
  {
    const QJsonObject entry = value.toObject();
    if (!entry[QStringLiteral("admin")].toBool())
      names.append(entry[QStringLiteral("name")].toString());
  }
  return names;
}
}  // namespace Relay
