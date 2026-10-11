#include "backend_api_discovery.hpp"
#include "background_worker.hpp"
#include "http_template_preview.hpp"
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTimer>
#include <QUuid>
#include <atomic>
#include <mutex>
namespace portbridge {
namespace {
struct Parsed {
  openapi::Document document;
  QJsonArray groups;
  QString error;
  QByteArray input;
};
struct Publication {
  std::mutex mutex;
  bool ready = false;
  quint64 generation = 0;
  Parsed result;
};
QString origin(const QString &value) {
  QUrl u(value);
  return u.scheme() + "://" + u.host().toLower() + ':' +
         QString::number(u.port(u.scheme() == "https" ? 443 : 80));
}
Parsed parseInput(const QByteArray &bytes, const QString &source,
                  const openapi::ExternalDocuments &external = {}) {
  Parsed p;
  // Only small JSON configuration documents are allowed to point at
  // definitions.
  if (bytes.size() <= 256 * 1024) {
    const auto j = QJsonDocument::fromJson(bytes);
    QJsonArray candidates;
    if (j.isArray())
      candidates = j.array();
    else if (j.isObject() && !j.object().contains("openapi") &&
             !j.object().contains("swagger")) {
      const auto obj = j.object();
      if (obj.value("urls").isArray())
        candidates = obj.value("urls").toArray();
      else if (obj.value("url").isString())
        candidates.append(QJsonObject{{"name", QStringLiteral("默认文档")},
                                      {"url", obj.value("url")}});
    }
    if (!candidates.isEmpty()) {
      if (candidates.size() > 64) {
        p.error = QStringLiteral("文档分组超过64个。");
        return p;
      }
      QSet<QString> seen;
      for (const auto &v : candidates) {
        const auto o = v.toObject();
        const auto raw =
            o.value("url").toString(o.value("location").toString());
        const QUrl u = QUrl(source).resolved(QUrl(raw, QUrl::StrictMode));
        const auto resolved = u.toString(QUrl::FullyEncoded);
        const auto error = ProtocolDebugSession::validate(
            {{"url", resolved}, {"method", "GET"}},
            ProtocolDebugSession::Mode::Http);
        if (raw.isEmpty() || !error.isEmpty()) {
          p.error = QStringLiteral("分组定义地址无效。");
          p.groups = {};
          return p;
        }
        if (!seen.contains(resolved)) {
          seen.insert(resolved);
          p.groups.append(QJsonObject{
              {"name",
               o.value("name")
                   .toString(QStringLiteral("文档 %1").arg(p.groups.size() + 1))
                   .left(128)},
              {"url", resolved},
              {"source", source}});
        }
      }
      return p;
    }
  }
  p.document = openapi::parse(bytes, source, external);
  p.input = bytes;
  p.error = p.document.error;
  return p;
}
} // namespace
struct BackendApiDiscovery::Impl {
  BackendApiDiscovery *q;
  ProtocolDebugSession *session;
  detail::BackgroundWorker worker;
  std::shared_ptr<Publication> publication = std::make_shared<Publication>();
  QTimer poll, deadline;
  QElapsedTimer elapsed;
  quint64 generation = 0;
  bool active = false, waiting = false, parsing = false, network = false;
  QString message, sequence, source, authOrigin;
  QStringList urls;
  int index = 0;
  qsizetype received = 0;
  QJsonObject access, context;
  openapi::Document document;
  QJsonArray groups;
  BackendApiExternalRefs refs;
  ExternalReferencePolicy refsPolicy;
  bool refsEnabled = false, bundled = false;
  Impl(BackendApiDiscovery *owner, ProtocolDebugSession *s)
      : q(owner), session(s) {
    QObject::connect(&refs, &BackendApiExternalRefs::finished, q,
                     [this](const QString &error) {
                       if (!active)
                         return;
                       if (!contextValid()) {
                         finish(QStringLiteral("引用获取期间项目上下文变化。"));
                         return;
                       }
                       if (!error.isEmpty()) {
                         finish(error);
                         return;
                       }
                       bundled = true;
                       parse(refs.rootBytes(), source, {}, refs.documents());
                     });
    QObject::connect(&refs, &BackendApiExternalRefs::changed, q, [this] {
      if (active) {
        message = refs.status();
        emit q->changed();
      }
    });
    poll.setInterval(20);
    QObject::connect(&poll, &QTimer::timeout, q, [this] {
      Parsed result;
      quint64 resultGeneration = 0;
      bool ready = false;
      {
        std::lock_guard<std::mutex> lock(publication->mutex);
        if (publication->ready) {
          ready = true;
          result = std::move(publication->result);
          resultGeneration = publication->generation;
          publication->ready = false;
        }
      }
      if (!ready || !active || resultGeneration != generation)
        return;
      parsing = false;
      if (!contextValid()) {
        finish(QStringLiteral("项目/环境上下文已变更，本次定义结果未应用。"));
        return;
      }
      if (refsEnabled && !bundled && result.groups.isEmpty() &&
          !result.input.isEmpty()) {
        QString why;
        if (!refs.startBundle(result.input, source, refsPolicy, &why))
          finish(why);
        return;
      }
      if (!result.error.isEmpty()) {
        if (index < urls.size()) {
          message = result.error;
          next();
          return;
        }
        finish(result.error);
        return;
      }
      document = std::move(result.document);
      groups = std::move(result.groups);
      message = groups.isEmpty()
                    ? QStringLiteral("定义已读取：%1 · %2 · %3 个接口")
                          .arg(document.title, document.version)
                          .arg(document.operations.size())
                    : QStringLiteral("发现 %1 个文档分组；选择后点击读取分组。")
                          .arg(groups.size());
      finish({});
    });
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, q, [this] {
      if (active)
        finish(QStringLiteral("获取超过30秒总预算，已取消。"));
    });
    QObject::connect(session, &ProtocolDebugSession::changed, q, [this] {
      if (active && network && session->sequenceId() != sequence) {
        finish(QStringLiteral("文档获取已被其他活动结束，结果未应用。"));
        return;
      }
      if (!active || !waiting ||
          session->phase() != ProtocolDebugSession::Phase::Idle)
        return;
      waiting = false;
      if (session->sequenceId() != sequence) {
        finish(QStringLiteral("文档获取已取消或被其他活动结束。"));
        return;
      }
      if (!contextValid()) {
        finish(QStringLiteral("项目/环境上下文已变更，结果未应用。"));
        return;
      }
      const auto response = session->latestResponse();
      const auto code = response.value("status").toInt();
      if (!session->lastError().isEmpty()) {
        const auto e = session->lastError();
        session->clearHistory();
        if (index < urls.size()) {
          message = e;
          next();
        } else
          finish(e);
        return;
      }
      if (code == 401 || code == 403) {
        finish(code == 401
                   ? QStringLiteral(
                         "HTTP 401：接口文档需要认证。请配置文档访问设置。")
                   : QStringLiteral("HTTP 403：当前账号无权读取接口文档。"));
        return;
      }
      if (code >= 300 && code < 400) {
        const auto location =
            response.value("headers").toObject().value("location").toString();
        finish(QStringLiteral("HTTP %1：定义已重定向，请核对地址后重新获取：%2")
                   .arg(code)
                   .arg(httpTemplate::safeUrl(
                       QUrl(source).resolved(QUrl(location)).toString(), {})));
        return;
      }
      if (code < 200 || code >= 300) {
        session->clearHistory();
        message =
            QStringLiteral("HTTP %1：未找到可读取定义；可配置自定义入口。")
                .arg(code);
        if (index < urls.size())
          next();
        else
          finish(message);
        return;
      }
      QByteArray bytes = QByteArray::fromBase64(
          response.value("bodyBase64").toString().toLatin1());
      received += bytes.size();
      session->clearHistory();
      if (received > 16 * 1024 * 1024) {
        finish(QStringLiteral("累计读取定义超过16MiB预算。"));
        return;
      }
      if (bytes.trimmed().startsWith('<')) {
        message = QStringLiteral(
            "HTTP 200 返回网页而非 JSON/YAML 定义；请填写接口定义地址。");
        if (index < urls.size())
          next();
        else
          finish(message);
        return;
      }
      parse(bytes, source, {});
    });
  }
  bool contextValid() const {
    return (!network || session->sequenceId() == sequence) &&
           session->contextError({{"httpProjectContext", context}}).isEmpty();
  }
  void finish(const QString &error) {
    if (!active)
      return;
    active = false;
    refs.cancel();
    waiting = false;
    parsing = false;
    poll.stop();
    deadline.stop();
    if (!error.isEmpty())
      message = error;
    if (network && session->sequenceId() == sequence) {
      session->cancel();
      session->clearIdleRequest();
    } else if (network && !session->active() &&
               session->requestSnapshot().value("httpSequenceId").toString() ==
                   sequence) {
      session->clearIdleRequest();
    }
    access = {};
    sequence.clear();
    emit q->changed();
    emit q->finished(error);
  }
  void parse(QByteArray bytes, QString address, QString file,
             openapi::ExternalDocuments external = {}) {
    parsing = true;
    message = QStringLiteral("正在解析接口定义…");
    emit q->changed();
    const auto slot = publication;
    const auto token = generation;
    if (!worker.submit([slot, token, bytes = std::move(bytes),
                        address = std::move(address), file = std::move(file),
                        external = std::move(external)]() mutable {
          Parsed result;
          if (!file.isEmpty()) {
            QFile input(file);
            if (!input.open(QIODevice::ReadOnly) ||
                input.size() > openapi::DocumentLimit)
              result.error = QStringLiteral("文件无法读取或超过8MiB。");
            else
              bytes = input.read(openapi::DocumentLimit + 1);
          }
          if (result.error.isEmpty())
            result = parseInput(bytes, address, external);
          std::lock_guard<std::mutex> lock(slot->mutex);
          slot->result = std::move(result);
          slot->generation = token;
          slot->ready = true;
        }))
      finish(QStringLiteral("解析任务尚未释放，请稍后重试。"));
  }
  void next() {
    if (!active || index >= urls.size())
      return;
    if (elapsed.elapsed() >= 30000) {
      finish(QStringLiteral("获取超时。"));
      return;
    }
    source = urls[index++];
    bundled = false;
    message = QStringLiteral("获取文档 %1/%2：%3")
                  .arg(index)
                  .arg(urls.size())
                  .arg(httpTemplate::safeUrl(source, {}));
    emit q->changed();
    auto parameters = access;
    if (origin(source) != authOrigin)
      parameters["headers"] = QJsonObject{
          {"Accept",
           "application/json, application/yaml, text/yaml, */*;q=0.5"}};
    parameters["url"] = source;
    parameters["method"] = "GET";
    parameters["maxResponseBytes"] = openapi::DocumentLimit;
    parameters["httpSequenceId"] = sequence;
    parameters["httpProjectContext"] = context;
    const int timeout =
        std::min({10000, parameters.value("timeoutMs").toInt(10000),
                  30000 - int(elapsed.elapsed())});
    parameters["timeoutMs"] = std::max(1, timeout);
    parameters["connectTimeoutMs"] = std::min(5000, timeout);
    QString why;
    waiting = true;
    if (!session->start(parameters, &why)) {
      waiting = false;
      finish(why);
    }
  }
};
BackendApiDiscovery::BackendApiDiscovery(ProtocolDebugSession *session,
                                         QObject *parent)
    : QObject(parent), d(std::make_unique<Impl>(this, session)) {}
BackendApiDiscovery::~BackendApiDiscovery() {
  // Cancellation still releases activity, but destruction must not call UI
  // observers whose sibling widgets/controllers may already be gone.
  blockSignals(true);
  cancel();
  d->worker.stop(std::chrono::milliseconds(0));
}
bool BackendApiDiscovery::busy() const { return d->active; }
QString BackendApiDiscovery::status() const { return d->message; }
const openapi::Document &BackendApiDiscovery::document() const {
  return d->document;
}
QJsonArray BackendApiDiscovery::groups() const { return d->groups; }
void BackendApiDiscovery::setExternalReferencePolicy(
    const ExternalReferencePolicy &policy, bool enabled) {
  if (d->active)
    return;
  d->refsPolicy = policy;
  d->refsEnabled = enabled;
  d->bundled = false;
}
void BackendApiDiscovery::cancel() {
  if (d->active) {
    ++d->generation;
    d->finish(QStringLiteral("已取消获取；请求库未改变。"));
  }
}
bool BackendApiDiscovery::start(const QStringList &urls,
                                const QJsonObject &access,
                                const QJsonObject &context, QString *error) {
  auto fail = [&](const QString &why) {
    if (error)
      *error = why;
    return false;
  };
  if (error)
    error->clear();
  if (d->active || urls.isEmpty() || urls.size() > 12)
    return fail(QStringLiteral("需要1–12个文档地址，且没有其他获取任务。"));
  for (const auto &url : urls) {
    auto p = access;
    p["url"] = url;
    p["method"] = "GET";
    const auto why =
        ProtocolDebugSession::validate(p, ProtocolDebugSession::Mode::Http);
    if (!why.isEmpty())
      return fail(why);
  }
  d->document = {};
  d->groups = {};
  d->access = access;
  d->context = context;
  d->urls = urls;
  d->index = 0;
  d->received = 0;
  d->authOrigin = origin(urls.first());
  d->generation++;
  d->sequence = "backend-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
  if (!d->session->acquireSequence(d->sequence, error))
    return false;
  d->active = true;
  d->network = true;
  d->elapsed.start();
  d->poll.start();
  d->deadline.start(30000);
  d->next();
  if (!d->active && error)
    *error = d->message;
  return d->active;
}
bool BackendApiDiscovery::readFile(const QString &path,
                                   const QJsonObject &context, QString *error) {
  if (error)
    error->clear();
  if (d->active || path.isEmpty()) {
    if (error)
      *error = QStringLiteral("请选择文件，并等待前一任务结束。");
    return false;
  }
  // File parsing neither acquires nor cancels communications; context is
  // checked by the UI before commit.
  d->document = {};
  d->groups = {};
  d->context = context;
  d->urls = {};
  d->index = 0;
  d->generation++;
  d->active = true;
  d->network = false;
  d->poll.start();
  d->elapsed.start();
  d->deadline.start(30000);
  d->source =
      QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toString();
  d->bundled = false;
  d->parse({}, d->source, path);
  return true;
}
QStringList BackendApiDiscovery::candidates(const QString &base,
                                            const QString &preset,
                                            const QStringList &custom) {
  QStringList paths = custom;
  if (paths.isEmpty()) {
    if (preset == "spring")
      paths = {"/v3/api-docs/swagger-config", "/v3/api-docs",
               "/swagger-resources", "/v2/api-docs"};
    else if (preset == "fastapi")
      paths = {"/openapi.json"};
    else if (preset == "aspnet")
      paths = {"/openapi/v1.json", "/swagger/v1/swagger.json"};
    else if (preset == "nestjs")
      paths = {"/api-json"};
    else if (preset == "gin")
      paths = {"/swagger/doc.json"};
    else
      paths = {"/v3/api-docs/swagger-config",
               "/v3/api-docs",
               "/openapi.json",
               "/openapi/v1.json",
               "/swagger/v1/swagger.json",
               "/api-json",
               "/swagger/doc.json",
               "/swagger-resources",
               "/v2/api-docs"};
  }
  QStringList out;
  const auto prefix = base.endsWith('/') ? base.left(base.size() - 1) : base;
  for (const auto &path : paths) {
    if (out.size() >= 12)
      break;
    out << prefix + (path.startsWith('/') ? path : '/' + path);
  }
  return out;
}
} // namespace portbridge
