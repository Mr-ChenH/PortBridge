#pragma once
#include <QObject>
#include <QJsonObject>
#include <QStringList>
#include <memory>
namespace portbridge {
class BackendApiSyncController final : public QObject {
  Q_OBJECT
public:
  explicit BackendApiSyncController(QObject *parent = nullptr);
  ~BackendApiSyncController() override;
  void setSource(const QString &source, const QJsonObject &context);
  void setIntervalMs(int intervalMs);
  bool start(QString *error = nullptr);
  void stop();
  void reportResult(bool changed, const QString &error = {});
  bool active() const;
  int failures() const;
  QString status() const;
signals:
  void checkRequested(const QString &source, const QJsonObject &context);
  void changed(const QString &source);
  void failed(const QString &source, const QString &error, int attempt);
  void stateChanged();
private:
  struct Impl;
  std::unique_ptr<Impl> d;
};
} // namespace portbridge
