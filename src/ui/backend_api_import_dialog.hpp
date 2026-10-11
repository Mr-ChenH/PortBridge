#pragma once
#include <QDialog>
#include <QJsonObject>
#include <functional>
#include <memory>
namespace portbridge {
class HttpProjectStore;
class ProtocolDebugSession;
class BackendApiImportDialog final : public QDialog {
  Q_OBJECT
public:
  BackendApiImportDialog(
      ProtocolDebugSession *session, std::function<QJsonObject()> context,
      std::function<int()> remaining,
      std::function<bool(const QJsonObject &, QString *)> submit, bool dark,
      QWidget *parent = nullptr, HttpProjectStore *store = nullptr,
      const QString &initialSource = {}, bool mergeCurrent = false);
  ~BackendApiImportDialog() override;
  void reject() override;

protected:
  void resizeEvent(QResizeEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;

private:
  struct Impl;
  std::unique_ptr<Impl> d;
};
} // namespace portbridge
