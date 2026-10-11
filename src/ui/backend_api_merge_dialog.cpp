#include "backend_api_merge_dialog.hpp"
#include "backend_api_dialog_style.hpp"
#include "backend_api_merge.hpp"
#include "design_widgets.hpp"
#include "http_project_store.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
namespace portbridge {
namespace {
QString changeLabel(const QJsonObject &change) {
  const auto action = change.value("action").toString();
  return action.startsWith(QStringLiteral("仅说明"))
             ? QStringLiteral("转换不可用（仅说明），本地保留")
             : action;
}
QString displayValue(const QJsonValue &v) {
  if (v.isUndefined())
    return QStringLiteral("（无）");
  auto text = QString::fromUtf8(
      QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact));
  return text.mid(1, text.size() - 2).left(320);
}
void differences(const QJsonValue &oldValue, const QJsonValue &newValue,
                 const QString &path, QStringList &lines, int depth = 0) {
  if (oldValue == newValue || lines.size() >= 200 || depth > 32)
    return;
  if (oldValue.isObject() && newValue.isObject()) {
    const auto a = oldValue.toObject(), b = newValue.toObject();
    QStringList keys = a.keys();
    for (const auto &k : b.keys())
      if (!keys.contains(k))
        keys << k;
    for (const auto &k : keys)
      if (k != "fingerprint" && k != "importedUrl")
        differences(a.value(k), b.value(k),
                    path.isEmpty() ? k : path + " / " + k, lines, depth + 1);
  } else if (oldValue.isArray() && newValue.isArray()) {
    const auto a = oldValue.toArray(), b = newValue.toArray();
    for (int i = 0; i < std::max(a.size(), b.size()) && lines.size() < 200; ++i)
      differences(i < a.size() ? a[i] : QJsonValue(QJsonValue::Undefined),
                  i < b.size() ? b[i] : QJsonValue(QJsonValue::Undefined),
                  path + " / " + QString::number(i), lines, depth + 1);
  } else
    lines << QStringLiteral("%1\n  原：%2\n  新：%3")
                 .arg(path, displayValue(oldValue), displayValue(newValue));
}
} // namespace
bool confirmBackendApiMerge(QWidget *parent, HttpProjectStore *store,
                            const QJsonObject &document, QString *error,
                            const std::function<bool()> &idle) {
  const auto project = store->projectId(), environment = store->environmentId();
  const auto revision = store->revision();
  // The displayed defaults are the only initial policy. Incoming presets must
  // never silently select an overwrite or an operationId move.
  auto candidate = document;
  candidate["backendApiMergeOptions"] = QJsonObject{{"matchOperationId", false},
                                                    {"name", "keep"},
                                                    {"folder", "keep"},
                                                    {"address", "keep"},
                                                    {"parameters", "keep"},
                                                    {"body", "keep"},
                                                    {"auth", "keep"}};
  auto plan = openapi::mergePlan(store->requests(), project, candidate);
  if (!plan.error.isEmpty()) {
    if (error)
      *error = plan.error;
    return false;
  }
  QDialog dialog(parent);
  dialog.setObjectName("backendApiMergeDialog");
  dialog.setWindowTitle(candidate.contains("backendApiSourceSnapshot")
                            ? QStringLiteral("确认更新后端接口")
                            : QStringLiteral("预览接口定义差异"));
  styleBackendDialog(&dialog, parent);
  auto *layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(18, 16, 18, 16);
  layout->setSpacing(10);
  auto *heading = new QLabel(QStringLiteral("核对差异与本地影响"));
  heading->setObjectName("backendApiMergeHeading");
  heading->setProperty("heading", true);
  heading->setFont(design::font(20, false, true));
  layout->addWidget(heading);
  // Upper context/policies may scroll; they must never consume the change list.
  auto *contextScroll = new QScrollArea;
  contextScroll->setObjectName("backendApiMergeContextContent");
  contextScroll->setWidgetResizable(true);
  contextScroll->setFrameShape(QFrame::NoFrame);
  contextScroll->setMinimumHeight(80);
  contextScroll->setMaximumHeight(240);
  auto *contextContent = new QWidget;
  auto *contextLayout = new QVBoxLayout(contextContent);
  contextLayout->setContentsMargins(0, 0, 0, 0);
  contextLayout->setSpacing(10);
  contextScroll->setWidget(contextContent);
  layout->addWidget(contextScroll);
  auto *source = new QLabel(QStringLiteral("当前项目：%1\n定义来源：%2")
                                .arg(store->project().value("name").toString(),
                                     candidate.value("backendApiSourceSnapshot")
                                         .toObject()
                                         .value("source")
                                         .toString()));
  source->setObjectName("backendApiMergeSource");
  source->setTextFormat(Qt::PlainText);
  source->setWordWrap(true);
  source->setTextInteractionFlags(Qt::TextSelectableByMouse);
  source->setProperty("auxiliary", true);
  source->setMaximumHeight(64);
  source->setToolTip(source->text());
  if (!candidate.contains("backendApiSourceSnapshot"))
    source->setText(QStringLiteral("当前项目：%1 · 所选导入定义")
                        .arg(store->project().value("name").toString()));
  contextLayout->addWidget(source);
  auto *summary = new QLabel(
      QStringLiteral("合并到“%1”：新增%2 · 更新说明%3 · 无变更%4 · 本地保留%5")
          .arg(store->project().value("name").toString())
          .arg(plan.added)
          .arg(plan.updated)
          .arg(plan.unchanged)
          .arg(plan.retained));
  summary->setObjectName("backendApiMergeSummary");
  summary->setWordWrap(true);
  summary->setTextFormat(Qt::PlainText);
  contextLayout->addWidget(summary);
  auto *notice = new QLabel(
      QStringLiteral("默认仅更新所选说明；名称、分类、地址/方法、参数/请求头、"
                     "Body、认证全部保留本地。运行值、断言与提取规则保留。"));
  notice->setObjectName("backendApiMergeLocalImpact");
  notice->setWordWrap(true);
  notice->setTextFormat(Qt::PlainText);
  contextLayout->addWidget(notice);
  auto *advanced =
      new QGroupBox(QStringLiteral("高级更新策略 · 默认全部保留本地"));
  advanced->setObjectName("backendApiMergeAdvancedPolicies");
  advanced->setCheckable(true);
  advanced->setChecked(false);
  auto *advancedLayout = new QVBoxLayout(advanced);
  auto *policyScroll = new QScrollArea;
  policyScroll->setObjectName("backendApiMergePolicyContent");
  policyScroll->setWidgetResizable(true);
  policyScroll->setFrameShape(QFrame::NoFrame);
  policyScroll->setMinimumHeight(80);
  policyScroll->setMaximumHeight(160);
  auto *policyContent = new QWidget;
  auto *policies = new QFormLayout(policyContent);
  policies->setRowWrapPolicy(QFormLayout::WrapLongRows);
  policies->setSpacing(10);
  policyScroll->setWidget(policyContent);
  advancedLayout->addWidget(policyScroll);
  policyScroll->hide();
  QObject::connect(advanced, &QGroupBox::toggled, &dialog, [=](bool open) {
    policyScroll->setVisible(open);
    contextLayout->activate();
    if (open)
      contextScroll->ensureWidgetVisible(advanced, 0, 0);
  });
  auto *match = new QCheckBox(
      QStringLiteral("按唯一 operationId 匹配路径移动（仍须核对地址）"));
  match->setObjectName("backendApiMergeMatchOperationId");
  policies->addRow(match);
  QList<QPair<QString, QComboBox *>> choices;
  for (const auto &entry : QList<QPair<QString, QString>>{
           {"name", QStringLiteral("名称")},
           {"folder", QStringLiteral("分类")},
           {"address", QStringLiteral("地址和方法")},
           {"parameters", QStringLiteral("参数与请求头")},
           {"body", QStringLiteral("Body")},
           {"auth", QStringLiteral("认证配置")}}) {
    auto *combo = new QComboBox;
    combo->setObjectName("backendApiMergePolicy-" + entry.first);
    combo->addItem(QStringLiteral("保留本地"), "keep");
    combo->addItem(QStringLiteral("仅更新本地未编辑的字段；冲突保留"), "safe");
    combo->addItem(QStringLiteral("采用远端定义（覆盖此组本地设置）"),
                   "remote");
    combo->setAccessibleName(entry.second + QStringLiteral("更新策略"));
    choices.append({entry.first, combo});
    policies->addRow(entry.second, combo);
  }
  contextLayout->addWidget(advanced);
  auto *conflictsLabel = new QLabel;
  conflictsLabel->setWordWrap(true);
  conflictsLabel->setObjectName("backendApiMergeConflicts");
  conflictsLabel->setProperty("auxiliary", true);
  contextLayout->addWidget(conflictsLabel);
  auto *selected = new QLabel;
  selected->setObjectName("backendApiMergeSelectedOperation");
  selected->setAccessibleName(QStringLiteral("当前核对的接口方法与路径"));
  selected->setTextFormat(Qt::PlainText);
  selected->setWordWrap(true);
  selected->setMaximumHeight(48);
  selected->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(selected);
  // Keep rows and their diff side by side, including at the 740x480 minimum.
  auto *splitter = new QSplitter(Qt::Horizontal);
  splitter->setObjectName("backendApiMergeChangesAndDetails");
  splitter->setChildrenCollapsible(false);
  splitter->setMinimumHeight(156);
  auto *table = new QTableWidget(plan.changes.size(), 4);
  table->setObjectName("backendApiMergeChanges");
  table->setHorizontalHeaderLabels(
      {QStringLiteral("变更"), QStringLiteral("方法"), QStringLiteral("路径"),
       QStringLiteral("来源")});
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setAccessibleName(QStringLiteral("接口定义变更与保留状态"));
  table->setWordWrap(false);
  table->verticalHeader()->hide();
  table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
  table->setColumnWidth(0, 120);
  table->horizontalHeader()->setSectionResizeMode(
      1, QHeaderView::ResizeToContents);
  table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
  table->setColumnWidth(3, 100);
  table->setMinimumWidth(280);
  table->setMinimumHeight(156);
  table->verticalHeader()->setDefaultSectionSize(38);
  for (int i = 0; i < plan.changes.size(); ++i) {
    const auto c = plan.changes[i].toObject();
    const QStringList keys = {"action", "method", "path", "source"};
    for (int j = 0; j < keys.size(); ++j) {
      auto *item = new QTableWidgetItem(j == 0 ? changeLabel(c)
                                               : c.value(keys[j]).toString());
      item->setToolTip(item->text());
      table->setItem(i, j, item);
    }
  }
  auto *tabs = new QTabWidget;
  tabs->setMinimumWidth(280);
  auto *before = new QPlainTextEdit, *after = new QPlainTextEdit;
  before->setReadOnly(true);
  after->setReadOnly(true);
  before->setObjectName("backendApiMergeBefore");
  after->setObjectName("backendApiMergeAfter");
  auto *delta = new QPlainTextEdit;
  delta->setObjectName("backendApiMergeDifference");
  delta->setReadOnly(true);
  tabs->addTab(delta, QStringLiteral("变更字段"));
  tabs->addTab(before, QStringLiteral("原说明"));
  tabs->addTab(after, QStringLiteral("新说明"));
  splitter->addWidget(table);
  splitter->addWidget(tabs);
  layout->addWidget(splitter, 1);
  QJsonObject shownBefore, shownAfter;
  bool beforeRendered = false, afterRendered = false;
  auto renderRaw = [&] {
    const int row = table->currentRow();
    if (row < 0 || row >= plan.changes.size())
      return;
    const auto change = plan.changes[row].toObject();
    if (tabs->currentWidget() == before) {
      const auto value = change.value("before").toObject();
      if (!beforeRendered || value != shownBefore) {
        shownBefore = value;
        beforeRendered = true;
        before->setPlainText(QString::fromUtf8(QJsonDocument(value).toJson()));
      }
    } else if (tabs->currentWidget() == after) {
      const auto value = change.value("after").toObject();
      if (!afterRendered || value != shownAfter) {
        shownAfter = value;
        afterRendered = true;
        after->setPlainText(QString::fromUtf8(QJsonDocument(value).toJson()));
      }
    }
  };
  QObject::connect(tabs, &QTabWidget::currentChanged, &dialog, renderRaw);
  auto showDetails = [&](int row) {
    if (row < 0 || row >= plan.changes.size()) {
      selected->setText(QStringLiteral("未选择接口"));
      selected->setToolTip({});
      beforeRendered = afterRendered = false;
      delta->clear();
      before->clear();
      after->clear();
      return;
    }
    const auto c = plan.changes[row].toObject();
    selected->setText(
        QStringLiteral("当前核对：%1  %2")
            .arg(c.value("method").toString(), c.value("path").toString()));
    selected->setToolTip(selected->text());
    QStringList lines;
    differences(c.value("before"), c.value("after"), {}, lines);
    differences(c.value("executionBefore"), c.value("executionAfter"),
                QStringLiteral("执行配置"), lines);
    for (const auto &entry : plan.conflicts) {
      const auto conflict = entry.toObject();
      if (conflict.value("requestId") == c.value("requestId"))
        lines << QStringLiteral("冲突保留本地：%1")
                     .arg(conflict.value("field").toString());
    }
    if (c.value("action").toString().endsWith(QStringLiteral("本地保留")))
      delta->setPlainText(
          changeLabel(c) +
          QStringLiteral("。本地请求及说明保持原样，不删除。") +
          (c.value("action").toString().startsWith(
               QStringLiteral("当前定义未返回"))
               ? QStringLiteral("当前定义未返回不代表业务端点已下线。")
               : QString()));
    else
      delta->setPlainText(
          lines.isEmpty()
              ? QStringLiteral("说明无语义变更。")
              : lines.join('\n') +
                    (lines.size() >= 200
                         ? QStringLiteral(
                               "\n差异最多预览200项；完整内容见原/新说明。")
                         : QString()));
    renderRaw();
  };
  QObject::connect(table, &QTableWidget::currentCellChanged, &dialog,
                   [&](int row, int, int, int) { showDetails(row); });
  auto *actions = new QDialogButtonBox;
  auto *apply =
      actions->addButton(candidate.contains("backendApiSourceSnapshot")
                             ? QStringLiteral("确认更新")
                             : QStringLiteral("确认合并"),
                         QDialogButtonBox::AcceptRole);
  apply->setObjectName("backendApiMergeApply");
  apply->setProperty("primary", true);
  apply->setDefault(true);
  auto *cancel =
      actions->addButton(QStringLiteral("取消"), QDialogButtonBox::RejectRole);
  cancel->setObjectName("backendApiMergeCancel");
  layout->addWidget(actions);
  auto recompute = [&] {
    const auto selectedRow = table->currentRow();
    QJsonObject options{{"matchOperationId", match->isChecked()}};
    for (const auto &choice : choices)
      options[choice.first] = choice.second->currentData().toString();
    const bool changed =
        candidate.value("backendApiMergeOptions").toObject() != options;
    if (changed) {
      candidate["backendApiMergeOptions"] = options;
      plan = openapi::mergePlan(store->requests(), project, candidate);
    }
    QStringList changedGroups;
    for (const auto &choice : choices)
      if (choice.second->currentData().toString() != "keep")
        changedGroups << choice.second->accessibleName().replace(
                             QStringLiteral("更新策略"), QString()) +
                             QStringLiteral("：") +
                             (choice.second->currentData().toString() ==
                                      "remote"
                                  ? QStringLiteral("远端覆盖")
                                  : QStringLiteral("仅更新未编辑字段"));
    if (match->isChecked())
      changedGroups << QStringLiteral(
          "已启用 operationId 路径移动匹配，须核对地址");
    notice->setText(
        changedGroups.isEmpty()
            ? QStringLiteral("默认仅更新所选说明；名称、分类、地址/方法、参数/"
                             "请求头、Body、认证全部保留本地。运行值、断言与提"
                             "取规则保留。")
            : QStringLiteral(
                  "执行配置影响：%"
                  "1\n请在变更字段中核对覆盖；运行值、断言与提取规则仍保留。")
                  .arg(changedGroups.join(QStringLiteral("；"))));
    conflictsLabel->setText(
        !plan.error.isEmpty() ? plan.error
        : plan.conflicts.isEmpty()
            ? QStringLiteral("未返回、转换不可用、未选中的接口保留本地；不删除"
                             "请求，不发送业务调用。")
            : QStringLiteral("本地冲突 %1 项 · "
                             "仅更新未编辑字段时保留冲突；采用远端需明确选择。")
                  .arg(plan.conflicts.size()));
    apply->setEnabled(plan.error.isEmpty());
    if (changed) {
      table->setRowCount(plan.changes.size());
      for (int i = 0; i < plan.changes.size(); ++i) {
        const auto c = plan.changes[i].toObject();
        const QStringList keys = {"action", "method", "path", "source"};
        for (int j = 0; j < keys.size(); ++j) {
          auto *item = new QTableWidgetItem(
              j == 0 ? changeLabel(c) : c.value(keys[j]).toString());
          item->setToolTip(item->text());
          table->setItem(i, j, item);
        }
      }
    }
    summary->setText(
        QStringLiteral("项目“%1”：新增%2 · 更新%3 · 无变更%4 · 本地保留%5")
            .arg(store->project().value("name").toString())
            .arg(plan.added)
            .arg(plan.updated)
            .arg(plan.unchanged)
            .arg(plan.retained));
    if (candidate.contains("backendApiSourceSnapshot"))
      summary->setText(summary->text() +
                       QStringLiteral("\n定义未返回%1 · 转换不可用（仅说明）%2 "
                                      "· 未选中%3（均保留本地，不删除）")
                           .arg(plan.removed)
                           .arg(plan.unavailable)
                           .arg(plan.unselected));
    if (table->rowCount()) {
      const auto row =
          std::max(0, std::min(selectedRow, table->rowCount() - 1));
      QSignalBlocker block(table);
      table->selectRow(row);
      showDetails(row);
    } else {
      showDetails(-1);
    }
  };
  recompute();
  QObject::connect(match, &QCheckBox::toggled, &dialog, recompute);
  for (const auto &choice : choices)
    QObject::connect(choice.second, &QComboBox::currentIndexChanged, &dialog,
                     recompute);
  QObject::connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
  QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
  const auto available = dialog.screen()->availableGeometry().size();
  dialog.resize(std::min(1000, available.width() - 40),
                std::min(760, available.height() - 60));
  dialog.setMinimumSize(740, 480);
  splitter->setSizes({420, 520});
  if (table->rowCount())
    table->selectRow(0);
  if (dialog.exec() != QDialog::Accepted) {
    if (error)
      *error = QStringLiteral("已取消合并，项目未更新。");
    return false;
  }
  if (idle && !idle()) {
    if (error)
      *error = QStringLiteral("确认期间出现新的通信活动，未合并。");
    return false;
  }
  return store->mergeBackendApi(candidate, project, environment, revision,
                                error);
}
} // namespace portbridge
