#include "backend_api_sync_dialog.hpp"
#include "backend_api_dialog_style.hpp"
#include "backend_api_discovery.hpp"
#include "backend_api_merge_dialog.hpp"
#include "backend_api_sync.hpp"
#include "design_widgets.hpp"
#include "http_project_store.hpp"
#include <QComboBox>
#include <QDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
namespace portbridge {
void showBackendApiSync(
    QWidget *parent, HttpProjectStore *store, ProtocolDebugSession *activity,
    const std::function<bool(const QJsonObject &, QString *)> &apply) {
  auto *dialog = new QDialog(parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setObjectName("backendApiSyncDialog");
  dialog->setWindowTitle(QStringLiteral("自动检查接口定义"));
  const QPointer<QPushButton> entry =
      parent ? parent->findChild<QPushButton *>("httpBackendApiSync") : nullptr;
  const QString entryText = entry ? entry->text() : QString();
  if (entry)
    QObject::connect(dialog, &QObject::destroyed, entry.data(),
                     [entry, entryText] {
                       if (entry)
                         entry->setText(entryText);
                     });
  styleBackendDialog(dialog, parent);
  auto *layout = new QVBoxLayout(dialog);
  auto *source = new QComboBox;
  source->setObjectName("backendApiSyncSource");
  auto populateSources = [store, source] {
    source->clear();
    QSet<QString> seen;
    for (const auto &v : store->requests()) {
      const auto r = v.toObject();
      if (r.value("projectId") != store->projectId())
        continue;
      const auto url =
          r.value("documentation").toObject().value("source").toString();
      if (!url.isEmpty() && !seen.contains(url)) {
        seen.insert(url);
        source->addItem(url);
      }
    }
  };
  populateSources();
  layout->addWidget(source);
  auto *minutes = new QSpinBox;
  minutes->setObjectName("backendApiSyncMinutes");
  minutes->setRange(1, 1440);
  minutes->setValue(5);
  minutes->setSuffix(QStringLiteral(" 分钟"));
  layout->addWidget(minutes);
  auto *notice = new QLabel(QStringLiteral(
      "点击启用后后台读取定义；关闭窗口或项目/"
      "环境变化会暂停。间隔请先暂停再修改。失败按2倍间隔退避，最大24小时。仅通"
      "知变更，预览并确认后"
      "才合并；不会调用业务 API。凭据和外部引用读取未默认启用。"));
  notice->setWordWrap(true);
  layout->addWidget(notice);
  auto *status = new QLabel;
  status->setWordWrap(true);
  status->setObjectName("backendApiSyncStatus");
  layout->addWidget(status);
  auto *log = new QPlainTextEdit;
  log->setReadOnly(true);
  log->document()->setMaximumBlockCount(64);
  layout->addWidget(log);
  auto *buttons = new QHBoxLayout;
  auto *start = new QPushButton(QStringLiteral("启用检查")),
       *stop = new QPushButton(QStringLiteral("暂停")),
       *review = new QPushButton(QStringLiteral("预览变更…"));
  start->setObjectName("backendApiSyncStart");
  stop->setObjectName("backendApiSyncStop");
  review->setObjectName("backendApiSyncReview");
  for (auto *b : {start, stop, review})
    buttons->addWidget(b);
  layout->addLayout(buttons);
  auto *controller = new BackendApiSyncController(dialog);
  auto *discovery = new BackendApiDiscovery(activity, dialog);
  auto snapshot = std::make_shared<QJsonObject>();
  auto baseline = std::make_shared<QString>();
  auto pending = std::make_shared<openapi::Document>();
  auto current = [store] {
    return QJsonObject{{"projectId", store->projectId()},
                       {"environmentId", store->environmentId()},
                       {"revision", double(store->revision())}};
  };
  *snapshot = current();
  auto *contextTimer = new QTimer(dialog);
  contextTimer->setInterval(500);
  QObject::connect(contextTimer, &QTimer::timeout, dialog, [=] {
    if (current() != *snapshot) {
      controller->stop();
      discovery->cancel();
      *snapshot = current();
      *pending = {};
      baseline->clear();
      review->setEnabled(false);
      populateSources();
      if (entry)
        entry->setText(entryText);
      dialog->setWindowTitle(QStringLiteral("自动检查接口定义"));
      status->setText(QStringLiteral("项目/环境变化，自动检查已暂停。"));
    }
  });
  contextTimer->start();
  QObject::connect(start, &QPushButton::clicked, dialog, [=] {
    if (controller->active() || discovery->busy() || activity->active())
      return;
    *snapshot = current();
    baseline->clear();
    *pending = {};
    controller->setSource(source->currentText(), *snapshot);
    controller->setIntervalMs(minutes->value() * 60000);
    QString why;
    if (!controller->start(&why))
      status->setText(why);
  });
  QObject::connect(stop, &QPushButton::clicked, dialog, [=] {
    controller->stop();
    discovery->cancel();
  });
  QObject::connect(controller, &BackendApiSyncController::stateChanged, dialog,
                   [=] {
                     status->setText(controller->status());
                     start->setEnabled(!controller->active());
                     source->setEnabled(!controller->active());
                     minutes->setEnabled(!controller->active());
                   });
  QObject::connect(
      controller, &BackendApiSyncController::checkRequested, dialog,
      [=](const QString &url, const QJsonObject &context) {
        if (current() != context) {
          controller->stop();
          status->setText(QStringLiteral("项目/环境变化，自动检查已暂停。"));
          return;
        }
        QString why;
        bool ok =
            QUrl(url).isLocalFile()
                ? discovery->readFile(QUrl(url).toLocalFile(), context, &why)
                : discovery->start({url}, {}, context, &why);
        if (!ok)
          controller->reportResult(false, why);
      });
  QObject::connect(
      discovery, &BackendApiDiscovery::finished, dialog,
      [=](const QString &error) {
        if (!controller->active())
          return;
        if (current() != *snapshot) {
          controller->stop();
          return;
        }
        if (!error.isEmpty()) {
          if (error.contains(QStringLiteral("取消"))) {
            controller->stop();
            status->setText(error);
            return;
          }
          controller->reportResult(false, error);
          return;
        }
        const auto doc = discovery->document();
        if (doc.operations.isEmpty()) {
          controller->reportResult(
              false, QStringLiteral("来源返回分组或空定义；请选择具体文档。"));
          return;
        }
        bool differs = false;
        if (baseline->isEmpty()) {
          for (const auto &v : store->requests()) {
            const auto r = v.toObject(),
                       d = r.value("documentation").toObject();
            if (r.value("projectId") == store->projectId() &&
                d.value("source") == source->currentText() &&
                d.value("fingerprint").toString() != doc.fingerprint)
              differs = true;
          }
        } else
          differs = *baseline != doc.fingerprint;
        *baseline = doc.fingerprint;
        if (differs)
          *pending = doc;
        controller->reportResult(differs);
      });
  QObject::connect(
      controller, &BackendApiSyncController::changed, dialog,
      [=](const QString &url) {
        log->appendPlainText(QStringLiteral("发现定义变化：") + url);
        review->setEnabled(true);
        dialog->setWindowTitle(QStringLiteral("接口定义有更新 · 预览后确认"));
        if (entry)
          entry->setText(QStringLiteral("定义有更新 · 预览…"));
      });
  QObject::connect(
      controller, &BackendApiSyncController::failed, dialog,
      [=](const QString &, const QString &error, int attempt) {
        log->appendPlainText(
            QStringLiteral("检查失败 %1：%2").arg(attempt).arg(error));
      });
  QObject::connect(review, &QPushButton::clicked, dialog, [=] {
    if (pending->operations.isEmpty() || current() != *snapshot ||
        activity->active())
      return;
    controller->stop();
    openapi::ImportOptions options;
    options.projectName = store->project().value("name").toString();
    QSet<int> selected;
    for (int i = 0; i < pending->operations.size(); ++i)
      if (pending->operations[i].importable)
        selected.insert(i);
    // New operations retain documented servers; existing execution fields are
    // handled by merge policies.
    options.keepServers = true;
    QString error;
    auto incoming = openapi::project(*pending, selected, options, &error);
    incoming["backendApiMerge"] = true;
    incoming["mergeContext"] = *snapshot;
    if (error.isEmpty() && apply(incoming, &error)) {
      *snapshot = current();
      *pending = {};
      review->setEnabled(false);
      dialog->setWindowTitle(QStringLiteral("自动检查接口定义"));
      if (entry)
        entry->setText(entryText);
      log->appendPlainText(
          QStringLiteral("已确认合并。重新点击启用可继续检查。"));
    } else
      status->setText(error);
  });
  review->setEnabled(false);
  QObject::connect(dialog, &QDialog::finished, dialog, [=] {
    controller->stop();
    discovery->cancel();
  });
  dialog->resize(780, 500);
  dialog->show();
}
} // namespace portbridge
