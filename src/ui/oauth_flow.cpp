#include "oauth_flow.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
namespace portbridge::oauth {
namespace {
QString verifier() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-') +
         QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');
}
QString challenge(const QString &value) {
  return QString::fromLatin1(QUrl::toPercentEncoding(QString::fromLatin1(
      QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256)
          .toBase64(QByteArray::Base64UrlEncoding |
                    QByteArray::OmitTrailingEquals))));
}
} // namespace
Flow fromScheme(const QJsonObject &scheme, bool swagger) {
  Flow flow;
  const auto type = scheme.value("type").toString();
  if (type == "openIdConnect") {
    flow.kind = QStringLiteral("oidc");
    flow.issuer = scheme.value("openIdConnectUrl").toString();
    flow.pkce = true;
    return flow;
  }
  if (type != "oauth2")
    return flow;
  flow.kind = QStringLiteral("oauth2");
  if (swagger || (scheme.contains("flow") && !scheme.contains("flows"))) {
    const auto name = scheme.value("flow").toString();
    flow.authorizationUrl = scheme.value("authorizationUrl").toString();
    flow.tokenUrl = scheme.value("tokenUrl").toString();
    flow.scopes = scheme.value("scopes").toObject().keys();
    flow.pkce = name == "accessCode";
  } else {
    const auto flows = scheme.value("flows").toObject();
    const auto item = flows.value("authorizationCode").toObject();
    flow.authorizationUrl = item.value("authorizationUrl").toString();
    flow.tokenUrl = item.value("tokenUrl").toString();
    flow.refreshUrl = item.value("refreshUrl").toString();
    flow.scopes = item.value("scopes").toObject().keys();
    flow.pkce = true;
  }
  return flow;
}
QString validate(const Flow &flow) {
  if (flow.kind.isEmpty())
    return QStringLiteral("认证方案不是 OAuth2 或 OIDC。");
  if (flow.kind == "oidc" && !QUrl(flow.issuer).isValid())
    return QStringLiteral("OIDC issuer 地址无效。");
  if (flow.kind == "oauth2" && flow.tokenUrl.isEmpty() &&
      flow.authorizationUrl.isEmpty())
    return QStringLiteral("OAuth2 缺少授权或 token 地址。");
  for (const auto &url :
       {flow.authorizationUrl, flow.tokenUrl, flow.refreshUrl, flow.issuer})
    if (!url.isEmpty() &&
        (QUrl(url).scheme() != "https" && QUrl(url).scheme() != "http"))
      return QStringLiteral("OAuth/OIDC 地址必须使用 HTTP(S)。");
  return {};
}
Pending begin(const Flow &flow, const QString &redirectUri) {
  Pending pending;
  pending.flow = flow;
  pending.redirectUri = redirectUri;
  pending.state = verifier().left(32);
  pending.verifier = verifier();
  pending.challenge = challenge(pending.verifier);
  return pending;
}
QString authorizationUrl(const Pending &pending, const QString &clientId,
                         const QString &scope) {
  if (pending.flow.authorizationUrl.isEmpty() || clientId.isEmpty())
    return {};
  QUrl url(pending.flow.authorizationUrl);
  QUrlQuery query(url);
  for (const auto *name :
       {"response_type", "client_id", "redirect_uri", "state", "code_challenge",
        "code_challenge_method", "scope"})
    query.removeAllQueryItems(name);
  query.addQueryItem("response_type", "code");
  query.addQueryItem("client_id", clientId);
  query.addQueryItem("redirect_uri", pending.redirectUri);
  query.addQueryItem("state", pending.state);
  query.addQueryItem("code_challenge", pending.challenge);
  query.addQueryItem("code_challenge_method", "S256");
  if (!scope.isEmpty())
    query.addQueryItem("scope", scope);
  url.setQuery(query);
  return url.toString(QUrl::FullyEncoded);
}
QString validateTokenResponse(const QJsonObject &response, Token *token) {
  if (!token || response.value("access_token").toString().isEmpty())
    return QStringLiteral("token 响应缺少 access_token。");
  token->accessToken = response.value("access_token").toString();
  token->refreshToken = response.value("refresh_token").toString();
  token->tokenType = response.value("token_type").toString("Bearer");
  token->expiresAtMs =
      QDateTime::currentMSecsSinceEpoch() +
      qMax<qint64>(0, qint64(response.value("expires_in").toDouble() * 1000));
  token->extra = response;
  token->extra.remove("access_token");
  token->extra.remove("refresh_token");
  return {};
}
QJsonObject masked(const Token &token) {
  return {{"tokenType", token.tokenType},
          {"expiresAtMs", double(token.expiresAtMs)},
          {"hasAccessToken", !token.accessToken.isEmpty()},
          {"hasRefreshToken", !token.refreshToken.isEmpty()}};
}
} // namespace portbridge::oauth
