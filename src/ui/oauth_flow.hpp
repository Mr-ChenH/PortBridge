#pragma once
#include <QJsonObject>
#include <QString>
namespace portbridge::oauth {
struct Flow {
  QString kind;
  QString authorizationUrl, tokenUrl, refreshUrl, issuer;
  QStringList scopes;
  bool pkce = true;
};
struct Pending {
  QString state, verifier, challenge;
  Flow flow;
  QString redirectUri;
};
struct Token {
  QString accessToken, refreshToken, tokenType = QStringLiteral("Bearer");
  qint64 expiresAtMs = 0;
  QJsonObject extra;
};
Flow fromScheme(const QJsonObject &scheme, bool swagger = false);
QString validate(const Flow &flow);
Pending begin(const Flow &flow, const QString &redirectUri);
QString authorizationUrl(const Pending &pending, const QString &clientId,
                         const QString &scope = {});
QString validateTokenResponse(const QJsonObject &response, Token *token);
QJsonObject masked(const Token &token);
} // namespace portbridge::oauth
