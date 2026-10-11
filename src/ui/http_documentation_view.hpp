#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>
class QLabel;
class QTableWidget;
class QPushButton;
class QTabWidget;
namespace portbridge {
class HttpPathParameters final : public QWidget {
  Q_OBJECT
public:
  explicit HttpPathParameters(QWidget *parent = nullptr);
  QJsonArray rows() const;
  void setRows(const QJsonArray &rows);
  void focusMissing();
signals:
  void changed();

private:
  QTableWidget *table_;
  QJsonArray definitions_;
};
class HttpDocumentationView final : public QWidget {
  Q_OBJECT
public:
  explicit HttpDocumentationView(bool examples, QWidget *parent = nullptr);
  void setDocumentation(const QJsonObject &documentation);
  void setDarkTheme(bool dark);
  void setRequestAddress(const QString &method, const QString &url);
  const QJsonObject &documentation() const { return documentation_; }
signals:
  void applyExamples(bool replace);

private:
  QJsonObject documentation_;
  QLabel *heading_, *endpoint_, *notice_;
  QPushButton *examples_ = nullptr;
  QTabWidget *tabs_;
  void renderTab(int index);
};
} // namespace portbridge
