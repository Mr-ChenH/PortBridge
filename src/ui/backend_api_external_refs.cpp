#include "backend_api_external_refs.hpp"
#include "openapi_reference_context.hpp"
#include "openapi_yaml.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>
namespace portbridge {
namespace {
QString origin(const QUrl &u) { return externalReferenceOrigin(u); }
QString documentUrl(QUrl u) {
  u.setFragment({});
  return u.toString(QUrl::FullyEncoded);
}
bool allowedFile(const QString &file, const QStringList &roots) {
  const auto canonical = QFileInfo(file).canonicalFilePath();
  if (canonical.isEmpty())
    return false;
  for (const auto &root : roots) {
    auto base = QFileInfo(root).canonicalFilePath();
    if (!base.isEmpty() &&
        (canonical.compare(base, Qt::CaseInsensitive) == 0 ||
         canonical.startsWith(base + '/', Qt::CaseInsensitive)))
      return true;
  }
  return false;
}
// Make every reference absolute against its own document, including local
// pointers.
struct NormalizationBudget {
  qint64 stringBytes = 0, byteLimit = 0;
  int nodes = 0, documentLimit = 0;
  bool legacy = false;
  QString error;
};
QJsonValue normalize(
    const QJsonValue &v, const QUrl &base, QStringList &dependencies,
    NormalizationBudget &budget, int depth = 0,
    openapi::ReferenceContext context = openapi::ReferenceContext::Ordinary) {
  if (!budget.error.isEmpty())
    return {};
  if (depth > 32 || ++budget.nodes > 100000) {
    budget.error = QStringLiteral("引用预处理超过节点或深度预算。");
    return {};
  }
  if (v.isObject()) {
    auto obj = v.toObject();
    if (context != openapi::ReferenceContext::Literal &&
        obj.value("$ref").isString()) {
      const auto raw = obj.value("$ref").toString();
      if (raw.size() > 4096) {
        budget.error = QStringLiteral("引用地址超过4096字符。");
        return {};
      }
      const auto ref = base.resolved(QUrl(raw, QUrl::StrictMode));
      if (!ref.isValid()) {
        budget.error = QStringLiteral("引用地址不合法。");
        return {};
      }
      const auto address = ref.toString(QUrl::FullyEncoded);
      if (address.size() > 4096) {
        budget.error = QStringLiteral("引用地址超过4096字符。");
        return {};
      }
      obj["$ref"] = address;
      const auto doc = documentUrl(ref);
      if (doc != documentUrl(base) && !dependencies.contains(doc)) {
        if (dependencies.size() >= budget.documentLimit) {
          budget.error = QStringLiteral("引用预处理超过依赖数量预算。");
          return {};
        }
        dependencies << doc;
      }
    }
    for (auto it = obj.begin(); it != obj.end(); ++it) {
      budget.stringBytes += it.key().toUtf8().size();
      const auto child = openapi::referenceChildContext(
          context, it.key(), it.value(), budget.legacy);
      it.value() =
          normalize(it.value(), base, dependencies, budget, depth + 1, child);
      if (!budget.error.isEmpty())
        return {};
    }
    return obj;
  }
  if (v.isArray()) {
    auto array = v.toArray();
    for (int i = 0; i < array.size(); ++i) {
      array[i] =
          normalize(array[i], base, dependencies, budget, depth + 1, context);
      if (!budget.error.isEmpty())
        return {};
    }
    return array;
  }
  if (v.isString())
    budget.stringBytes += v.toString().toUtf8().size();
  if (budget.stringBytes > budget.byteLimit) {
    budget.error = QStringLiteral("引用预处理超过字符串容量预算。");
    return {};
  }
  return v;
}
} // namespace
struct BackendApiExternalRefs::Impl {
  BackendApiExternalRefs *q;
  QNetworkAccessManager manager;
  QNetworkReply *reply = nullptr;
  QTimer deadline;
  ExternalReferencePolicy policy;
  openapi::ExternalDocuments result;
  QStringList queue;
  QSet<QString> scheduled;
  QString source, statusText, alias, currentKey;
  QByteArray root, buffer;
  qint64 total = 0, normalizedTotal = 0;
  bool legacy = false;
  quint64 generation = 0;
  int redirects = 0, count = 0;
  bool active = false, bundle = false;
  explicit Impl(BackendApiExternalRefs *owner) : q(owner) {
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, q, [this] {
      finish(QStringLiteral("外部引用超过30秒总预算。"));
    });
  }
  bool validNetwork(const QUrl &u) const {
    return policy.allowNetwork && u.isValid() &&
           (u.scheme() == "http" || u.scheme() == "https") &&
           !u.host().isEmpty() && u.userInfo().isEmpty() &&
           u.toString(QUrl::FullyEncoded).size() <= 4096 &&
           (policy.allowedOrigins.contains(origin(u), Qt::CaseInsensitive) ||
            (policy.allowedOrigins.isEmpty() &&
             policy.allowedHosts.contains(u.host(), Qt::CaseInsensitive)));
  }
  void finish(const QString &error, bool notify = true) {
    if (!active)
      return;
    active = false;
    ++generation;
    deadline.stop();
    if (reply) {
      auto *r = reply;
      reply = nullptr;
      r->disconnect(q);
      r->abort();
      r->deleteLater();
    }
    if (!error.isEmpty()) {
      result.clear();
      root.clear();
    }
    buffer.clear();
    queue.clear();
    statusText = error.isEmpty()
                     ? QStringLiteral("外部引用已读取：%1 个文档").arg(count)
                     : error;
    if (notify) {
      emit q->changed();
      emit q->finished(error);
    }
  }
  bool enqueue(const QString &address) {
    if (scheduled.contains(address))
      return true;
    if (scheduled.size() >= policy.maxDocuments) {
      finish(QStringLiteral("外部引用超过文档数量限制。"));
      return false;
    }
    scheduled.insert(address);
    queue << address;
    return true;
  }
  void parsed(QByteArray bytes, const QString &key, const QString &rawAlias,
              bool rootDocument = false, const QString &effective = {}) {
    const auto token = generation;
    const QPointer<BackendApiExternalRefs> owner(q);
    const auto byteLimit = std::min<qint64>(
        rootDocument ? openapi::DocumentLimit : policy.maxBytes,
        policy.maxTotalBytes - normalizedTotal);
    const auto documentLimit = policy.maxDocuments;
    const bool legacyContext = legacy;
    QThreadPool::globalInstance()->start(QRunnable::create(
        [owner, token, bytes = std::move(bytes), key, rawAlias, rootDocument,
         effective, byteLimit, documentLimit, legacyContext]() {
          QString error;
          const auto object = openapi::structuredDocument(bytes, &error);
          QStringList refs;
          NormalizationBudget budget;
          budget.byteLimit = byteLimit;
          budget.documentLimit = documentLimit;
          budget.legacy =
              rootDocument ? object.value("swagger") == "2.0" : legacyContext;
          const auto normalized =
              normalize(object, QUrl(effective.isEmpty() ? key : effective),
                        refs, budget)
                  .toObject();
          const auto normalizedBytes =
              QJsonDocument(normalized).toJson(QJsonDocument::Compact);
          if (error.isEmpty())
            error = budget.error;
          if (error.isEmpty() && normalizedBytes.size() > byteLimit)
            error = QStringLiteral("引用预处理结果超过容量预算。");
          if (!owner)
            return;
          QMetaObject::invokeMethod(
              owner,
              [owner, token, normalized, normalizedBytes, object, refs, error,
               key, rawAlias, rootDocument, effective,
               legacy = budget.legacy]() {
                if (!owner || !owner->d->active ||
                    owner->d->generation != token)
                  return;
                auto &d = *owner->d;
                if (!error.isEmpty()) {
                  d.finish(QStringLiteral("外部引用解析失败：%1").arg(error));
                  return;
                }
                d.normalizedTotal += normalizedBytes.size();
                if (rootDocument) {
                  d.legacy = legacy;
                  d.root = normalizedBytes;
                }
                d.result[key] = d.bundle ? normalized : object;
                if (!effective.isEmpty()) {
                  d.result[effective] = d.bundle ? normalized : object;
                  d.scheduled.insert(effective);
                }
                if (!rawAlias.isEmpty())
                  d.result[rawAlias] = d.bundle ? normalized : object;
                if (d.bundle)
                  for (const auto &ref : refs)
                    if (!d.enqueue(ref))
                      return;
                d.next();
              },
              Qt::QueuedConnection);
        }));
  }
  void fetch(const QUrl &url) {
    if (!validNetwork(url)) {
      finish(QStringLiteral("外部 URL 不在允许来源内。"));
      return;
    }
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                     QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                     QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                     QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(policy.timeoutMs);
    req.setRawHeader("Accept", "application/json, application/yaml, text/yaml");
    reply = manager.get(req);
    reply->setReadBufferSize(policy.maxBytes + 1);
    buffer.clear();
    auto *r = reply;
    const auto token = generation;
    QObject::connect(r, &QNetworkReply::readyRead, q, [this, r, token] {
      if (!active || token != generation || reply != r)
        return;
      const auto chunk = r->read(policy.maxBytes - buffer.size() + 1);
      buffer += chunk;
      if (buffer.size() > policy.maxBytes ||
          total + buffer.size() > policy.maxTotalBytes)
        finish(QStringLiteral("外部引用超过内容容量预算。"));
    });
    QObject::connect(r, &QNetworkReply::finished, q, [this, r, url, token] {
      if (!active || token != generation || reply != r)
        return;
      buffer += r->read(policy.maxBytes - buffer.size() + 1);
      reply = nullptr;
      r->deleteLater();
      if (buffer.size() > policy.maxBytes ||
          total + buffer.size() > policy.maxTotalBytes) {
        finish(QStringLiteral("外部引用超过内容容量预算。"));
        return;
      }
      const auto code =
          r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
      if (code >= 300 && code < 400) {
        const auto location = r->rawHeader("Location");
        const auto target = url.resolved(QUrl::fromEncoded(location));
        if (location.isEmpty()) {
          finish(QStringLiteral("重定向响应缺少 Location。"));
          return;
        }
        if (++redirects > policy.maxRedirects || !validNetwork(target) ||
            (url.scheme() == "https" && target.scheme() != "https")) {
          finish(QStringLiteral("外部引用重定向被来源或次数限制拒绝。"));
          return;
        }
        fetch(target);
        return;
      }
      if (r->error() != QNetworkReply::NoError || code < 200 || code >= 300) {
        finish(QStringLiteral("外部引用 HTTP 获取失败（%1）。").arg(code));
        return;
      }
      total += buffer.size();
      ++count;
      parsed(std::move(buffer), currentKey, alias, false, documentUrl(url));
    });
  }
  void next() {
    if (!active)
      return;
    if (queue.isEmpty()) {
      finish({});
      return;
    }
    alias = queue.takeFirst();
    currentKey = documentUrl(QUrl(source).resolved(QUrl(alias)));
    const auto url = QUrl(currentKey);
    redirects = 0;
    statusText = QStringLiteral("正在读取外部引用 %1…").arg(count + 1);
    emit q->changed();
    if (url.scheme() != "file") {
      fetch(url);
      return;
    }
    const auto file = url.toLocalFile();
    if (!url.host().isEmpty()) {
      finish(QStringLiteral("外部文件不在允许目录内。"));
      return;
    }
    const auto token = generation;
    const auto key = currentKey, raw = alias;
    const auto limit = policy.maxBytes;
    const auto roots = policy.allowedFileRoots;
    QPointer<BackendApiExternalRefs> owner(q);
    QThreadPool::globalInstance()->start(
        QRunnable::create([owner, token, file, key, raw, limit, roots] {
          const auto canonical = QFileInfo(file).canonicalFilePath();
          QFile input(canonical);
          QByteArray bytes;
          QString error;
          if (!allowedFile(canonical, roots))
            error = QStringLiteral("外部文件不在允许目录内。");
          else if (!input.open(QIODevice::ReadOnly) ||
                   !QFileInfo(canonical).isFile())
            error = QStringLiteral("外部文件无法读取。");
          else {
            bytes = input.read(limit + 1);
            if (bytes.size() > limit)
              error = QStringLiteral("外部文件超过大小限制。");
          }
          if (!owner)
            return;
          QMetaObject::invokeMethod(
              owner,
              [owner, token, bytes = std::move(bytes), error, key, raw,
               canonical]() mutable {
                if (!owner || !owner->d->active ||
                    owner->d->generation != token)
                  return;
                auto &d = *owner->d;
                if (!error.isEmpty()) {
                  d.finish(error);
                  return;
                }
                d.total += bytes.size();
                if (d.total > d.policy.maxTotalBytes) {
                  d.finish(QStringLiteral("外部引用超过累计预算。"));
                  return;
                }
                ++d.count;
                d.parsed(std::move(bytes), key, raw, false,
                         QUrl::fromLocalFile(canonical).toString(
                             QUrl::FullyEncoded));
              },
              Qt::QueuedConnection);
        }));
  }
  bool setup(const QString &base, const ExternalReferencePolicy &p,
             QString *error) {
    auto fail = [&](const QString &e) {
      if (error)
        *error = e;
      return false;
    };
    if (error)
      error->clear();
    if (active)
      return fail(QStringLiteral("已有外部引用活动。"));
    if (p.maxDocuments < 1 || p.maxDocuments > 32 || p.maxBytes < 1024 ||
        p.maxBytes > openapi::DocumentLimit || p.maxTotalBytes < p.maxBytes ||
        p.maxTotalBytes > 16 * 1024 * 1024 || p.timeoutMs < 100 ||
        p.timeoutMs > 30000 || p.maxRedirects < 0 || p.maxRedirects > 5)
      return fail(QStringLiteral("外部引用策略无效。"));
    source = base;
    policy = p;
    result.clear();
    root.clear();
    queue.clear();
    scheduled.clear();
    total = 0;
    normalizedTotal = 0;
    legacy = false;
    count = 0;
    active = true;
    ++generation;
    deadline.start(30000);
    return true;
  }
};
BackendApiExternalRefs::BackendApiExternalRefs(QObject *p)
    : QObject(p), d(std::make_unique<Impl>(this)) {}
BackendApiExternalRefs::~BackendApiExternalRefs() { d->finish({}, false); }
bool BackendApiExternalRefs::start(const QStringList &refs, const QString &base,
                                   const ExternalReferencePolicy &policy,
                                   QString *error) {
  if (refs.isEmpty() || refs.size() > policy.maxDocuments) {
    if (error)
      *error = QStringLiteral("外部引用数量无效。");
    return false;
  }
  if (!d->setup(base, policy, error))
    return false;
  d->bundle = false;
  for (const auto &ref : refs)
    d->enqueue(ref);
  d->next();
  return true;
}
bool BackendApiExternalRefs::startBundle(const QByteArray &bytes,
                                         const QString &source,
                                         const ExternalReferencePolicy &policy,
                                         QString *error) {
  if (bytes.size() > openapi::DocumentLimit ||
      bytes.size() > policy.maxTotalBytes) {
    if (error)
      *error = QStringLiteral("根文档超过内容容量预算。");
    return false;
  }
  if (!d->setup(source, policy, error))
    return false;
  d->bundle = true;
  d->total = bytes.size();
  d->scheduled.insert(documentUrl(QUrl(source)));
  d->parsed(bytes, documentUrl(QUrl(source)), {}, true);
  return true;
}
void BackendApiExternalRefs::cancel() {
  d->finish(QStringLiteral("外部引用获取已取消。"));
}
bool BackendApiExternalRefs::busy() const { return d->active; }
QString BackendApiExternalRefs::status() const { return d->statusText; }
QByteArray BackendApiExternalRefs::rootBytes() const { return d->root; }
const openapi::ExternalDocuments &BackendApiExternalRefs::documents() const {
  return d->result;
}
} // namespace portbridge
