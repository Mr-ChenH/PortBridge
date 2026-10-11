#include "backend_api_import_dialog.hpp"
#include "backend_api_dialog_style.hpp"
#include "backend_api_discovery.hpp"
#include "backend_api_merge_dialog.hpp"
#include "background_worker.hpp"
#include "design_widgets.hpp"
#include "http_documentation_view.hpp"
#include "http_project_store.hpp"
#include "http_template_preview.hpp"
#include <QAbstractTableModel>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <mutex>
namespace portbridge {
namespace {
QLabel *label(const QString &s, const char *id = nullptr) {
  auto *w = new QLabel(s);
  w->setWordWrap(true);
  w->setTextFormat(Qt::PlainText);
  if (id)
    w->setObjectName(id);
  return w;
}
QPushButton *button(const QString &s, const char *id = nullptr) {
  auto *w = new QPushButton(s);
  w->setMinimumHeight(36);
  if (id)
    w->setObjectName(id);
  w->setAutoDefault(false);
  return w;
}
QLineEdit *input(const char *id, int limit = 4096) {
  auto *w = new QLineEdit;
  w->setObjectName(id);
  w->setMaxLength(limit);
  w->setMinimumHeight(36);
  return w;
}
QScrollArea *scrollPage(QWidget *child) {
  auto *w = new QScrollArea;
  w->setWidget(child);
  w->setWidgetResizable(true);
  w->setFrameShape(QFrame::NoFrame);
  return w;
}
struct ProjectPublication {
  std::mutex mutex;
  QJsonObject document;
  QString error;
  quint64 generation = 0;
  bool ready = false;
};
class Operations final : public QAbstractTableModel {
public:
  openapi::Document document;
  QSet<int> selected, existingRows;
  bool updating = false;
  std::function<void()> selectionChanged;
  int rowCount(const QModelIndex &p = {}) const override {
    return p.isValid() ? 0 : document.operations.size();
  }
  int columnCount(const QModelIndex &p = {}) const override {
    return p.isValid() ? 0 : 5;
  }
  QVariant headerData(int n, Qt::Orientation o, int role) const override {
    if (o == Qt::Horizontal && role == Qt::DisplayRole)
      return QStringList{QStringLiteral("选择"), QStringLiteral("方法"),
                         QStringLiteral("路径"), QStringLiteral("名称"),
                         QStringLiteral("状态")}
          .value(n);
    return {};
  }
  QVariant data(const QModelIndex &index,
                int role = Qt::DisplayRole) const override {
    if (!index.isValid() || index.row() >= document.operations.size())
      return {};
    const auto &op = document.operations[index.row()];
    if (role == Qt::CheckStateRole && index.column() == 0)
      return selected.contains(index.row()) ? Qt::Checked : Qt::Unchecked;
    if (role == Qt::ToolTipRole)
      return op.method + ' ' + op.path + '\n' + op.name + '\n' +
             op.warnings.join('\n');
    if (role == Qt::DisplayRole) {
      if (index.column() == 1)
        return op.method;
      if (index.column() == 2)
        return op.path;
      if (index.column() == 3)
        return op.name;
      if (index.column() == 4) {
        const auto status = op.importable
                                ? (op.documentation.value("deprecated").toBool()
                                       ? QStringLiteral("可导入 · 已弃用")
                                       : QStringLiteral("可导入"))
                                : QStringLiteral("仅说明");
        return updating ? (existingRows.contains(index.row())
                               ? QStringLiteral("已有 · ")
                               : QStringLiteral("新增 · ")) +
                              status
                        : status;
      }
    }
    return {};
  }
  Qt::ItemFlags flags(const QModelIndex &i) const override {
    auto f = QAbstractTableModel::flags(i);
    if (i.isValid() && i.column() == 0) {
      if (document.operations[i.row()].importable)
        f |= Qt::ItemIsUserCheckable;
      else
        f &= ~Qt::ItemIsEnabled;
    }
    return f;
  }
  bool setData(const QModelIndex &i, const QVariant &value, int role) override {
    if (!i.isValid() || i.row() >= document.operations.size() ||
        role != Qt::CheckStateRole || i.column() != 0 ||
        !document.operations[i.row()].importable)
      return false;
    if (value.toInt() == Qt::Checked) {
      if (!selected.contains(i.row()) && selected.size() >= 512)
        return false;
      selected.insert(i.row());
    } else
      selected.remove(i.row());
    emit dataChanged(i, i, {Qt::CheckStateRole});
    if (selectionChanged)
      selectionChanged();
    return true;
  }
  void selectRows(const QVector<int> &rows, bool checked) {
    // One notification for a complete action, rather than filtering and
    // recounting the document after every individual checkbox.
    for (const int row : rows) {
      if (row < 0 || row >= document.operations.size() ||
          !document.operations[row].importable)
        continue;
      if (!checked)
        selected.remove(row);
      else if (selected.size() < 512)
        selected.insert(row);
    }
    if (rowCount())
      emit dataChanged(index(0, 0), index(rowCount() - 1, 0),
                       {Qt::CheckStateRole});
    if (selectionChanged)
      selectionChanged();
  }
  void setDocument(const openapi::Document &d) {
    beginResetModel();
    document = d;
    selected.clear();
    existingRows.clear();
    endResetModel();
    if (selectionChanged)
      selectionChanged();
  }
};
class Filter final : public QSortFilterProxyModel {
public:
  QString search, tag;
  int mode = 0;
  explicit Filter(QObject *parent) : QSortFilterProxyModel(parent) {}
  void refresh() { invalidateFilter(); }

protected:
  bool filterAcceptsRow(int row, const QModelIndex &) const override {
    const auto *m = static_cast<Operations *>(sourceModel());
    const auto &op = m->document.operations[row];
    const auto tags = op.documentation.value("tags").toArray();
    QStringList values;
    for (const auto &v : tags)
      values << v.toString();
    return (search.isEmpty() ||
            (op.method + ' ' + op.path + ' ' + op.name + ' ' + values.join(' '))
                .contains(search, Qt::CaseInsensitive)) &&
           (tag.isEmpty() || tags.contains(tag)) &&
           (mode == 0 || (mode == 1 && op.importable) ||
            (mode == 2 && !op.importable) ||
            (mode == 3 && m->selected.contains(row)));
  }
};
} // namespace
struct BackendApiImportDialog::Impl {
  BackendApiImportDialog *q;
  BackendApiDiscovery *discovery;
  std::function<QJsonObject()> contextProvider;
  std::function<int()> remaining;
  HttpProjectStore *store = nullptr;
  QComboBox *destination = nullptr;
  bool mergeCurrent = false, refreshMode = false;
  std::function<bool(const QJsonObject &, QString *)> submit;
  QJsonObject context;
  QStackedWidget *steps, *sources;
  QVector<QPushButton *> stepButtons;
  QComboBox *sourceKind, *preset, *authentication, *group, *filter, *tag,
      *targetMode, *server, *folderMode;
  QLineEdit *documentUrl, *serviceUrl, *file, *token, *username, *password, *ca,
      *projectName, *environmentName, *base, *folderName, *search;
  QPlainTextEdit *custom, *headers, *candidates;
  QTableWidget *serverVariables;
  QSpinBox *timeout;
  QGroupBox *access;
  QLabel *status, *footer, *summary, *count, *groupStatus, *importSummary,
      *workflowContext;
  QProgressBar *progress;
  QPushButton *primary, *back, *cancel, *groupFetch, *selectVisible,
      *clearVisible;
  QCheckBox *confirmed, *externalEnabled;
  QLineEdit *externalOrigins, *externalRoots;
  QWidget *groupBar, *listPanel, *previewHost;
  QSplitter *previewSplitter;
  QTabWidget *compact;
  QVBoxLayout *previewLayout;
  QTableView *table;
  HttpDocumentationView *details;
  Operations *model;
  Filter *proxy;
  QJsonArray groups;
  QHash<QString, openapi::Document> cache;
  qsizetype cacheBytes = 0;
  detail::BackgroundWorker projectWorker;
  std::shared_ptr<ProjectPublication> projectPublication =
      std::make_shared<ProjectPublication>();
  std::shared_ptr<std::atomic<quint64>> projectGeneration =
      std::make_shared<std::atomic<quint64>>(0);
  QTimer projectPoll;
  bool preparing = false;
  QGroupBox *advanced;
  QWidget *advancedContent;
  QGroupBox *importAdvanced;
  QWidget *importAdvancedContent;
  bool ready = false, committing = false, narrow = false;
  int step = 0, previousGroup = -1;
  QString credentialOrigin, declaredSource;
  Impl(BackendApiImportDialog *owner, ProtocolDebugSession *session,
       std::function<QJsonObject()> c, std::function<int()> r,
       std::function<bool(const QJsonObject &, QString *)> s,
       HttpProjectStore *storeIn, bool mergeIn)
      : q(owner), discovery(new BackendApiDiscovery(session, owner)),
        contextProvider(std::move(c)), remaining(std::move(r)), store(storeIn),
        mergeCurrent(mergeIn), refreshMode(mergeIn && storeIn),
        submit(std::move(s)), context(contextProvider()) {
    build();
    projectPoll.setInterval(20);
    QObject::connect(&projectPoll, &QTimer::timeout, q, [this] {
      QJsonObject document;
      QString error;
      quint64 token = 0;
      {
        std::lock_guard<std::mutex> lock(projectPublication->mutex);
        if (!projectPublication->ready)
          return;
        document = std::move(projectPublication->document);
        error = std::move(projectPublication->error);
        token = projectPublication->generation;
        projectPublication->ready = false;
      }
      if (!preparing || token != projectGeneration->load())
        return;
      preparing = false;
      projectPoll.stop();
      if (contextProvider() != context)
        error = QStringLiteral("项目/环境已变更，本次导入未提交。");
      if (!error.isEmpty() || document.isEmpty()) {
        update();
        footer->setText(error);
        return;
      }
      if (mergeCurrent) {
        document["backendApiMerge"] = true;
        document["mergeContext"] = context;
      }
      committing = true;
      update();
      const bool ok = submit && submit(document, &error);
      committing = false;
      if (ok)
        q->accept();
      else {
        context = contextProvider();
        update();
        footer->setText(error);
      }
    });
    QObject::connect(discovery, &BackendApiDiscovery::changed, q, [this] {
      status->setText(discovery->status());
      update();
    });
    QObject::connect(
        discovery, &BackendApiDiscovery::finished, q,
        [this](const QString &error) {
          if (!error.isEmpty()) {
            status->setText(error);
            footer->setText(error);
            ready = false;
            if (error.contains("401") || error.contains("403")) {
              advanced->setChecked(true);
              access->setChecked(true);
            }
            update();
            return;
          }
          if (contextProvider() != context) {
            status->setText(
                QStringLiteral("项目/环境已变更，请关闭窗口重新获取。"));
            ready = false;
            update();
            return;
          }
          ready = true;
          details->setDocumentation({});
          if (!discovery->groups().isEmpty()) {
            groups = discovery->groups();
            QSignalBlocker block(group);
            group->clear();
            for (const auto &v : groups) {
              const auto o = v.toObject();
              group->addItem(o.value("name").toString(), o.value("url"));
            }
            previousGroup = 0;
            model->setDocument({});
            summary->setText(
                QStringLiteral("发现 %1 个分组；预览页选择后点击读取分组。")
                    .arg(groups.size()));
          } else {
            auto doc = discovery->document();
            model->setDocument(doc);
            if (refreshMode)
              selectForUpdate();
            projectName->setText(doc.title);
            QString why;
            if (!doc.operations.isEmpty()) {
              const auto url = openapi::serverUrl(doc.operations.first(),
                                                  doc.source, 0, {}, &why);
              if (why.isEmpty())
                base->setText(url);
            }
            if (!groups.isEmpty()) {
              // Each document was already bounded during background parsing.
              // Avoid serializing all operation metadata again on the GUI.
              const auto cost = doc.metadataBytes;
              if (cacheBytes + cost > 16 * 1024 * 1024) {
                cache.clear();
                cacheBytes = 0;
              }
              cache[group->currentData().toString()] = doc;
              cacheBytes += cost;
            }
            summary->setText(
                QStringLiteral("%1 · %2 · %3 个接口；选择后导入，不发送。")
                    .arg(doc.title, doc.version)
                    .arg(doc.operations.size()));
            populateTags();
            populateServers();
          }
          groupStatus->setText(QStringLiteral("已读取定义 / 分组目录"));
          status->setText(discovery->status());
          update();
          if (step == 0)
            go(1);
        });
  }
  void build() {
    auto *root = new QVBoxLayout(q);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);
    auto *title = label(refreshMode ? QStringLiteral("更新接口定义")
                                    : QStringLiteral("导入接口定义"));
    title->setProperty("heading", true);
    title->setFont(design::font(20, false, true));
    root->addWidget(title);
    auto *intro = label(
        refreshMode
            ? QStringLiteral(
                  "读取当前项目的定义来源，选择接口，预览本地影响后确认更新。")
            : QStringLiteral("读取定义 → 选择接口 → 核对目标并导入"));
    intro->setProperty("auxiliary", true);
    root->addWidget(intro);
    workflowContext = label({}, "backendApiWorkflowContext");
    workflowContext->setProperty("auxiliary", true);
    workflowContext->setTextInteractionFlags(Qt::TextSelectableByMouse);
    workflowContext->setMaximumHeight(72);
    root->addWidget(workflowContext);
    auto *stepRow = new QHBoxLayout;
    for (int i = 0; i < 3; ++i) {
      auto *b = button(QStringLiteral("%1  %2").arg(i + 1).arg(
          QStringList{QStringLiteral("来源"), QStringLiteral("选择接口"),
                      QStringLiteral("确认导入")}[i]));
      b->setObjectName(QStringLiteral("backendApiStep-%1").arg(i));
      b->setAccessibleName(b->text());
      stepButtons << b;
      if (refreshMode && i == 2)
        b->hide();
      if (refreshMode && i == 1)
        b->setText(QStringLiteral("2  选择接口与预览差异"));
      stepRow->addWidget(b);
      QObject::connect(b, &QPushButton::clicked, q, [this, i] {
        if (i <= step && !discovery->busy() && !preparing && !committing)
          go(i);
      });
    }
    root->addLayout(stepRow);
    steps = new QStackedWidget;
    steps->setObjectName("backendApiSteps");
    root->addWidget(steps, 1);
    buildSource();
    buildPreview();
    buildImport();
    progress = new QProgressBar;
    progress->setRange(0, 0);
    progress->setMaximumHeight(6);
    root->addWidget(progress);
    auto *actions = new QHBoxLayout;
    footer = label({}, "backendApiFooterStatus");
    footer->setMinimumWidth(0);
    footer->setProperty("auxiliary", true);
    actions->addWidget(footer, 1);
    cancel = button(QStringLiteral("取消"), "backendApiCancel");
    back = button(QStringLiteral("上一步"), "backendApiBack");
    primary = button(QStringLiteral("获取定义"), "backendApiFetch");
    primary->setProperty("primary", true);
    actions->addWidget(cancel);
    actions->addWidget(back);
    actions->addWidget(primary);
    root->addLayout(actions);
    QObject::connect(cancel, &QPushButton::clicked, q, &QDialog::reject);
    QObject::connect(back, &QPushButton::clicked, q, [this] { go(step - 1); });
    QObject::connect(primary, &QPushButton::clicked, q, [this] {
      if (preparing) {
        cancelPreparation();
        return;
      }
      if (discovery->busy()) {
        discovery->cancel();
        return;
      }
      if (step == 0) {
        if (ready && !refreshMode)
          go(1);
        else
          fetch();
      } else if (step == 1) {
        if (refreshMode)
          commit();
        else
          go(2);
      } else
        commit();
    });
    model->selectionChanged = [this] {
      if (proxy->mode == 3)
        proxy->refresh();
      update();
    };
    update();
  }
  void buildSource() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 2, 2, 2);
    auto *sourceHeading =
        label(QStringLiteral("接口定义来源"), "backendApiSourceHeading");
    sourceHeading->setProperty("heading", true);
    sourceHeading->setFont(design::font(18, false, true));
    layout->addWidget(sourceHeading);
    sourceKind = new QComboBox;
    sourceKind->setObjectName("backendApiSourceKind");
    sourceKind->setAccessibleName(QStringLiteral("接口定义来源类型"));
    sourceKind->addItems({QStringLiteral("接口定义 URL"),
                          QStringLiteral("本地 JSON / YAML 文件"),
                          QStringLiteral("服务地址")});
    layout->addWidget(sourceKind);
    sources = new QStackedWidget;
    layout->addWidget(sources);
    advanced = new QGroupBox(
        QStringLiteral("更多获取设置（认证、外部引用、获取地址）"));
    advanced->setObjectName("backendApiAdvancedSettings");
    advanced->setCheckable(true);
    advanced->setChecked(false);
    auto *advancedLayout = new QVBoxLayout(advanced);
    advancedContent = new QWidget;
    advancedContent->setObjectName("backendApiAdvancedContent");
    auto *extras = new QVBoxLayout(advancedContent);
    extras->setContentsMargins(0, 0, 0, 0);
    advancedLayout->addWidget(advancedContent);
    advancedContent->setVisible(false);
    QObject::connect(advanced, &QGroupBox::toggled, q, [this](bool visible) {
      advancedContent->setVisible(visible);
    });
    externalEnabled = new QCheckBox(
        QStringLiteral("允许读取外部 $ref（只访问下列来源，不携带文档凭据）"));
    externalEnabled->setObjectName("backendApiExternalEnabled");
    extras->addWidget(externalEnabled);
    externalOrigins = input("backendApiExternalOrigins");
    externalOrigins->setPlaceholderText(QStringLiteral(
        "允许的 HTTP(S) 来源，分号分隔，例如 https://api.example.com:443"));
    externalRoots = input("backendApiExternalRoots");
    externalRoots->setPlaceholderText(
        QStringLiteral("允许的本地目录，分号分隔；按真实路径限制子目录"));
    extras->addWidget(externalOrigins);
    extras->addWidget(externalRoots);
    externalOrigins->setVisible(false);
    externalRoots->setVisible(false);
    QObject::connect(externalEnabled, &QCheckBox::toggled, q,
                     [this](bool enabled) {
                       externalOrigins->setVisible(enabled);
                       externalRoots->setVisible(enabled);
                       invalidate();
                     });
    for (auto *field : {externalOrigins, externalRoots})
      QObject::connect(field, &QLineEdit::textChanged, q,
                       [this] { invalidate(); });
    auto *urlPage = new QWidget;
    auto *urlForm = new QFormLayout(urlPage);
    documentUrl = input("backendApiDocumentUrl");
    documentUrl->setPlaceholderText("http://localhost:8080/v3/api-docs");
    urlForm->addRow(QStringLiteral("接口定义 URL"), documentUrl);
    sources->addWidget(urlPage);
    auto *filePage = new QWidget;
    auto *fileForm = new QFormLayout(filePage);
    auto *fileRow = new QHBoxLayout;
    file = input("backendApiFile");
    auto *choose = button(QStringLiteral("选择文件…"), "backendApiChooseFile");
    fileRow->addWidget(file, 1);
    fileRow->addWidget(choose);
    fileForm->addRow(QStringLiteral("本地定义"), fileRow);
    sources->addWidget(filePage);
    QObject::connect(choose, &QPushButton::clicked, q, [this] {
      const auto p = QFileDialog::getOpenFileName(
          q, QStringLiteral("选择接口定义"), {},
          QStringLiteral("接口定义 (*.json *.yaml *.yml);;所有文件 (*)"));
      if (!p.isEmpty())
        file->setText(p);
    });
    auto *servicePage = new QWidget;
    auto *form = new QFormLayout(servicePage);
    serviceUrl = input("backendApiServiceUrl");
    serviceUrl->setPlaceholderText("http://localhost:8080/app");
    form->addRow(QStringLiteral("服务基址"), serviceUrl);
    preset = new QComboBox;
    preset->setObjectName("backendApiPreset");
    for (const auto &p : QVector<QPair<QString, QString>>{
             {QStringLiteral("常见入口"), "common"},
             {"Spring / Knife4j", "spring"},
             {"FastAPI", "fastapi"},
             {"ASP.NET Core", "aspnet"},
             {"NestJS", "nestjs"},
             {"Gin", "gin"}})
      preset->addItem(p.first, p.second);
    form->addRow(QStringLiteral("框架预设"), preset);
    custom = new QPlainTextEdit;
    custom->setObjectName("backendApiCustomPaths");
    custom->setPlaceholderText(
        QStringLiteral("可选自定义入口，每行一个相对路径，最多12条。"));
    custom->setMaximumHeight(80);
    form->addRow(QStringLiteral("自定义入口"), custom);
    sources->addWidget(servicePage);
    access = new QGroupBox(QStringLiteral("文档访问设置（仅用于获取定义）"));
    access->setObjectName("backendApiAccessSettings");
    access->setCheckable(true);
    access->setChecked(false);
    auto *accessForm = new QFormLayout(access);
    authentication = new QComboBox;
    authentication->setObjectName("backendApiAuthentication");
    authentication->addItems({QStringLiteral("无认证"),
                              QStringLiteral("Bearer Token"),
                              QStringLiteral("Basic Auth")});
    accessForm->addRow(QStringLiteral("文档认证"), authentication);
    token = input("backendApiToken", 16384);
    token->setEchoMode(QLineEdit::Password);
    username = input("backendApiUsername");
    password = input("backendApiPassword", 16384);
    password->setEchoMode(QLineEdit::Password);
    accessForm->addRow("Token", token);
    accessForm->addRow(QStringLiteral("用户名"), username);
    accessForm->addRow(QStringLiteral("密码"), password);
    headers = new QPlainTextEdit;
    headers->setObjectName("backendApiHeaders");
    headers->setPlaceholderText(QStringLiteral("可选请求头，每行 Name: value"));
    headers->setMaximumHeight(80);
    accessForm->addRow(QStringLiteral("请求头"), headers);
    ca = input("backendApiCaFile");
    accessForm->addRow(QStringLiteral("CA 文件"), ca);
    timeout = new QSpinBox;
    timeout->setObjectName("backendApiTimeout");
    timeout->setRange(1, 10000);
    timeout->setValue(10000);
    timeout->setSuffix(" ms");
    accessForm->addRow(QStringLiteral("单次超时"), timeout);
    extras->addWidget(access);
    auto visibility = [this, accessForm] {
      accessForm->setRowVisible(token, authentication->currentIndex() == 1);
      accessForm->setRowVisible(username, authentication->currentIndex() == 2);
      accessForm->setRowVisible(password, authentication->currentIndex() == 2);
    };
    QObject::connect(authentication, &QComboBox::currentIndexChanged, q,
                     [this, visibility] {
                       visibility();
                       invalidate();
                     });
    visibility();
    // The unchecked access group collapses rather than occupying the whole
    // first viewport.
    QObject::connect(access, &QGroupBox::toggled, q,
                     [this, accessForm, visibility](bool checked) {
                       for (int i = 0; i < accessForm->rowCount(); ++i)
                         accessForm->setRowVisible(i, checked);
                       if (checked)
                         visibility();
                       invalidate();
                     });
    for (int i = 0; i < accessForm->rowCount(); ++i)
      accessForm->setRowVisible(i, false);
    extras->addWidget(
        label(QStringLiteral("将访问的文档地址（不读取业务接口）")));
    candidates = new QPlainTextEdit;
    candidates->setReadOnly(true);
    candidates->setObjectName("backendApiCandidates");
    candidates->setFont(design::font(15, true));
    candidates->setMaximumHeight(108);
    extras->addWidget(candidates);
    layout->addWidget(advanced);
    status = label(
        QStringLiteral(
            "支持 Swagger2.0/OpenAPI3.0、3.1、3.2 JSON/YAML；点击获取才通信。"),
        "backendApiFetchStatus");
    layout->addWidget(status);
    summary = label({}, "backendApiFetchSummary");
    layout->addWidget(summary);
    layout->addStretch();
    steps->addWidget(scrollPage(page));
    QObject::connect(sourceKind, &QComboBox::currentIndexChanged, q,
                     [this](int i) {
                       sources->setCurrentIndex(i);
                       invalidate();
                     });
    for (auto *v :
         {documentUrl, serviceUrl, file, token, username, password, ca})
      QObject::connect(v, &QLineEdit::textChanged, q, [this] { invalidate(); });
    QObject::connect(preset, &QComboBox::currentIndexChanged, q,
                     [this] { invalidate(); });
    for (auto *v : {custom, headers})
      QObject::connect(v, &QPlainTextEdit::textChanged, q,
                       [this] { invalidate(); });
    QObject::connect(timeout, &QSpinBox::valueChanged, q,
                     [this] { invalidate(); });
  }
  void buildPreview() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    groupBar = new QWidget;
    auto *row = new QHBoxLayout(groupBar);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(label(QStringLiteral("文档分组")));
    group = new QComboBox;
    group->setObjectName("backendApiGroup");
    row->addWidget(group, 1);
    groupFetch = button(QStringLiteral("读取分组"), "backendApiGroupFetch");
    row->addWidget(groupFetch);
    groupStatus = label({});
    auto *configure =
        button(QStringLiteral("文档访问设置…"), "backendApiGroupAccess");
    row->addWidget(configure);
    QObject::connect(configure, &QPushButton::clicked, q,
                     [this] { editGroupAccess(); });
    row->addWidget(groupStatus, 1);
    layout->addWidget(groupBar);
    previewHost = new QWidget;
    previewLayout = new QVBoxLayout(previewHost);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewSplitter = new QSplitter;
    compact = new QTabWidget;
    compact->setObjectName("backendApiCompactPreview");
    previewLayout->addWidget(previewSplitter, 1);
    previewLayout->addWidget(compact, 1);
    compact->hide();
    layout->addWidget(previewHost, 1);
    listPanel = new QWidget;
    auto *list = new QVBoxLayout(listPanel);
    list->setContentsMargins(0, 0, 0, 0);
    search = input("backendApiSearch", 256);
    search->setPlaceholderText(QStringLiteral("搜索方法、路径、名称或tag…"));
    list->addWidget(search);
    auto *filters = new QHBoxLayout;
    filter = new QComboBox;
    filter->setObjectName("backendApiFilter");
    filter->addItems({QStringLiteral("全部接口"), QStringLiteral("可导入"),
                      QStringLiteral("仅说明"), QStringLiteral("仅看已选")});
    tag = new QComboBox;
    tag->setObjectName("backendApiTagFilter");
    tag->addItem(QStringLiteral("全部tag"), "");
    filters->addWidget(filter, 1);
    filters->addWidget(tag, 1);
    list->addLayout(filters);
    auto *selection = new QHBoxLayout;
    selectVisible =
        button(QStringLiteral("选择当前结果"), "backendApiSelectVisible");
    clearVisible =
        button(QStringLiteral("清除当前结果选择"), "backendApiClearVisible");
    selection->addWidget(selectVisible);
    selection->addWidget(clearVisible);
    list->addLayout(selection);
    model = new Operations;
    model->setParent(q);
    proxy = new Filter(q);
    proxy->setSourceModel(model);
    table = new QTableView;
    table->setObjectName("backendApiOperations");
    table->setAccessibleName(QStringLiteral("选择导入或更新的接口"));
    table->setModel(proxy);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setWordWrap(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(40);
    table->horizontalHeader()->setMinimumSectionSize(40);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(3,
                                                    QHeaderView::Interactive);
    table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    table->setColumnWidth(0, 44);
    table->setColumnWidth(1, 68);
    table->setColumnWidth(3, 100);
    table->setColumnWidth(4, 112);
    list->addWidget(table, 1);
    count = label({}, "backendApiSelectionCount");
    count->setProperty("auxiliary", true);
    list->addWidget(count);
    details = new HttpDocumentationView(false);
    details->setDarkTheme(q->property("darkTheme").toBool());
    previewSplitter->addWidget(listPanel);
    previewSplitter->addWidget(details);
    previewSplitter->setSizes({450, 580});
    QObject::connect(search, &QLineEdit::textChanged, q,
                     [this](const QString &s) {
                       proxy->search = s;
                       proxy->refresh();
                       selectionCount();
                     });
    QObject::connect(filter, &QComboBox::currentIndexChanged, q, [this](int i) {
      proxy->mode = i;
      proxy->refresh();
      selectionCount();
    });
    QObject::connect(tag, &QComboBox::currentIndexChanged, q, [this] {
      proxy->tag = tag->currentData().toString();
      proxy->refresh();
      selectionCount();
    });
    QObject::connect(
        table->selectionModel(), &QItemSelectionModel::currentRowChanged, q,
        [this](const QModelIndex &current) {
          if (current.isValid())
            details->setDocumentation(
                model->document.operations[proxy->mapToSource(current).row()]
                    .documentation);
        });
    for (auto *b : {selectVisible, clearVisible})
      QObject::connect(b, &QPushButton::clicked, q, [this, b] {
        QVector<int> rows;
        for (int i = 0; i < proxy->rowCount(); ++i)
          rows << proxy->mapToSource(proxy->index(i, 0)).row();
        model->selectRows(rows, b == selectVisible);
        if (b == selectVisible && model->selected.size() == 512)
          footer->setText(QStringLiteral("本次最多导入512个接口，已保留已有选择"
                                         "；可搜索或按分类分批导入。"));
      });
    QObject::connect(groupFetch, &QPushButton::clicked, q,
                     [this] { fetch(true); });
    QObject::connect(group, &QComboBox::currentIndexChanged, q, [this](int i) {
      if (i < 0 || i == previousGroup)
        return;
      if (!model->selected.isEmpty()) {
        QMessageBox confirm(q);
        confirm.setObjectName("backendApiGroupConfirmation");
        confirm.setWindowTitle(QStringLiteral("切换文档分组"));
        confirm.setText(
            QStringLiteral("切换将清除当前分组勾选；已读取定义保留有界缓存。"));
        auto *change = confirm.addButton(QStringLiteral("清除选择并切换"),
                                         QMessageBox::AcceptRole);
        auto *keep = confirm.addButton(QStringLiteral("保留当前分组"),
                                       QMessageBox::RejectRole);
        confirm.setDefaultButton(keep);
        confirm.exec();
        if (confirm.clickedButton() != change) {
          QSignalBlocker block(group);
          group->setCurrentIndex(previousGroup);
          return;
        }
      }
      previousGroup = i;
      const auto address = group->currentData().toString();
      model->setDocument(cache.value(address));
      if (refreshMode && cache.contains(address))
        selectForUpdate();
      details->setDocumentation({});
      groupStatus->setText(
          cache.contains(address)
              ? QStringLiteral("已读取缓存")
              : QStringLiteral("点击读取分组；选择不自动获取"));
      populateTags();
      populateServers();
      update();
    });
    steps->addWidget(page);
  }
  void buildImport() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    auto *targetHeading =
        label(QStringLiteral("目标项目与导入影响"), "backendApiTargetHeading");
    targetHeading->setProperty("heading", true);
    targetHeading->setFont(design::font(18, false, true));
    layout->addWidget(targetHeading);
    auto *form = new QFormLayout;
    form->setSpacing(12);
    importAdvanced =
        new QGroupBox(QStringLiteral("更多导入设置（环境、文档地址、分类）"));
    importAdvanced->setObjectName("backendApiImportAdvanced");
    importAdvanced->setCheckable(true);
    importAdvanced->setChecked(false);
    auto *moreLayout = new QVBoxLayout(importAdvanced);
    importAdvancedContent = new QWidget;
    importAdvancedContent->setObjectName("backendApiImportAdvancedContent");
    auto *more = new QVBoxLayout(importAdvancedContent);
    auto *additionalForm = new QFormLayout;
    more->addLayout(additionalForm);
    moreLayout->addWidget(importAdvancedContent);
    importAdvancedContent->hide();
    QObject::connect(
        importAdvanced, &QGroupBox::toggled, q,
        [this](bool visible) { importAdvancedContent->setVisible(visible); });
    destination = new QComboBox;
    destination->setObjectName("backendApiImportDestination");
    destination->addItem(QStringLiteral("新建独立项目"));
    if (store)
      destination->addItem(QStringLiteral("合并当前项目：%1")
                               .arg(store->project().value("name").toString()));
    destination->setCurrentIndex(mergeCurrent && store ? 1 : 0);
    form->addRow(QStringLiteral("导入目标"), destination);
    QObject::connect(destination, &QComboBox::currentIndexChanged, q,
                     [this](int i) {
                       mergeCurrent = i == 1;
                       update();
                     });
    projectName = input("backendApiProjectName", 128);
    environmentName = input("backendApiEnvironmentName", 128);
    environmentName->setText(QStringLiteral("开发环境"));
    form->addRow(QStringLiteral("新项目名称"), projectName);
    additionalForm->addRow(QStringLiteral("环境名称"), environmentName);
    targetMode = new QComboBox;
    targetMode->setObjectName("backendApiTargetMode");
    targetMode->addItems({QStringLiteral("全部使用指定环境地址"),
                          QStringLiteral("保留各接口文档声明地址")});
    additionalForm->addRow(QStringLiteral("业务地址来源"), targetMode);
    base = input("backendApiBaseUrl");
    base->setPlaceholderText("http://localhost:8080/app");
    form->addRow(QStringLiteral("环境服务地址"), base);
    server = new QComboBox;
    server->setObjectName("backendApiServer");
    additionalForm->addRow(QStringLiteral("文档服务候选"), server);
    layout->addLayout(form);
    serverVariables = new QTableWidget(0, 3);
    serverVariables->setObjectName("backendApiServerVariables");
    serverVariables->setHorizontalHeaderLabels({QStringLiteral("服务变量"),
                                                QStringLiteral("值"),
                                                QStringLiteral("说明 / 枚举")});
    serverVariables->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::Stretch);
    serverVariables->verticalHeader()->hide();
    serverVariables->setMaximumHeight(160);
    more->addWidget(serverVariables);
    confirmed = new QCheckBox(QStringLiteral("我已核对业务服务地址与环境"));
    confirmed->setObjectName("backendApiConfirmTarget");
    layout->addWidget(confirmed);
    auto *classification = new QFormLayout;
    folderMode = new QComboBox;
    folderMode->setObjectName("backendApiFolderMode");
    folderMode->addItems({QStringLiteral("按第一个 tag 分类"),
                          QStringLiteral("统一文件夹"),
                          QStringLiteral("不分类")});
    folderName = input("backendApiFolderName", 128);
    classification->addRow(QStringLiteral("分类方式"), folderMode);
    classification->addRow(QStringLiteral("文件夹名称"), folderName);
    more->addLayout(classification);
    layout->addWidget(importAdvanced);
    importSummary = label({}, "backendApiImportSummary");
    importSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(importSummary);
    layout->addWidget(label(QStringLiteral(
        "导入只建立调试请求，不发送业务调用。业务认证与参数可在导入后配置。")));
    layout->addStretch();
    steps->addWidget(scrollPage(page));
    for (auto *v : {projectName, environmentName, folderName})
      QObject::connect(v, &QLineEdit::textChanged, q, [this] { update(); });
    QObject::connect(base, &QLineEdit::textChanged, q, [this] {
      confirmed->setChecked(false);
      update();
    });
    QObject::connect(targetMode, &QComboBox::currentIndexChanged, q, [this] {
      confirmed->setChecked(false);
      update();
    });
    QObject::connect(folderMode, &QComboBox::currentIndexChanged, q,
                     [this] { update(); });
    QObject::connect(confirmed, &QCheckBox::toggled, q, [this] { update(); });
    QObject::connect(server, &QComboBox::currentIndexChanged, q,
                     [this] { populateVariables(); });
    QObject::connect(serverVariables, &QTableWidget::itemChanged, q, [this] {
      confirmed->setChecked(false);
      update();
    });
  }
  QStringList urls() const {
    if (sourceKind->currentIndex() == 0)
      return {documentUrl->text().trimmed()};
    return BackendApiDiscovery::candidates(
        serviceUrl->text().trimmed(), preset->currentData().toString(),
        custom->toPlainText().split('\n', Qt::SkipEmptyParts));
  }
  void invalidate() {
    if (step == 1) {
      ready = false;
      update();
      return;
    }
    if (!steps || discovery->busy())
      return;
    ready = false;
    cache.clear();
    cacheBytes = 0;
    groups = {};
    if (model)
      model->setDocument({});
    if (candidates)
      candidates->setPlainText(
          sourceKind->currentIndex() == 1 ? file->text() : urls().join('\n'));
    if (summary)
      summary->clear();
    if (status)
      status->setText(
          QStringLiteral("填写来源后获取；只读取接口定义，不发送业务请求。"));
    if (primary)
      update();
  }
  void selectionCount() {
    int visible = 0;
    for (int i = 0; i < proxy->rowCount(); ++i)
      if (model->selected.contains(
              proxy->mapToSource(proxy->index(i, 0)).row()))
        ++visible;
    count->setText(QStringLiteral("已选 %1 · 显示 %2/%3 · 隐藏已选 %4")
                       .arg(model->selected.size())
                       .arg(proxy->rowCount())
                       .arg(model->document.operations.size())
                       .arg(model->selected.size() - visible));
  }
  void populateTags() {
    QSignalBlocker block(tag);
    tag->clear();
    tag->addItem(QStringLiteral("全部tag"), "");
    QSet<QString> seen;
    for (const auto &op : model->document.operations)
      for (const auto &v : op.documentation.value("tags").toArray()) {
        const auto t = v.toString();
        if (!seen.contains(t)) {
          seen.insert(t);
          tag->addItem(t, t);
        }
      }
    proxy->tag = {};
    proxy->refresh();
  }
  void populateServers() {
    QSignalBlocker block(server);
    server->clear();
    for (const int i :
         model->selected.isEmpty() ? QSet<int>{0} : model->selected) {
      if (i >= model->document.operations.size())
        continue;
      const auto values = model->document.operations[i]
                              .documentation.value("servers")
                              .toArray();
      for (int j = 0; j < values.size(); ++j) {
        const auto s = values[j].toObject();
        if (server->findText(s.value("url").toString()) < 0)
          server->addItem(s.value("url").toString(), j);
      }
    }
    if (!server->currentText().isEmpty() &&
        server->currentText().startsWith("http"))
      server->setToolTip(server->currentText());
    populateVariables();
  }
  void populateVariables() {
    if (!serverVariables)
      return;
    QSignalBlocker block(serverVariables);
    serverVariables->setRowCount(0);
    if (model->document.operations.isEmpty())
      return;
    QJsonObject merged;
    for (const int i :
         model->selected.isEmpty() ? QSet<int>{0} : model->selected) {
      const auto servers = model->document.operations[i]
                               .documentation.value("servers")
                               .toArray();
      if (servers.isEmpty())
        continue;
      const int chosen = server->currentData().toInt();
      const auto definitions = servers.at(chosen < servers.size() ? chosen : 0)
                                   .toObject()
                                   .value("variables")
                                   .toObject();
      for (auto it = definitions.begin(); it != definitions.end(); ++it)
        merged[it.key()] = it.value();
    }
    for (auto it = merged.begin();
         it != merged.end() && serverVariables->rowCount() < 64; ++it) {
      const auto def = it.value().toObject();
      const int at = serverVariables->rowCount();
      serverVariables->insertRow(at);
      for (int col = 0; col < 3; ++col) {
        auto *v = new QTableWidgetItem(
            col == 0 ? it.key()
            : col == 1
                ? def.value("default").toString()
                : QString::fromUtf8(QJsonDocument(def.value("enum").toArray())
                                        .toJson(QJsonDocument::Compact)));
        if (col != 1)
          v->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        serverVariables->setItem(at, col, v);
      }
    }
    serverVariables->setVisible(!merged.isEmpty());
    confirmed->setChecked(false);
    update();
  }
  openapi::ImportOptions options() const {
    openapi::ImportOptions o;
    o.projectName = projectName->text();
    o.environmentName = environmentName->text();
    o.baseUrl = base->text().trimmed();
    o.keepServers = targetMode->currentIndex() == 1;
    o.folder = folderMode->currentIndex() == 1 ? folderName->text().trimmed()
                                               : QString();
    o.noFolders = folderMode->currentIndex() == 2;
    o.serverIndex = server->currentData().toInt();
    for (int i = 0; i < serverVariables->rowCount(); ++i)
      o.serverVariables[serverVariables->item(i, 0)->text()] =
          serverVariables->item(i, 1)->text();
    return o;
  }
  void update() {
    if (!primary)
      return;
    QString visibleSource = step > 0 && !model->document.source.isEmpty()
                                ? model->document.source
                            : !declaredSource.isEmpty() ? declaredSource
                                                        : QString();
    workflowContext->setText(
        refreshMode
            ? QStringLiteral("当前项目：%1\n定义来源：%2")
                  .arg(store->project().value("name").toString(),
                       visibleSource.isEmpty()
                           ? QStringLiteral("选择来源后，点击读取最新定义")
                           : visibleSource)
        : visibleSource.isEmpty()
            ? QStringLiteral("OpenAPI / Swagger 定义 · 文档凭据与业务认证分开")
            : QStringLiteral("定义来源：%1").arg(visibleSource));
    workflowContext->setToolTip(workflowContext->text());
    const bool busy = discovery->busy() || preparing || committing;
    progress->setVisible(busy);
    steps->setEnabled(!preparing && !committing);
    advanced->setEnabled(!busy);
    sourceKind->setEnabled(!busy);
    sources->setEnabled(!busy);
    access->setEnabled(!busy);
    group->setEnabled(!busy);
    groupFetch->setEnabled(!busy &&
                           !cache.contains(group->currentData().toString()));
    back->setVisible(step > 0);
    back->setEnabled(!busy);
    cancel->setEnabled(!committing);
    steps->setCurrentIndex(step);
    groupBar->setVisible(!groups.isEmpty());
    for (int i = 0; i < 3; ++i) {
      stepButtons[i]->setEnabled(!busy && i <= step);
      stepButtons[i]->setProperty("currentStep", i == step);
      stepButtons[i]->style()->unpolish(stepButtons[i]);
      stepButtons[i]->style()->polish(stepButtons[i]);
      stepButtons[i]->update();
    }
    if (busy) {
      primary->setText(committing  ? QStringLiteral("正在提交…")
                       : preparing ? QStringLiteral("取消准备")
                                   : QStringLiteral("取消获取"));
      primary->setEnabled(!committing);
      footer->setText(
          preparing
              ? QStringLiteral("正在后台准备所选接口，可取消；请求库尚未改变。")
          : committing
              ? QStringLiteral("正在提交已确认的请求…")
              : QStringLiteral("正在获取 / 解析；可取消，不改变请求库。"));
      return;
    }
    if (step == 0) {
      primary->setText(
          refreshMode ? QStringLiteral("读取最新定义")
          : ready     ? QStringLiteral("下一步：选择接口")
          : sourceKind->currentIndex() == 1 ? QStringLiteral("读取文件")
          : sourceKind->currentIndex() == 2 ? QStringLiteral("查找定义")
                                            : QStringLiteral("获取定义"));
      primary->setEnabled(ready || (sourceKind->currentIndex() == 1
                                        ? !file->text().isEmpty()
                                    : sourceKind->currentIndex() == 0
                                        ? !documentUrl->text().isEmpty()
                                        : !serviceUrl->text().isEmpty()));
      footer->setText(
          ready ? QStringLiteral("定义已读取，可进入预览。 ")
                : QStringLiteral("点击获取才读取定义；业务请求需另行发送。"));
    }
    if (step == 1 && refreshMode) {
      primary->setText(QStringLiteral("预览更新差异"));
      primary->setEnabled(ready && !model->document.source.isEmpty());
      footer->setText(
          QStringLiteral(
              "已选 %1 "
              "个接口；已有接口默认勾选，新增须勾选。下一步核对差异并确认更新。"
              "六组执行配置默认保留本地；未返回接口不删除。")
              .arg(model->selected.size()));
      selectionCount();
    } else if (step == 1) {
      primary->setText(QStringLiteral("下一步：确认导入"));
      primary->setEnabled(!model->selected.isEmpty() &&
                          model->selected.size() <= 512);
      footer->setText(
          model->selected.size() > remaining()
              ? QStringLiteral(
                    "新建项目剩余%1个名额；可在下一步选择合并已有接口。")
                    .arg(remaining())
              : QStringLiteral("已选 %1 个可导入请求。")
                    .arg(model->selected.size()));
      selectionCount();
    }
    if (step == 2) {
      if (mergeCurrent && store) {
        QSignalBlocker a(projectName), b(environmentName);
        projectName->setText(store->project().value("name").toString());
        environmentName->setText(store->environment().value("name").toString());
      }
      projectName->setEnabled(!mergeCurrent);
      environmentName->setEnabled(!mergeCurrent);
      base->setEnabled(!mergeCurrent && targetMode->currentIndex() == 0);
      folderName->setEnabled(folderMode->currentIndex() == 1);
      QString why;
      if (mergeCurrent && targetMode->currentIndex() == 0 && store) {
        const auto currentBase = store->expand("{{base_url}}", &why);
        QSignalBlocker blocker(base);
        base->setText(currentBase);
      }
      if (folderMode->currentIndex() == 1 &&
          folderName->text().trimmed().isEmpty())
        why = QStringLiteral("请填写统一文件夹名称。");
      if (why.isEmpty() && (projectName->text().trimmed().isEmpty() ||
                            environmentName->text().trimmed().isEmpty()))
        why = QStringLiteral("请填写项目与环境名称。");
      const auto currentOptions = options();
      if (why.isEmpty() && !currentOptions.keepServers)
        why = openapi::validBaseUrl(currentOptions.baseUrl);
      QStringList targets;
      QSet<QString> targetSet;
      if (currentOptions.keepServers) {
        for (const int i : model->selected) {
          QString error;
          const auto t = openapi::serverUrl(
              model->document.operations[i], model->document.source,
              currentOptions.serverIndex, currentOptions.serverVariables,
              &error);
          if (!targetSet.contains(t)) {
            targetSet.insert(t);
            if (targets.size() < 8)
              targets << t;
          }
          if (!error.isEmpty())
            why = error;
        }
      } else
        targets << base->text();
      if (targetSet.size() > targets.size())
        targets << QStringLiteral(
                       "另有 %1 个不同目标，使用文档地址时请逐项核对。")
                       .arg(targetSet.size() - targets.size());
      importSummary->setText(
          mergeCurrent
              ? QStringLiteral(
                    "合并当前项目：%"
                    "1\n已有请求仅更新说明；新增请求使用以下目标：\n%"
                    "2\n环境、变量和认证保留。提交前预览逐项差异。\n%3")
                    .arg(store->project().value("name").toString(),
                         targets.join('\n'), why)
              : QStringLiteral(
                    "新建项目：%1\n环境：%2\n导入 %3 个请求；库剩余 %4 / "
                    "512\n业务目标：\n%5\n%6")
                    .arg(projectName->text(), environmentName->text())
                    .arg(model->selected.size())
                    .arg(remaining() - model->selected.size())
                    .arg(targets.join('\n'), why));
      primary->setText(
          mergeCurrent
              ? QStringLiteral("预览合并差异")
              : QStringLiteral("导入 %1 个请求").arg(model->selected.size()));
      primary->setEnabled(
          !committing && why.isEmpty() && !model->selected.isEmpty() &&
          confirmed->isChecked() &&
          (mergeCurrent || model->selected.size() <= remaining()));
      footer->setText(why.isEmpty()
                          ? QStringLiteral("核对业务地址后导入，不自动发送。")
                          : why);
    }
  }
  void go(int next) {
    if (discovery->busy() || preparing || committing || next < 0 || next > 2)
      return;
    step = next;
    if (step == 2)
      populateServers();
    update();
    if (step == 1 && proxy->rowCount() > 0)
      table->setCurrentIndex(proxy->index(0, 1));
  }
  void fetch(bool selectedGroup = false) {
    if (contextProvider() != context) {
      status->setText(QStringLiteral("项目/环境已变更，请关闭窗口重新打开。"));
      return;
    }
    QString why;
    ExternalReferencePolicy refPolicy;
    refPolicy.allowedFileRoots =
        externalRoots->text().split(';', Qt::SkipEmptyParts);
    for (const auto &item :
         externalEnabled->isChecked()
             ? externalOrigins->text().split(';', Qt::SkipEmptyParts)
             : QStringList{}) {
      const QUrl u(item.trimmed());
      if (u.host().isEmpty() || !u.userInfo().isEmpty() ||
          (u.scheme() != "https" && u.scheme() != "http")) {
        status->setText(QStringLiteral("外部引用来源须为 HTTP(S) 地址。"));
        return;
      }
      refPolicy.allowedOrigins << externalReferenceOrigin(u);
    }
    refPolicy.allowNetwork = !refPolicy.allowedOrigins.isEmpty();
    discovery->setExternalReferencePolicy(refPolicy,
                                          externalEnabled->isChecked());
    ready = false;
    if (!selectedGroup && sourceKind->currentIndex() == 1) {
      if (!discovery->readFile(file->text(), context, &why))
        status->setText(why);
      return;
    }
    QJsonObject requestHeaders{
        {"Accept", "application/json, application/yaml, text/yaml, */*;q=0.5"}};
    if (access->isChecked()) {
      for (const auto &line :
           headers->toPlainText().split('\n', Qt::SkipEmptyParts)) {
        const int colon = line.indexOf(':');
        if (colon <= 0) {
          status->setText(QStringLiteral("请求头每行须为 Name: value。"));
          return;
        }
        const auto name = line.left(colon).trimmed();
        for (auto it = requestHeaders.begin(); it != requestHeaders.end(); ++it)
          if (it.key().compare(name, Qt::CaseInsensitive) == 0) {
            status->setText(QStringLiteral("文档请求头重复。"));
            return;
          }
        requestHeaders[name] = line.mid(colon + 1).trimmed();
      }
      if (authentication->currentIndex() != 0) {
        for (auto it = requestHeaders.begin(); it != requestHeaders.end(); ++it)
          if (it.key().compare("Authorization", Qt::CaseInsensitive) == 0) {
            status->setText(
                QStringLiteral("认证与 Authorization 请求头冲突。"));
            return;
          }
        if (authentication->currentIndex() == 1) {
          if (token->text().isEmpty()) {
            status->setText(QStringLiteral("请填写文档 Token。"));
            return;
          }
          requestHeaders["Authorization"] = "Bearer " + token->text();
        } else {
          if (username->text().contains(':')) {
            status->setText(QStringLiteral("Basic 用户名不能含冒号。"));
            return;
          }
          requestHeaders["Authorization"] =
              "Basic " +
              QString::fromLatin1((username->text() + ':' + password->text())
                                      .toUtf8()
                                      .toBase64());
        }
      }
    }
    if (!selectedGroup && sourceKind->currentIndex() == 2 &&
        (!openapi::validBaseUrl(serviceUrl->text().trimmed()).isEmpty() ||
         custom->toPlainText().split('\n', Qt::SkipEmptyParts).size() > 12)) {
      status->setText(QStringLiteral("服务基址无效，或自定义入口超过12个。"));
      return;
    }
    if (!selectedGroup) {
      const QUrl u(sourceKind->currentIndex() == 2 ? serviceUrl->text()
                                                   : documentUrl->text());
      const auto currentOrigin =
          u.scheme() + "://" + u.host() + ':' +
          QString::number(u.port(u.scheme() == "https" ? 443 : 80));
      if (!credentialOrigin.isEmpty() && credentialOrigin != currentOrigin) {
        QSignalBlocker a(token), b(password), c(username), e(headers),
            f(authentication);
        token->clear();
        password->clear();
        username->clear();
        headers->clear();
        authentication->setCurrentIndex(0);
        status->setText(QStringLiteral(
            "目标服务已改变，已清除原站文档凭据；请核对后再次获取。"));
        credentialOrigin = currentOrigin;
        return;
      }
      credentialOrigin = currentOrigin;
    }
    const auto targets =
        selectedGroup ? QStringList{group->currentData().toString()} : urls();
    if (targets.size() > 12) {
      status->setText(QStringLiteral("自定义入口最多12个。"));
      return;
    }
    if (selectedGroup && !groups.isEmpty()) {
      const QUrl target(targets.first());
      const auto targetOrigin =
          target.scheme() + "://" + target.host() + ':' +
          QString::number(target.port(target.scheme() == "https" ? 443 : 80));
      const bool same =
          credentialOrigin.isEmpty() || credentialOrigin == targetOrigin;
      if (!same) {
        QMessageBox msg(q);
        msg.setWindowTitle(QStringLiteral("跨站文档分组"));
        msg.setText(QStringLiteral(
                        "此分组属于另一个服务：%"
                        "1\n将清除原站文档凭据。继续后如需认证，请重新配置。")
                        .arg(httpTemplate::safeUrl(target.toString(), {})));
        msg.setStandardButtons(QMessageBox::Ok | QMessageBox::Cancel);
        msg.setDefaultButton(QMessageBox::Cancel);
        if (msg.exec() != QMessageBox::Ok)
          return;
        QSignalBlocker a(token), b(password), c(username), e(headers),
            f(authentication);
        token->clear();
        password->clear();
        username->clear();
        headers->clear();
        authentication->setCurrentIndex(0);
        requestHeaders = {
            {"Accept",
             "application/json, application/yaml, text/yaml, */*;q=0.5"}};
        credentialOrigin = targetOrigin;
      }
    }
    const QJsonObject accessParams{{"headers", requestHeaders},
                                   {"timeoutMs", timeout->value()},
                                   {"caFile", ca->text()}};
    if (!discovery->start(targets, accessParams, context, &why))
      status->setText(why);
    update();
  }
  void editGroupAccess() {
    if (discovery->busy())
      return;
    QDialog dialog(q);
    dialog.setObjectName("backendApiGroupAccessDialog");
    dialog.setWindowTitle(QStringLiteral("分组文档访问设置"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *kind = new QComboBox;
    kind->addItems({QStringLiteral("无认证"), QStringLiteral("Bearer Token"),
                    QStringLiteral("Basic Auth")});
    kind->setCurrentIndex(authentication->currentIndex());
    auto *t = new QLineEdit(token->text()),
         *u = new QLineEdit(username->text()),
         *p = new QLineEdit(password->text());
    t->setEchoMode(QLineEdit::Password);
    p->setEchoMode(QLineEdit::Password);
    auto *h = new QPlainTextEdit(headers->toPlainText());
    h->setMaximumHeight(100);
    form->addRow(QStringLiteral("文档认证"), kind);
    form->addRow("Token", t);
    form->addRow(QStringLiteral("用户名"), u);
    form->addRow(QStringLiteral("密码"), p);
    form->addRow(QStringLiteral("请求头"), h);
    layout->addLayout(form);
    layout->addWidget(label(QStringLiteral(
        "仅用于读取此文档来源，不作为业务接口认证。跨站分组会清除原站凭据。")));
    auto *ok = button(QStringLiteral("保存访问设置")),
         *no = button(QStringLiteral("取消"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(no);
    buttons->addWidget(ok);
    layout->addLayout(buttons);
    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(no, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
      return;
    QSignalBlocker a(token), b(username), c(password), e(headers),
        f(authentication), g(access);
    token->setText(t->text());
    username->setText(u->text());
    password->setText(p->text());
    headers->setPlainText(h->toPlainText());
    authentication->setCurrentIndex(kind->currentIndex());
    access->setChecked(true);
    groupStatus->setText(
        QStringLiteral("文档访问设置已更改；点击读取分组才获取。"));
  }
  void cancelPreparation() {
    ++*projectGeneration;
    preparing = false;
    projectPoll.stop();
    update();
    footer->setText(QStringLiteral("已取消准备；请求库未改变，选择仍保留。"));
  }
  void selectForUpdate() {
    QSet<QString> known;
    auto identity = [](const QString &method, const QString &path) {
      return QString::fromUtf8(QJsonDocument(QJsonArray{method, path})
                                   .toJson(QJsonDocument::Compact));
    };
    for (const auto &value : store->requests()) {
      const auto request = value.toObject();
      const auto d = request.value("documentation").toObject();
      if (request.value("projectId").toString() == store->projectId() &&
          d.value("source").toString() == model->document.source)
        known.insert(
            identity(d.value("method").toString(), d.value("path").toString()));
    }
    QVector<int> existing;
    model->updating = true;
    for (int i = 0; i < model->document.operations.size(); ++i) {
      const auto &op = model->document.operations[i];
      if (known.contains(identity(op.method, op.path))) {
        existing.append(i);
        model->existingRows.insert(i);
      }
    }
    model->selectRows(existing, true);
  }
  void commit() {
    if (committing || preparing || discovery->busy() || !primary->isEnabled())
      return;
    if (contextProvider() != context) {
      footer->setText(QStringLiteral("项目/环境已变更，本次导入未提交。"));
      return;
    }
    const auto snapshot = model->document;
    const auto selected = model->selected;
    auto configuration = options();
    const bool updateDefinition = refreshMode;
    if (updateDefinition) {
      configuration.projectName = store->project().value("name").toString();
      configuration.environmentName =
          store->environment().value("name").toString();
      QString why;
      configuration.baseUrl = store->expand("{{base_url}}", &why);
      if (!openapi::validBaseUrl(configuration.baseUrl).isEmpty())
        configuration.baseUrl.clear();
      configuration.allowUnconfiguredBaseForMerge = true;
      configuration.keepServers = false;
    }
    const auto slot = projectPublication;
    const auto generation = projectGeneration;
    const auto token = ++*generation;
    preparing = true;
    update();
    projectPoll.start();
    if (!projectWorker.submit([snapshot, selected, configuration,
                               updateDefinition, slot, generation, token] {
          if (generation->load() != token)
            return;
          QJsonObject document;
          QString error;
          try {
            if (updateDefinition && selected.isEmpty())
              document = QJsonObject{{"schemaVersion", 2},
                                     {"type", "portbridge-http-project"},
                                     {"requests", QJsonArray{}}};
            else
              document =
                  openapi::project(snapshot, selected, configuration, &error);
            if (updateDefinition && error.isEmpty()) {
              QJsonArray operations;
              for (const auto &op : snapshot.operations)
                operations.append(QJsonObject{{"method", op.method},
                                              {"path", op.path},
                                              {"importable", op.importable}});
              document["backendApiSourceSnapshot"] = QJsonObject{
                  {"source", snapshot.source}, {"operations", operations}};
            }
          } catch (...) {
            error = QStringLiteral("准备导入失败，请减少所选接口后重试。");
          }
          std::lock_guard<std::mutex> lock(slot->mutex);
          if (generation->load() != token)
            return;
          slot->document = std::move(document);
          slot->error = std::move(error);
          slot->generation = token;
          slot->ready = true;
        })) {
      cancelPreparation();
      footer->setText(QStringLiteral("前一准备任务尚未释放，请稍后重试。"));
    }
  }
  void compactLayout(bool small) {
    if (small == narrow)
      return;
    narrow = small;
    if (small) {
      listPanel->setParent(compact);
      details->setParent(compact);
      compact->addTab(listPanel, QStringLiteral("接口列表"));
      compact->addTab(details, QStringLiteral("所选接口说明"));
      previewSplitter->hide();
      compact->show();
    } else {
      while (compact->count())
        compact->removeTab(0);
      previewSplitter->addWidget(listPanel);
      previewSplitter->addWidget(details);
      previewSplitter->setSizes({450, 580});
      compact->hide();
      previewSplitter->show();
    }
  }
};
BackendApiImportDialog::BackendApiImportDialog(
    ProtocolDebugSession *session, std::function<QJsonObject()> context,
    std::function<int()> remaining,
    std::function<bool(const QJsonObject &, QString *)> submit, bool dark,
    QWidget *parent, HttpProjectStore *store, const QString &initialSource,
    bool mergeCurrent)
    : QDialog(parent) {
  setObjectName("backendApiImportDialog");
  setProperty("darkTheme", dark);
  setWindowTitle(mergeCurrent ? QStringLiteral("更新接口定义")
                              : QStringLiteral("导入接口定义"));
  setFont(design::font(16));
  auto themedPalette = design::textPalette(palette(), dark);
  for (auto group :
       {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
    themedPalette.setColor(group, QPalette::Window,
                           QColor(dark ? "#171c1f" : "#ffffff"));
    themedPalette.setColor(group, QPalette::Base,
                           QColor(dark ? "#11181c" : "#ffffff"));
    themedPalette.setColor(group, QPalette::Button,
                           QColor(dark ? "#222b30" : "#f3f6f6"));
    themedPalette.setColor(group, QPalette::AlternateBase,
                           QColor(dark ? "#1d2428" : "#f7f9f9"));
  }
  setPalette(themedPalette);
  setMinimumSize(740, 480);
  setSizeGripEnabled(true);
  styleBackendDialog(this, parent);
  d = std::make_unique<Impl>(this, session, std::move(context),
                             std::move(remaining), std::move(submit), store,
                             mergeCurrent);
  d->declaredSource = initialSource;
  if (!initialSource.isEmpty()) {
    const QUrl u(initialSource);
    if (u.isLocalFile()) {
      d->sourceKind->setCurrentIndex(1);
      d->file->setText(u.toLocalFile());
    } else
      d->documentUrl->setText(initialSource);
  }
  d->update();
  const auto available = screen()->availableGeometry().size();
  resize(std::min(1120, available.width() - 40),
         std::min(760, available.height() - 60));
  d->compactLayout(width() < 1050);
  QTimer::singleShot(0, this, [this] {
    (d->sourceKind->currentIndex() == 1 ? d->file : d->documentUrl)->setFocus();
  });
}
BackendApiImportDialog::~BackendApiImportDialog() {
  ++*d->projectGeneration;
  d->projectPoll.stop();
  d->projectWorker.stop(std::chrono::milliseconds(0));
  QObject::disconnect(d->discovery, nullptr, this, nullptr);
  d->discovery->cancel();
  d->token->clear();
  d->password->clear();
}
void BackendApiImportDialog::reject() {
  if (d->committing)
    return;
  if (d->preparing) {
    d->cancelPreparation();
    return;
  }
  if (d->discovery->busy()) {
    d->discovery->cancel();
    return;
  }
  if (!d->model->selected.isEmpty()) {
    QMessageBox msg(this);
    msg.setObjectName("backendApiDiscardConfirmation");
    msg.setWindowTitle(d->refreshMode ? QStringLiteral("放弃本次更新预览？")
                                      : QStringLiteral("放弃本次导入？"));
    msg.setText(d->refreshMode
                    ? QStringLiteral("所选接口尚未更新；关闭不会改变当前项目。")
                    : QStringLiteral("所选接口尚未导入；关闭不会创建项目。"));
    auto *discard =
        msg.addButton(QStringLiteral("放弃并关闭"), QMessageBox::AcceptRole);
    auto *keep = msg.addButton(QStringLiteral("返回"), QMessageBox::RejectRole);
    msg.setDefaultButton(keep);
    msg.exec();
    if (msg.clickedButton() != discard)
      return;
  }
  d->token->clear();
  d->password->clear();
  QDialog::reject();
}
void BackendApiImportDialog::keyPressEvent(QKeyEvent *event) {
  if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
      event->modifiers().testFlag(Qt::ControlModifier)) {
    event->accept();
    return;
  }
  if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
      d->step == 0 && qobject_cast<QLineEdit *>(focusWidget())) {
    if (d->primary->isEnabled())
      d->primary->click();
    event->accept();
    return;
  }
  QDialog::keyPressEvent(event);
}
void BackendApiImportDialog::resizeEvent(QResizeEvent *event) {
  QDialog::resizeEvent(event);
  if (d)
    d->compactLayout(width() < 1050);
}
} // namespace portbridge
