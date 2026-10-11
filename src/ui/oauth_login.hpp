#pragma once
#include "oauth_flow.hpp"
#include <QObject>
#include <functional>
#include <memory>
class QWidget;
namespace portbridge {
class ProtocolDebugSession;
class OAuthLoginSession final : public QObject {
  Q_OBJECT
public:
  explicit OAuthLoginSession(ProtocolDebugSession *activity,
                             QObject *parent = nullptr);
  ~OAuthLoginSession() override;
  bool discover(const QString &url, const QJsonObject &context,
                QString *error = nullptr);
  bool authorize(oauth::Flow flow, const QString &clientId,
                 const QString &scope, const QJsonObject &context,
                 bool openBrowser = true, QString *error = nullptr);
  bool refresh(QString *error = nullptr);
  void clearCredentials();
  void cancel();
  bool busy() const;
  QString callbackUrl() const;
  QString authorizationUrl() const;
  oauth::Flow discoveredFlow() const;
  const oauth::Token &token() const;
signals:
  void finished(const QString &error);
  void discovered();

private:
  struct Impl;
  std::unique_ptr<Impl> d;
};
void showOAuthLogin(QWidget *parent, ProtocolDebugSession *activity,
                    const QJsonObject &scheme, const QJsonObject &context,
                    const std::function<void(const QString &)> &apply);
} // namespace portbridge
