#include "backend_api_sync.hpp"
#include <QTimer>
namespace portbridge {
struct BackendApiSyncController::Impl {
  BackendApiSyncController *q;
  QTimer timer;
  QString source, message;
  QJsonObject context;
  int interval = 60000, failures = 0;
  bool enabled = false, pending = false;
  explicit Impl(BackendApiSyncController *owner) : q(owner) {
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, q, [this] {
      if (!enabled || pending)
        return;
      pending = true;
      message = QStringLiteral("正在后台检查定义…");
      emit q->stateChanged();
      emit q->checkRequested(source, context);
    });
  }
};
BackendApiSyncController::BackendApiSyncController(QObject *parent)
    : QObject(parent), d(std::make_unique<Impl>(this)) {}
BackendApiSyncController::~BackendApiSyncController() {
  // The parent may already have destroyed widgets connected to stateChanged.
  blockSignals(true);
  stop();
}
void BackendApiSyncController::setSource(const QString &source,
                                         const QJsonObject &context) {
  stop();
  d->source = source;
  d->context = context;
  d->failures = 0;
}
void BackendApiSyncController::setIntervalMs(int interval) {
  if (interval >= 1000 && interval <= 86400000)
    d->interval = interval;
}
bool BackendApiSyncController::start(QString *error) {
  if (d->enabled || d->source.isEmpty()) {
    if (error)
      *error = QStringLiteral("请选择定义来源，并停止前一同步任务。");
    return false;
  }
  d->enabled = true;
  d->pending = false;
  d->failures = 0;
  d->message = QStringLiteral("自动检查已启用；不会发送业务请求。");
  d->timer.start(0);
  emit stateChanged();
  return true;
}
void BackendApiSyncController::stop() {
  d->timer.stop();
  d->enabled = false;
  d->pending = false;
  d->message = QStringLiteral("自动检查已暂停。");
  emit stateChanged();
}
void BackendApiSyncController::reportResult(bool changed,
                                            const QString &error) {
  if (!d->enabled || !d->pending)
    return;
  d->pending = false;
  if (!error.isEmpty()) {
    ++d->failures;
    d->message =
        QStringLiteral("定义检查失败 %1 次；按退避间隔重试。").arg(d->failures);
    emit failed(d->source, error, d->failures);
  } else {
    d->failures = 0;
    d->message = changed ? QStringLiteral("发现定义变化；等待预览和确认。")
                         : QStringLiteral("定义未变化。");
    if (changed)
      emit this->changed(d->source);
  }
  if (d->enabled)
    d->timer.start(int(qMin<qint64>(
        86400000, qint64(d->interval) * (1 << qMin(6, d->failures)))));
  emit stateChanged();
}
bool BackendApiSyncController::active() const { return d->enabled; }
int BackendApiSyncController::failures() const { return d->failures; }
QString BackendApiSyncController::status() const { return d->message; }
} // namespace portbridge
