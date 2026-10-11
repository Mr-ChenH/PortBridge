#include "http_documentation_view.hpp"
#include "design_widgets.hpp"
#include "http_template_preview.hpp"
#include "openapi_document.hpp"
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTreeView>
#include <QVBoxLayout>
namespace portbridge {
namespace {
bool usableExample(const QJsonValue &value) {
  if (value.isBool() || value.isDouble())
    return true;
  if (!value.isString())
    return false;
  const auto text = value.toString().trimmed();
  // Redaction/depth notices are display text, never usable request examples.
  // Ordinary template references stay literal here; only explicit Send resolves
  // them. Sensitive field names are rejected separately even for references.
  return !text.isEmpty() && !text.contains(QStringLiteral("已遮蔽")) &&
         !text.contains(QStringLiteral("[结构过深]"));
}
bool usableParameterExample(const QJsonObject &parameter) {
  const auto name = parameter.value("name").toString();
  const auto schema = parameter.value("schema").toObject();
  if (name.isEmpty() || workflowUi::sensitive(name) ||
      parameter.value("kind") == "file" || parameter.value("type") == "file" ||
      schema.value("format") == "binary" ||
      schema.value("contentMediaType").isString())
    return false;
  auto example = parameter.value("example");
  if (example.isUndefined())
    example = schema.value("example");
  if (example.isUndefined())
    example = schema.value("default");
  return usableExample(example);
}
QLabel *label(const QString &value) {
  auto *l = new QLabel(value);
  l->setWordWrap(true);
  l->setTextFormat(Qt::PlainText);
  l->setTextInteractionFlags(Qt::TextSelectableByMouse);
  return l;
}
void appendTree(QStandardItem *parent, const QJsonValue &value, int &budget,
                int depth = 0, bool *hasExamples = nullptr) {
  if (depth > 32 || budget <= 0)
    return;
  auto append = [&](const QString &key, const QJsonValue &v) {
    if (--budget < 0)
      return;
    QString text =
        v.isObject()  ? QStringLiteral("object")
        : v.isArray() ? QStringLiteral("array")
        : v.isString()
            ? v.toString()
            : QString::fromUtf8(
                  QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact));
    if (hasExamples && (key == "example" || key == "examples") &&
        !v.isUndefined() && !(v.isObject() && v.toObject().isEmpty()))
      *hasExamples = true;
    QString displayKey = key;
    if (key == "schema")
      displayKey = QStringLiteral("数据模型 (schema)");
    else if (key == "example")
      displayKey = QStringLiteral("文档示例 (example)");
    else if (key == "examples")
      displayKey = QStringLiteral("文档示例集 (examples)");
    else if (key == "content")
      displayKey = QStringLiteral("媒体类型 (content)");
    else if (key == "properties")
      displayKey = QStringLiteral("模型字段 (properties)");
    else if (key == "required")
      displayKey = QStringLiteral("必填字段 (required)");
    auto *name = new QStandardItem(displayKey);
    auto *data = new QStandardItem(text.left(4096));
    name->setEditable(false);
    data->setEditable(false);
    data->setToolTip(text.left(8192));
    parent->appendRow({name, data});
    appendTree(name, v, budget, depth + 1, hasExamples);
  };
  if (value.isObject()) {
    const auto o = value.toObject();
    for (auto it = o.begin(); it != o.end() && budget > 0; ++it)
      append(it.key(), it.value());
  } else if (value.isArray()) {
    const auto a = value.toArray();
    for (int i = 0; i < a.size() && budget > 0; ++i)
      append(a[i].toObject().value("name").toString().isEmpty()
                 ? QString::number(i)
                 : a[i].toObject().value("name").toString() +
                       QStringLiteral(" · ") +
                       a[i].toObject().value("in").toString(),
             a[i]);
  }
}
QWidget *tree(const QJsonValue &value, const QString &section) {
  auto *w = new QWidget;
  auto *layout = new QVBoxLayout(w);
  layout->setContentsMargins(4, 4, 4, 4);
  auto *view = new QTreeView;
  auto *model = new QStandardItemModel(view);
  model->setHorizontalHeaderLabels(
      {section == "responses" ? QStringLiteral("状态码 / 媒体类型 / 模型")
                              : QStringLiteral("字段 / 模型"),
       QStringLiteral("只读定义 / 文档示例")});
  int budget = 2000;
  bool hasExamples = false;
  appendTree(model->invisibleRootItem(), value, budget, 0, &hasExamples);
  view->setObjectName("httpDocumentationSchema");
  view->setAccessibleName(QStringLiteral("只读文档模型与示例"));
  view->setModel(model);
  view->expandToDepth(0);
  view->setUniformRowHeights(true);
  view->header()->setSectionResizeMode(0, QHeaderView::Interactive);
  view->setColumnWidth(0, 220);
  view->header()->setSectionResizeMode(1, QHeaderView::Stretch);
  layout->addWidget(view, 1);
  auto *hint = label(
      (hasExamples ? QStringLiteral("文档示例 · 不是实际接口响应")
                   : QStringLiteral(
                         "文档未提供示例 · 这里只展示定义，非实际接口响应")) +
      (budget <= 0
           ? QStringLiteral("\n树预览最多2000项；完整有界内容见原始定义。")
           : QString()));
  hint->setObjectName("httpDocumentationExampleStatus");
  hint->setProperty("auxiliary", true);
  layout->addWidget(hint);
  return w;
}
QWidget *parameterTable(const QJsonArray &parameters) {
  auto *view = new QTableView;
  view->setObjectName("httpDocumentationParameters");
  view->setAccessibleName(QStringLiteral("只读请求参数定义"));
  auto *model = new QStandardItemModel(view);
  model->setHorizontalHeaderLabels(
      {QStringLiteral("名称"), QStringLiteral("位置"),
       QStringLiteral("类型 / 必填"), QStringLiteral("说明"),
       QStringLiteral("文档示例")});
  for (int i = 0; i < parameters.size() && i < 2000; ++i) {
    const auto p = parameters[i].toObject();
    const auto schema = p.value("schema").toObject();
    QString type = schema.value("type").toString(p.value("type").toString());
    if (type.isEmpty())
      type = schema.value("$ref").toString(QStringLiteral("见原始定义"));
    const auto example = p.contains("example")        ? p.value("example")
                         : schema.contains("example") ? schema.value("example")
                                                      : schema.value("default");
    QString exampleText = QStringLiteral("未提供");
    if (!example.isUndefined()) {
      exampleText =
          example.isString()
              ? example.toString()
              : QString::fromUtf8(QJsonDocument(QJsonArray{example})
                                      .toJson(QJsonDocument::Compact));
      if (!example.isString())
        exampleText = exampleText.mid(1, exampleText.size() - 2);
    }
    QList<QStandardItem *> row;
    for (const auto &value : QStringList{
             p.value("name").toString(), p.value("in").toString(),
             type + (p.value("required").toBool() ? QStringLiteral(" · 必填")
                                                  : QStringLiteral(" · 可选")),
             p.value("description").toString(), exampleText}) {
      auto *item = new QStandardItem(value.left(4096));
      item->setEditable(false);
      item->setToolTip(value.left(8192));
      row << item;
    }
    model->appendRow(row);
  }
  view->setModel(model);
  view->setEditTriggers(QAbstractItemView::NoEditTriggers);
  view->setSelectionBehavior(QAbstractItemView::SelectRows);
  view->setWordWrap(false);
  view->verticalHeader()->hide();
  view->verticalHeader()->setDefaultSectionSize(40);
  view->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  view->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  view->setColumnWidth(0, 150);
  view->setColumnWidth(1, 90);
  view->setColumnWidth(2, 150);
  view->setColumnWidth(4, 170);
  return view;
}
QPlainTextEdit *plain(const QString &value) {
  auto *v = new QPlainTextEdit;
  v->setReadOnly(true);
  v->setFont(design::font(15, true));
  v->setPlainText(value);
  return v;
}
} // namespace
HttpPathParameters::HttpPathParameters(QWidget *parent) : QWidget(parent) {
  setObjectName("httpRequestPathParameters");
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(10, 8, 10, 4);
  layout->addWidget(
      label(QStringLiteral("路径参数 · 属于当前请求；必填值缺失时不会发送。")));
  table_ = new QTableWidget(0, 4);
  table_->setObjectName("httpPathParametersTable");
  table_->setHorizontalHeaderLabels(
      {QStringLiteral("名称"), QStringLiteral("当前值"),
       QStringLiteral("类型 / 必填"), QStringLiteral("说明")});
  table_->verticalHeader()->hide();
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
  table_->setColumnWidth(0, 140);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  table_->setColumnWidth(2, 130);
  table_->setColumnWidth(3, 180);
  table_->setMinimumHeight(94);
  table_->setMaximumHeight(240);
  layout->addWidget(table_);
  connect(table_, &QTableWidget::itemChanged, this,
          [this](QTableWidgetItem *item) {
            if (item->column() != 1)
              return;
            if (item->text().size() > 8192) {
              QSignalBlocker block(table_);
              item->setText(item->text().left(8192));
            }
            emit changed();
          });
  setVisible(false);
}
QJsonArray HttpPathParameters::rows() const {
  auto rows = definitions_;
  for (int i = 0; i < rows.size(); ++i) {
    auto r = rows[i].toObject();
    r["value"] = table_->item(i, 1)->text();
    rows[i] = r;
  }
  return rows;
}
void HttpPathParameters::setRows(const QJsonArray &rows) {
  QSignalBlocker block(table_);
  definitions_ = rows;
  table_->setRowCount(rows.size());
  for (int i = 0; i < rows.size(); ++i) {
    const auto r = rows[i].toObject();
    const QStringList fields{
        r.value("key").toString(), r.value("value").toString(),
        r.value("type").toString() + (r.value("required").toBool()
                                          ? QStringLiteral(" · 必填")
                                          : QString()),
        r.value("description").toString()};
    for (int c = 0; c < 4; ++c) {
      auto *item = new QTableWidgetItem(fields[c]);
      item->setToolTip(c == 1 ? QStringLiteral("示例：") +
                                    r.value("example").toString()
                              : fields[c]);
      if (c != 1)
        item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
      table_->setItem(i, c, item);
    }
    table_->setRowHeight(i, 38);
  }
  setVisible(!rows.isEmpty());
}
void HttpPathParameters::focusMissing() {
  for (int i = 0; i < definitions_.size(); ++i)
    if (table_->item(i, 1)->text().isEmpty()) {
      table_->setCurrentCell(i, 1);
      table_->setFocus();
      table_->editItem(table_->item(i, 1));
      return;
    }
}
HttpDocumentationView::HttpDocumentationView(bool examples, QWidget *parent)
    : QWidget(parent) {
  setObjectName(examples ? "httpRequestDocumentation" : "backendApiDetails");
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(12, 12, 12, 12);
  layout->setSpacing(10);
  setFont(design::font(16));
  heading_ = label({});
  heading_->setObjectName("httpDocumentationHeading");
  heading_->setFont(design::font(22, false, true));
  heading_->setMaximumHeight(64);
  layout->addWidget(heading_);
  endpoint_ = label({});
  endpoint_->setObjectName("httpDocumentationEndpoint");
  endpoint_->setAccessibleName(QStringLiteral("文档请求方法与路径"));
  endpoint_->setFont(design::font(16, true));
  endpoint_->setMaximumHeight(64);
  layout->addWidget(endpoint_);
  notice_ = label({});
  notice_->setObjectName("httpDocumentationMetadata");
  notice_->setProperty("muted", true);
  notice_->setProperty("auxiliary", true);
  notice_->setFont(design::font(14));
  notice_->setMaximumHeight(64);
  layout->addWidget(notice_);
  if (examples) {
    examples_ = new QPushButton(QStringLiteral("应用文档示例…"));
    examples_->setObjectName("httpApplyDocumentExample");
    examples_->setAccessibleDescription(
        QStringLiteral("先确认仅填空值或替换当前值；不会发送请求，也不会填入文"
                       "件路径或认证。"));
    examples_->setMinimumHeight(36);
    layout->addWidget(examples_);
    connect(examples_, &QPushButton::clicked, this, [this] {
      QMessageBox dialog(this);
      dialog.setObjectName("httpDocumentExampleConfirmation");
      dialog.setWindowTitle(QStringLiteral("应用文档示例"));
      dialog.setText(QStringLiteral("将应用参数、Body与文本表单示例；认证、断"
                                    "言和提取规则保留。不会发送请求。"));
      dialog.setDetailedText(
          QString::fromUtf8(
              QJsonDocument(
                  QJsonObject{
                      {"parameters", documentation_.value("parameters")},
                      {"bodyExample", documentation_.value("bodyExample")},
                      {"formExamples", documentation_.value("formExamples")}})
                  .toJson())
              .left(128 * 1024));
      auto *empty =
          dialog.addButton(QStringLiteral("仅填空值"), QMessageBox::AcceptRole);
      auto *replace = dialog.addButton(QStringLiteral("替换当前值"),
                                       QMessageBox::DestructiveRole);
      dialog.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
      dialog.setDefaultButton(empty);
      dialog.exec();
      if (dialog.clickedButton() == empty || dialog.clickedButton() == replace)
        emit applyExamples(dialog.clickedButton() == replace);
    });
  }
  tabs_ = new QTabWidget;
  tabs_->setObjectName("httpDocumentationTabs");
  layout->addWidget(tabs_, 1);
  connect(tabs_, &QTabWidget::currentChanged, this,
          &HttpDocumentationView::renderTab);
  setDarkTheme(false);
  setDocumentation({});
}
void HttpDocumentationView::setDarkTheme(bool dark) {
  const auto input =
      dark ? QStringLiteral("#101719") : QStringLiteral("#ffffff");
  const auto text =
      dark ? QStringLiteral("#e7f0f2") : QStringLiteral("#163039");
  const auto raised =
      dark ? QStringLiteral("#1d282b") : QStringLiteral("#eef4f5");
  const auto selected =
      dark ? QStringLiteral("#28433b") : QStringLiteral("#d5eee5");
  setStyleSheet(
      QStringLiteral(
          "QTreeView,QTableView,QPlainTextEdit "
          "{background:%1;color:%2;border:1px solid %5;border-radius:4px;} "
          "QTreeView::item,QTableView::item {padding:5px;} "
          "QTreeView::item:selected,QTableView::item:selected "
          "{background:%4;color:%2;} "
          "QLabel#httpDocumentationHeading {font-size:22px;font-weight:600;} "
          "QLabel[auxiliary=true] {font-size:14px;} "
          "QHeaderView::section "
          "{background:%3;color:%2;font-size:14px;padding:8px;border:0;} "
          "QTabWidget::pane {border:0;} QTabBar::tab {padding:8px 12px;}")
          .arg(input, text, raised, selected,
               dark ? QStringLiteral("#39484e") : QStringLiteral("#c5d0d4")));
  auto p = design::textPalette(palette(), dark);
  p.setColor(QPalette::Base, QColor(input));
  p.setColor(QPalette::Text, QColor(text));
  setPalette(p);
  for (auto *tree : findChildren<QTreeView *>()) {
    tree->setPalette(p);
    tree->viewport()->setPalette(p);
  }
}
void HttpDocumentationView::setDocumentation(const QJsonObject &documentation) {
  const auto safe = openapi::safeMetadata(documentation).toObject();
  if (safe == documentation_ && tabs_->count())
    return;
  const auto previous =
      tabs_->currentWidget()
          ? tabs_->currentWidget()->property("section").toString()
          : QString();
  documentation_ = safe;
  QSignalBlocker block(tabs_);
  while (tabs_->count()) {
    auto *tab = tabs_->widget(0);
    tabs_->removeTab(0);
    delete tab;
  }
  if (documentation_.isEmpty()) {
    heading_->setText(QStringLiteral("此请求未关联接口定义。"));
    endpoint_->clear();
    endpoint_->hide();
    notice_->setText(
        QStringLiteral("从项目的“导入接口定义…”读取定义并关联请求。"));
    if (examples_)
      examples_->setEnabled(false);
    return;
  }
  const auto &d = documentation_;
  const auto title = d.value("summary").toString();
  heading_->setText(title.isEmpty() ? d.value("path").toString() : title);
  endpoint_->setText(d.value("method").toString() + "  " +
                     d.value("path").toString());
  endpoint_->setToolTip(endpoint_->text());
  endpoint_->show();
  notice_->setText(
      QStringLiteral("只读定义快照 · 文档版本 %1 · 文档示例不是实际响应")
          .arg(d.value("version").toString()));
  auto add = [&](const QString &section, const QString &name) {
    auto *placeholder = new QWidget;
    placeholder->setProperty("section", section);
    tabs_->addTab(placeholder, name);
    if (section == previous)
      tabs_->setCurrentWidget(placeholder);
  };
  if (!d.value("description").toString().isEmpty())
    add("description", QStringLiteral("说明"));
  add("parameters", QStringLiteral("参数"));
  add("requestBody", QStringLiteral("请求体"));
  add("responses", QStringLiteral("响应定义"));
  add("security", QStringLiteral("认证"));
  add("warnings", QStringLiteral("来源 / 转换提示"));
  add("raw", QStringLiteral("原始定义"));
  renderTab(tabs_->currentIndex());
  if (examples_) {
    bool has = d.value("bodyExample").isString() &&
               usableExample(d.value("bodyExample"));
    for (const auto &p : d.value("parameters").toArray())
      has |= usableParameterExample(p.toObject());
    for (const auto &value : d.value("formExamples").toArray()) {
      const auto formRow = value.toObject();
      const auto key = formRow.value("key").toString();
      // formExamples use key/example/kind, not parameter name/schema/default.
      // Do not infer an upload selection from either example or saved value.
      has |= !key.isEmpty() && formRow.value("kind") != "file" &&
             !workflowUi::sensitive(key) &&
             formRow.value("example").isString() &&
             usableExample(formRow.value("example"));
    }
    examples_->setEnabled(has);
  }
}
void HttpDocumentationView::renderTab(int index) {
  auto *page = tabs_->widget(index);
  if (!page || page->property("rendered").toBool())
    return;
  page->setProperty("rendered", true);
  const auto section = page->property("section").toString();
  QWidget *content = nullptr;
  if (section == "raw")
    content = plain(QString::fromUtf8(QJsonDocument(documentation_).toJson()));
  else if (section == "security")
    content = plain(QStringLiteral("文档认证要求（不是已认证状态）：\n") +
                    openapi::plainDetails(documentation_, "security") + "\n" +
                    openapi::plainDetails(documentation_, "securitySchemes"));
  else if (section == "description")
    content = plain(documentation_.value(section).toString());
  else if (section == "warnings")
    content = plain(QStringLiteral("定义来源（只读）：%1\n\n转换提示：\n%2")
                        .arg(documentation_.value("source").toString(),
                             openapi::plainDetails(documentation_, section)));
  else if (section == "parameters") {
    const auto parameters = documentation_.value(section).toArray();
    content = parameters.isEmpty()
                  ? static_cast<QWidget *>(label(QStringLiteral(
                        "文档未声明请求参数；不会自动填入调试值。")))
                  : parameterTable(parameters);
  } else if (documentation_.value(section).toObject().isEmpty())
    content = label(
        section == "responses"
            ? QStringLiteral("文档未提供响应模型或示例；此处没有实际响应。发送"
                             "后的响应在调试模式查看。")
            : QStringLiteral("文档未声明请求体或示例；不会自动填入Body。"));
  else
    content = tree(documentation_.value(section), section);
  auto *layout = new QVBoxLayout(page);
  layout->setContentsMargins(0, 0, 0, 0);
  auto *sectionHeading = label(
      section == "parameters" ? QStringLiteral("请求参数 · 只读定义")
      : section == "requestBody"
          ? QStringLiteral("请求体 · 模型 / 媒体类型 / 文档示例")
      : section == "responses"
          ? QStringLiteral("响应定义 · 状态码 / 模型 / 文档示例（非实际响应）")
      : section == "description" ? QStringLiteral("接口描述")
      : section == "security"
          ? QStringLiteral("文档认证要求 · 与当前业务认证分开")
      : section == "raw" ? QStringLiteral("原始定义快照 · 只读")
                         : QStringLiteral("关联来源与转换说明 · 只读"));
  sectionHeading->setObjectName("httpDocumentationSectionHeading");
  sectionHeading->setFont(design::font(18, false, true));
  layout->addWidget(sectionHeading);
  if (section == "parameters") {
    if (auto *table = qobject_cast<QTableView *>(content)) {
      // Measure after parenting so the inherited font/header style is applied.
      layout->addWidget(table);
      table->ensurePolished();
      table->horizontalHeader()->ensurePolished();
      const int rowsHeight = qMin(table->model()->rowCount(), 8) *
                             table->verticalHeader()->defaultSectionSize();
      const int chromeHeight =
          table->horizontalHeader()->sizeHint().height() +
          table->horizontalScrollBar()->sizeHint().height() +
          2 * table->frameWidth();
      table->setMaximumHeight(qMin(360, rowsHeight + chromeHeight));
      layout->addStretch(1);
    } else {
      layout->addWidget(content);
      layout->addStretch(1);
    }
  } else {
    layout->addWidget(content, 1);
  }
}
void HttpDocumentationView::setRequestAddress(const QString &method,
                                              const QString &url) {
  if (documentation_.isEmpty())
    return;
  const auto d = documentation_;
  const bool changed = method != d.value("method").toString() ||
                       url != d.value("importedUrl").toString(url);
  notice_->setText(
      (changed ? QStringLiteral("当前请求地址与导入定义不同。\n") : QString()) +
      QStringLiteral("只读定义快照 · 文档版本 %1 · 文档示例不是实际响应")
          .arg(d.value("version").toString()));
}
} // namespace portbridge
