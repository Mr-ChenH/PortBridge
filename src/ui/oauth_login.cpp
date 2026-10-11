#include "oauth_login.hpp"
#include "backend_api_dialog_style.hpp"
#include "design_widgets.hpp"
#include "protocol_debug_session.hpp"
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QFormLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <QVBoxLayout>
namespace portbridge {
namespace {
bool endpoint(const QString &text) {
  QUrl u(text, QUrl::StrictMode);
  return u.isValid() && !u.host().isEmpty() && u.userInfo().isEmpty() &&
         !u.hasFragment() &&
         (u.scheme() == "https" ||
          (u.scheme() == "http" &&
           (u.host() == "127.0.0.1" || u.host() == "localhost" ||
            u.host() == "::1")));
}
QByteArray form(const QList<QPair<QString, QString>> &pairs) {
  QByteArray out;
  for (const auto &p : pairs) {
    if (!out.isEmpty())
      out += '&';
    out += QUrl::toPercentEncoding(p.first) + '=' +
           QUrl::toPercentEncoding(p.second);
  }
  return out;
}
} // namespace
struct OAuthLoginSession::Impl {
  OAuthLoginSession *q;
  ProtocolDebugSession *activity;
  QNetworkAccessManager manager;
  QNetworkReply *reply = nullptr;
  QTcpServer listener;
  QTimer deadline;
  oauth::Pending pending;
  oauth::Token credentials;
  oauth::Flow flow, credentialFlow;
  QJsonObject context, credentialContext;
  QString credentialClient;
  QString client, scope, sequence, authorization, discoveryUrl;
  bool active = false;
  quint64 generation = 0;
  explicit Impl(OAuthLoginSession *owner, ProtocolDebugSession *session)
      : q(owner), activity(session) {
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, q,
                     [this] { finish(QStringLiteral("认证活动超时。")); });
    QObject::connect(activity, &ProtocolDebugSession::changed, q, [this] {
      if (active && activity->sequenceId() != sequence)
        finish(QStringLiteral("认证活动已由主窗口取消。"));
    });
    QObject::connect(&listener, &QTcpServer::newConnection, q, [this] {
      while (listener.hasPendingConnections()) {
        auto *socket = listener.nextPendingConnection();
        if (q->findChildren<QTcpSocket *>().size() >= 8) {
          socket->abort();
          socket->deleteLater();
          continue;
        }
        socket->setParent(q);
        socket->setReadBufferSize(8193);
        const auto token = generation;
        auto bytes = std::make_shared<QByteArray>();
        QObject::connect(socket, &QTcpSocket::disconnected, socket,
                         &QObject::deleteLater);
        QTimer::singleShot(5000, socket, [socket] {
          socket->abort();
          socket->deleteLater();
        });
        QObject::connect(
            socket, &QTcpSocket::readyRead, q, [this, socket, token, bytes] {
              if (!active || generation != token) {
                socket->abort();
                return;
              }
              *bytes += socket->read(8193 - bytes->size());
              if (bytes->size() > 8192) {
                socket->abort();
                return;
              }
              if (!bytes->contains("\r\n\r\n"))
                return;
              socket->disconnect(q);
              const auto line = bytes->split('\n').first().trimmed().split(' ');
              const QUrl url(line.value(1));
              const QUrlQuery params(url);
              const bool valid =
                  line.size() == 3 && line[0] == "GET" &&
                  url.path() == "/oauth/callback" &&
                  params.allQueryItemValues("state").size() == 1 &&
                  params.queryItemValue("state", QUrl::FullyDecoded) ==
                      pending.state &&
                  params.allQueryItemValues("code").size() == 1 &&
                  !params.queryItemValue("code").isEmpty();
              socket->write(
                  valid
                      ? "HTTP/1.1 200 OK\r\nContent-Type: text/plain; "
                        "charset=utf-8\r\nConnection: close\r\n\r\nPortBridge: "
                        "authorization received. You may close this window."
                      : "HTTP/1.1 400 Bad Request\r\nConnection: "
                        "close\r\n\r\nInvalid callback.");
              socket->disconnectFromHost();
              if (!valid)
                return;
              listener.close();
              const auto code =
                  params.queryItemValue("code", QUrl::FullyDecoded);
              exchange(form({{"grant_type", "authorization_code"},
                             {"code", code},
                             {"redirect_uri", pending.redirectUri},
                             {"client_id", client},
                             {"code_verifier", pending.verifier}}),
                       false);
            });
      }
    });
  }
  void clearCredentials() {
    credentials = {};
    credentialFlow = {};
    credentialContext = {};
    credentialClient.clear();
  }
  bool credentialsMatch() const {
    return credentialClient == client && credentialContext == context &&
           credentialFlow.kind == flow.kind &&
           QUrl(credentialFlow.issuer) == QUrl(flow.issuer) &&
           QUrl(credentialFlow.authorizationUrl) ==
               QUrl(flow.authorizationUrl) &&
           QUrl(credentialFlow.tokenUrl) == QUrl(flow.tokenUrl) &&
           QUrl(credentialFlow.refreshUrl) == QUrl(flow.refreshUrl);
  }
  bool reserve(QString *error) {
    if (error)
      error->clear();
    if (active) {
      if (error)
        *error = QStringLiteral("已有认证活动。");
      return false;
    }
    if (!activity->contextError({{"httpProjectContext", context}}).isEmpty()) {
      if (error)
        *error = QStringLiteral("认证项目上下文已变化。");
      return false;
    }
    sequence = "oauth-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!activity->acquireActivity(sequence, context, error))
      return false;
    active = true;
    ++generation;
    deadline.start(120000);
    return true;
  }
  void finish(const QString &error, bool notify = true) {
    if (!active)
      return;
    active = false;
    ++generation;
    deadline.stop();
    listener.close();
    if (reply) {
      auto *r = reply;
      reply = nullptr;
      r->disconnect(q);
      r->abort();
      r->deleteLater();
    }
    activity->releaseSequence(sequence);
    sequence.clear();
    pending.verifier.clear();
    pending.state.clear();
    if (notify)
      emit q->finished(error);
  }
  void request(const QString &url, const QByteArray &body, bool discovery,
               bool refreshing = false) {
    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                     QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                     QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                     QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(10000);
    req.setRawHeader("Accept", "application/json");
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  "application/x-www-form-urlencoded");
    reply = discovery ? manager.get(req) : manager.post(req, body);
    reply->setReadBufferSize(262145);
    const auto token = generation;
    auto *r = reply;
    auto bytes = std::make_shared<QByteArray>();
    QObject::connect(r, &QNetworkReply::readyRead, q, [this, r, token, bytes] {
      if (!active || token != generation || reply != r)
        return;
      *bytes += r->read(262145 - bytes->size());
      if (bytes->size() > 262144)
        finish(QStringLiteral("认证响应超过256KiB。"));
    });
    QObject::connect(
        r, &QNetworkReply::finished, q,
        [this, r, token, bytes, discovery, refreshing] {
          if (!active || token != generation || reply != r)
            return;
          reply = nullptr;
          *bytes += r->read(262145 - bytes->size());
          r->deleteLater();
          if (!activity->contextError({{"httpProjectContext", context}})
                   .isEmpty()) {
            finish(QStringLiteral("认证期间项目/环境变化，结果未应用。"));
            return;
          }
          const int code =
              r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
          if (r->error() != QNetworkReply::NoError || code < 200 ||
              code >= 300) {
            finish(QStringLiteral("认证 HTTP 请求失败（%1）；不跟随重定向。")
                       .arg(code));
            return;
          }
          QJsonParseError parse;
          const auto json = QJsonDocument::fromJson(*bytes, &parse);
          if (bytes->size() > 262144 ||
              parse.error != QJsonParseError::NoError || !json.isObject()) {
            finish(QStringLiteral("认证响应不是有效且有界的 JSON 对象。"));
            return;
          }
          const auto obj = json.object();
          if (discovery) {
            const auto issuer = obj.value("issuer").toString();
            QUrl expected(issuer);
            auto path = expected.path();
            if (path.endsWith('/'))
              path.chop(1);
            expected.setPath(path + "/.well-known/openid-configuration");
            if (!endpoint(issuer) || expected != QUrl(discoveryUrl) ||
                !endpoint(obj.value("authorization_endpoint").toString()) ||
                !endpoint(obj.value("token_endpoint").toString())) {
              finish(
                  QStringLiteral("OIDC issuer 与发现地址不匹配或端点无效。"));
              return;
            }
            flow = {};
            flow.kind = "oidc";
            flow.issuer = issuer;
            flow.authorizationUrl =
                obj.value("authorization_endpoint").toString();
            flow.tokenUrl = obj.value("token_endpoint").toString();
            flow.pkce = true;
            finish({});
            emit q->discovered();
            return;
          }
          oauth::Token candidate;
          const auto why = oauth::validateTokenResponse(obj, &candidate);
          if (!why.isEmpty()) {
            finish(why);
            return;
          }
          if (candidate.tokenType.compare("Bearer", Qt::CaseInsensitive) != 0 ||
              candidate.accessToken.size() > 8192 ||
              candidate.refreshToken.size() > 8192 ||
              candidate.accessToken.contains(
                  QRegularExpression("[\\r\\n\\x00]"))) {
            finish(QStringLiteral("认证 token 类型或容量无效。"));
            return;
          }
          if (refreshing && candidate.refreshToken.isEmpty())
            candidate.refreshToken = credentials.refreshToken;
          candidate.extra = {};
          credentials = std::move(candidate);
          credentialFlow = flow;
          credentialContext = context;
          credentialClient = client;
          finish({});
        });
  }
  void exchange(const QByteArray &body, bool refreshing) {
    request(refreshing && !flow.refreshUrl.isEmpty() ? flow.refreshUrl
                                                     : flow.tokenUrl,
            body, false, refreshing);
  }
};
OAuthLoginSession::OAuthLoginSession(ProtocolDebugSession *activity, QObject *p)
    : QObject(p), d(std::make_unique<Impl>(this, activity)) {}
OAuthLoginSession::~OAuthLoginSession() { d->finish({}, false); }
bool OAuthLoginSession::discover(const QString &url, const QJsonObject &context,
                                 QString *error) {
  if (!endpoint(url)) {
    if (error)
      *error = QStringLiteral("发现地址须为 HTTPS 或本机 HTTP。");
    return false;
  }
  if (d->active) {
    if (error)
      *error = QStringLiteral("已有认证活动。");
    return false;
  }
  d->context = context;
  if (!d->reserve(error))
    return false;
  d->clearCredentials();
  d->flow = {};
  d->client.clear();
  d->authorization.clear();
  d->discoveryUrl = url;
  d->request(url, {}, true);
  return true;
}
bool OAuthLoginSession::authorize(oauth::Flow flow, const QString &clientId,
                                  const QString &scope,
                                  const QJsonObject &context, bool openBrowser,
                                  QString *error) {
  if (!endpoint(flow.authorizationUrl) || !endpoint(flow.tokenUrl) ||
      (!flow.refreshUrl.isEmpty() && !endpoint(flow.refreshUrl)) ||
      (!flow.issuer.isEmpty() && !endpoint(flow.issuer)) ||
      clientId.isEmpty() || clientId.size() > 1024 || scope.size() > 4096) {
    if (error)
      *error = QStringLiteral("授权端点、token 端点或 client ID 无效。");
    return false;
  }
  if (d->active) {
    if (error)
      *error = QStringLiteral("已有认证活动。");
    return false;
  }
  d->context = context;
  if (!d->reserve(error))
    return false;
  // A new authorization attempt never falls back to a previous grant, even
  // when opening the browser or exchanging the new code fails or is cancelled.
  d->clearCredentials();
  d->authorization.clear();
  if (!d->listener.listen(QHostAddress::LocalHost, 0)) {
    d->finish(QStringLiteral("无法创建本机认证回调。"));
    return false;
  }
  d->flow = flow;
  d->client = clientId;
  d->scope = scope;
  d->pending =
      oauth::begin(flow, QStringLiteral("http://127.0.0.1:%1/oauth/callback")
                             .arg(d->listener.serverPort()));
  d->authorization = oauth::authorizationUrl(d->pending, clientId, scope);
  if (openBrowser && !QDesktopServices::openUrl(QUrl(d->authorization))) {
    d->finish(QStringLiteral("无法打开系统浏览器。"));
    return false;
  }
  return true;
}
bool OAuthLoginSession::refresh(QString *error) {
  if (d->credentials.refreshToken.isEmpty() || !d->credentialsMatch() ||
      !endpoint(d->flow.tokenUrl) ||
      (!d->flow.refreshUrl.isEmpty() && !endpoint(d->flow.refreshUrl))) {
    if (error)
      *error = QStringLiteral("没有可刷新 token。");
    return false;
  }
  if (!d->reserve(error))
    return false;
  d->exchange(form({{"grant_type", "refresh_token"},
                    {"refresh_token", d->credentials.refreshToken},
                    {"client_id", d->client}}),
              true);
  return true;
}
void OAuthLoginSession::clearCredentials() {
  d->finish(QStringLiteral("认证配置已变化，旧凭据已清除。"));
  d->clearCredentials();
}
void OAuthLoginSession::cancel() { d->finish(QStringLiteral("认证已取消。")); }
bool OAuthLoginSession::busy() const { return d->active; }
QString OAuthLoginSession::callbackUrl() const {
  return d->pending.redirectUri;
}
QString OAuthLoginSession::authorizationUrl() const { return d->authorization; }
oauth::Flow OAuthLoginSession::discoveredFlow() const { return d->flow; }
const oauth::Token &OAuthLoginSession::token() const { return d->credentials; }
void showOAuthLogin(QWidget *parent, ProtocolDebugSession *activity,
                    const QJsonObject &scheme, const QJsonObject &context,
                    const std::function<void(const QString &)> &apply) {
  QDialog dialog(parent);
  dialog.setObjectName("oauthLoginDialog");
  dialog.setWindowTitle(QStringLiteral("OAuth / OIDC 授权"));
  styleBackendDialog(&dialog, parent);
  auto *layout = new QVBoxLayout(&dialog);
  auto *fields = new QFormLayout;
  auto initial = oauth::fromScheme(scheme);
  auto *issuer = new QLineEdit(initial.issuer),
       *authorization = new QLineEdit(initial.authorizationUrl),
       *token = new QLineEdit(initial.tokenUrl),
       *refreshUrl = new QLineEdit(initial.refreshUrl), *client = new QLineEdit,
       *scope = new QLineEdit(initial.scopes.join(' '));
  issuer->setObjectName("oauthDiscoveryUrl");
  authorization->setObjectName("oauthAuthorizationUrl");
  token->setObjectName("oauthTokenUrl");
  refreshUrl->setObjectName("oauthRefreshUrl");
  client->setObjectName("oauthClientId");
  scope->setObjectName("oauthScope");
  fields->addRow(QStringLiteral("OIDC 发现 URL"), issuer);
  fields->addRow(QStringLiteral("授权地址"), authorization);
  fields->addRow(QStringLiteral("Token 地址"), token);
  fields->addRow(QStringLiteral("刷新地址（空则使用 Token 地址）"), refreshUrl);
  fields->addRow("Client ID", client);
  fields->addRow("Scope", scope);
  layout->addLayout(fields);
  auto *notice = new QLabel(QStringLiteral(
      "公有客户端授权码 + PKCE "
      "S256。点击登录打开系统浏览器；回调仅监听本机随机端口。Token "
      "留在本次窗口内；应用后作为当前请求 Bearer 凭据。OIDC 使用发现端点获取 "
      "API access token，不将 ID token 声明作为已验证身份。"));
  notice->setWordWrap(true);
  layout->addWidget(notice);
  auto *status = new QLabel;
  status->setWordWrap(true);
  status->setTextFormat(Qt::PlainText);
  status->setObjectName("oauthStatus");
  layout->addWidget(status);
  auto *buttons = new QHBoxLayout;
  auto *discover = new QPushButton(QStringLiteral("读取发现配置")),
       *login = new QPushButton(QStringLiteral("浏览器登录")),
       *refresh = new QPushButton(QStringLiteral("刷新 Token")),
       *use = new QPushButton(QStringLiteral("应用 Bearer Token")),
       *cancel = new QPushButton(QStringLiteral("取消活动"));
  login->setObjectName("oauthLogin");
  use->setObjectName("oauthApply");
  refresh->setObjectName("oauthRefresh");
  for (auto *b : {discover, login, refresh, use, cancel})
    buttons->addWidget(b);
  layout->addLayout(buttons);
  OAuthLoginSession session(activity, &dialog);
  auto controls = [&] {
    const bool busy = session.busy();
    for (auto *field :
         {issuer, authorization, token, refreshUrl, client, scope})
      field->setEnabled(!busy);
    discover->setEnabled(!busy);
    login->setEnabled(!busy);
    refresh->setEnabled(!busy && !session.token().refreshToken.isEmpty());
    use->setEnabled(!busy && !session.token().accessToken.isEmpty());
  };
  for (auto *field : {issuer, authorization, token, refreshUrl, client, scope})
    QObject::connect(field, &QLineEdit::textChanged, &dialog, [&] {
      session.clearCredentials();
      controls();
    });
  controls();
  QObject::connect(discover, &QPushButton::clicked, &dialog, [&] {
    QString why;
    if (!session.discover(issuer->text(), context, &why))
      status->setText(why);
    else
      status->setText(QStringLiteral("正在读取发现配置…"));
    controls();
  });
  QObject::connect(&session, &OAuthLoginSession::discovered, &dialog, [&] {
    const auto flow = session.discoveredFlow();
    authorization->setText(flow.authorizationUrl);
    token->setText(flow.tokenUrl);
    refreshUrl->setText(flow.refreshUrl);
    status->setText(QStringLiteral("发现配置已读取；核对端点后点击登录。"));
  });
  QObject::connect(login, &QPushButton::clicked, &dialog, [&] {
    auto flow = session.discoveredFlow();
    if (flow.kind.isEmpty())
      flow = initial;
    if (flow.kind.isEmpty())
      flow.kind = "oauth2";
    flow.authorizationUrl = authorization->text();
    flow.tokenUrl = token->text();
    flow.refreshUrl = refreshUrl->text();
    QString why;
    if (!session.authorize(flow, client->text(), scope->text(), context, true,
                           &why))
      status->setText(why);
    else
      status->setText(QStringLiteral("等待浏览器授权，回调地址：") +
                      session.callbackUrl());
    controls();
  });
  QObject::connect(refresh, &QPushButton::clicked, &dialog, [&] {
    QString why;
    if (!session.refresh(&why))
      status->setText(why);
    controls();
  });
  QObject::connect(cancel, &QPushButton::clicked, &session,
                   &OAuthLoginSession::cancel);
  QObject::connect(
      &session, &OAuthLoginSession::finished, &dialog,
      [&](const QString &error) {
        controls();
        status->setText(
            error.isEmpty()
                ? QStringLiteral("认证活动完成；Token 不显示在日志中。")
                : error);
      });
  QObject::connect(use, &QPushButton::clicked, &dialog, [&] {
    if (session.busy() || session.token().accessToken.isEmpty() ||
        !activity->contextError({{"httpProjectContext", context}}).isEmpty())
      return;
    apply(session.token().accessToken);
    dialog.accept();
  });
  dialog.resize(900, 460);
  dialog.exec();
  session.cancel();
}
} // namespace portbridge
