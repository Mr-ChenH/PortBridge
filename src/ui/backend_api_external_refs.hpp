#pragma once
#include "openapi_document.hpp"
#include <QObject>
#include <QUrl>
#include <memory>
namespace portbridge {
inline QString externalReferenceOrigin(const QUrl &url) {
  QUrl origin;
  origin.setScheme(url.scheme().toLower());
  origin.setHost(url.host().toLower());
  origin.setPort(url.port(url.scheme() == "https" ? 443 : 80));
  return origin.toString(QUrl::FullyEncoded);
}
struct ExternalReferencePolicy {
  QStringList allowedFileRoots, allowedHosts, allowedOrigins;
  bool allowNetwork = false;
  int maxDocuments = 32;
  qint64 maxBytes = 4 * 1024 * 1024;
  qint64 maxTotalBytes = 16 * 1024 * 1024;
  int timeoutMs = 5000;
  int maxRedirects = 2;
};
class BackendApiExternalRefs final : public QObject {
  Q_OBJECT
public:
  explicit BackendApiExternalRefs(QObject *parent = nullptr);
  ~BackendApiExternalRefs() override;
  bool start(const QStringList &references, const QString &baseSource,
             const ExternalReferencePolicy &policy, QString *error = nullptr);
  bool startBundle(const QByteArray &root, const QString &source,
                   const ExternalReferencePolicy &policy,
                   QString *error = nullptr);
  void cancel();
  bool busy() const;
  QString status() const;
  QByteArray rootBytes() const;
  const openapi::ExternalDocuments &documents() const;
signals:
  void changed();
  void finished(const QString &error);

private:
  struct Impl;
  std::unique_ptr<Impl> d;
};
} // namespace portbridge
