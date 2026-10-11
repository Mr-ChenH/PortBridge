#pragma once
#include "backend_api_external_refs.hpp"
#include "openapi_document.hpp"
#include "protocol_debug_session.hpp"
#include <QObject>
#include <memory>
namespace portbridge {
class BackendApiDiscovery final : public QObject {
  Q_OBJECT
public:
  explicit BackendApiDiscovery(ProtocolDebugSession *session,
                               QObject *parent = nullptr);
  ~BackendApiDiscovery() override;
  bool start(const QStringList &urls, const QJsonObject &access,
             const QJsonObject &context, QString *error = nullptr);
  bool readFile(const QString &path, const QJsonObject &context,
                QString *error = nullptr);
  void setExternalReferencePolicy(const ExternalReferencePolicy &policy, bool enabled);
  void cancel();
  bool busy() const;
  QString status() const;
  const openapi::Document &document() const;
  QJsonArray groups() const;
  static QStringList candidates(const QString &base, const QString &preset,
                                const QStringList &custom = {});
signals:
  void changed();
  void finished(const QString &error);

private:
  struct Impl;
  std::unique_ptr<Impl> d;
};
} // namespace portbridge
