#include "protocol_debug_page.hpp"
#include "backend_api_import_dialog.hpp"
#include "backend_api_merge_dialog.hpp"
#include "backend_api_sync_dialog.hpp"
#include "byte_text_preview.hpp"
#include "design_widgets.hpp"
#include "http_assertions.hpp"
#include "http_assertions_editor.hpp"
#include "http_auth_presentation.hpp"
#include "http_documentation_view.hpp"
#include "http_project_panel.hpp"
#include "http_project_store.hpp"
#include "http_request_library.hpp"
#include "http_request_resolver.hpp"
#include "http_sequence_runner.hpp"
#include "http_template_preview.hpp"
#include "oauth_login.hpp"
#include "openapi_document.hpp"
#include "protocol_preview.hpp"
#include <QAbstractTableModel>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrlQuery>
#include <QUuid>
#include <QVBoxLayout>

namespace portbridge {
using namespace workflowUi;
namespace {
constexpr int DraftLimit = 8 * 1024 * 1024, InputLimit = 1024 * 1024,
              PageBytes = 4095;
QLabel *text(const QString &value, const char *id = nullptr) {
  auto *w = new QLabel(value);
  if (id)
    w->setObjectName(id);
  w->setTextFormat(Qt::PlainText);
  w->setWordWrap(true);
  return w;
}
QPushButton *btn(const QString &value, const char *id) {
  auto *w = new QPushButton(value);
  w->setObjectName(id);
  w->setMinimumHeight(28);
  return w;
}
QPlainTextEdit *editor(const char *id, bool readonly = false) {
  auto *w = new QPlainTextEdit;
  w->setObjectName(id);
  w->setReadOnly(readonly);
  auto font = design::font(12, true);
  font.setFamilies({"Cascadia Code", "Consolas", "Microsoft YaHei UI",
                    "Segoe UI Emoji", "Segoe UI Symbol"});
  w->setFont(font);
  w->setTabStopDistance(28);
  return w;
}
QPlainTextEdit *previewEditor(QWidget *tab) {
  if (auto *editor = qobject_cast<QPlainTextEdit *>(tab))
    return editor;
  return tab ? tab->findChild<QPlainTextEdit *>() : nullptr;
}
QLineEdit *line(const char *id, int limit = 8192) {
  auto *w = new QLineEdit;
  w->setObjectName(id);
  w->setMaxLength(limit);
  w->setMinimumHeight(28);
  return w;
}
using httpTemplate::redactTemplate;
using httpTemplate::referenceOnly;
using httpTemplate::safeUrl;
class KeyValues final : public QWidget {
public:
  QTableWidget *table;
  QPushButton *add;
  std::function<void()> changed;
  int rowLimit() const {
    return table->objectName() == "httpExtractionRules" ? 32 : 64;
  }
  explicit KeyValues(const char *name, const QString &hint) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(6);
    layout->addWidget(text(hint));
    table = new QTableWidget(0, 3);
    table->setObjectName(name);
    table->setHorizontalHeaderLabels(
        {QStringLiteral("启用"), QStringLiteral("名称"), QStringLiteral("值")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    table->setColumnWidth(0, 44);
    table->horizontalHeader()->setSectionResizeMode(1,
                                                    QHeaderView::Interactive);
    table->setColumnWidth(1, 180);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setMinimumHeight(70);
    if (QString::fromLatin1(name) == QStringLiteral("protocolFormBody")) {
      table->setContextMenuPolicy(Qt::CustomContextMenu);
      connect(table, &QTableWidget::customContextMenuRequested, this,
              [this](const QPoint &point) {
                const int row = table->rowAt(point.y());
                if (row < 0 || !table->item(row, 1))
                  return;
                QJsonParseError parseError;
                const auto metadata =
                    QJsonDocument::fromJson(
                        table->item(row, 1)->data(Qt::UserRole).toByteArray(),
                        &parseError)
                        .object();
                if (parseError.error != QJsonParseError::NoError ||
                    metadata.value("kind") != "file")
                  return;
                const auto path = QFileDialog::getOpenFileName(
                    this, QStringLiteral("选择上传文件"));
                if (!path.isEmpty()) {
                  table->item(row, 2)->setText(path);
                  if (changed)
                    changed();
                }
              });
    }
    layout->addWidget(table, 1);
    auto *tools = new QHBoxLayout;
    add = btn(QStringLiteral("＋ 添加一行"),
              (QByteArray(name) + "Add").constData());
    auto *remove = btn(QStringLiteral("删除选中"),
                       (QByteArray(name) + "Remove").constData());
    tools->addWidget(add);
    tools->addWidget(remove);
    tools->addStretch();
    layout->addLayout(tools);
    connect(add, &QPushButton::clicked, this, [this] {
      if (table->rowCount() < rowLimit()) {
        append({{"enabled", true}, {"key", ""}, {"value", ""}});
        table->setCurrentCell(table->rowCount() - 1, 1);
        table->editItem(table->currentItem());
      }
    });
    connect(remove, &QPushButton::clicked, this, [this] {
      const int row = table->currentRow();
      if (row >= 0) {
        table->removeRow(row);
        if (changed)
          changed();
      }
    });
    connect(table, &QTableWidget::itemChanged, this,
            [this](QTableWidgetItem *item) {
              const int limit = item->column() == 1 ? 256 : 8192;
              if (item->text().size() > limit) {
                QSignalBlocker block(table);
                item->setText(item->text().left(limit));
              }
              add->setEnabled(table->rowCount() < rowLimit());
              if (changed)
                changed();
            });
  }
  void append(const QJsonObject &row) {
    QSignalBlocker block(table);
    const int at = table->rowCount();
    table->insertRow(at);
    auto *check = new QTableWidgetItem;
    check->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled |
                    Qt::ItemIsSelectable);
    check->setCheckState(row.value("enabled").toBool(true) ? Qt::Checked
                                                           : Qt::Unchecked);
    table->setItem(at, 0, check);
    auto *keyItem = new QTableWidgetItem(row.value("key").toString().left(256));
    QJsonObject metadata;
    if (row.contains("serialization"))
      metadata["serialization"] = row.value("serialization");
    if (row.contains("kind"))
      metadata["kind"] = row.value("kind");
    if (row.contains("required"))
      metadata["required"] = row.value("required");
    if (row.contains("contentType"))
      metadata["contentType"] = row.value("contentType");
    if (!metadata.isEmpty())
      keyItem->setData(Qt::UserRole,
                       QJsonDocument(metadata).toJson(QJsonDocument::Compact));
    table->setItem(at, 1, keyItem);
    table->setItem(
        at, 2, new QTableWidgetItem(row.value("value").toString().left(8192)));
    table->setRowHeight(at, 28);
    add->setEnabled(table->rowCount() < rowLimit());
    if (changed)
      changed();
  }
  QJsonArray rows() const {
    QJsonArray out;
    for (int r = 0; r < table->rowCount(); ++r) {
      QJsonObject item{
          {"enabled", table->item(r, 0)->checkState() == Qt::Checked},
          {"key", table->item(r, 1)->text()},
          {"value", table->item(r, 2)->text()}};
      const auto serialization =
          table->item(r, 1)->data(Qt::UserRole).toByteArray();
      if (!serialization.isEmpty()) {
        QJsonParseError parseError;
        const auto parsed = QJsonDocument::fromJson(serialization, &parseError);
        if (parseError.error == QJsonParseError::NoError && parsed.isObject()) {
          const auto metadata = parsed.object();
          if (metadata.contains("serialization"))
            item["serialization"] = metadata.value("serialization");
          if (metadata.contains("kind"))
            item["kind"] = metadata.value("kind");
          if (metadata.contains("required"))
            item["required"] = metadata.value("required");
          if (metadata.contains("contentType"))
            item["contentType"] = metadata.value("contentType");
        }
      }
      out.append(item);
    }
    return out;
  }
  void setRows(const QJsonArray &rows) {
    QSignalBlocker block(table);
    table->setRowCount(0);
    for (const auto &row : rows)
      append(row.toObject());
  }
};
class Timeline final : public QAbstractTableModel {
public:
  struct Row {
    quint64 id;
    QString time, direction, detail;
    int status = 0;
  };
  QVector<Row> rows;
  bool http = false;
  bool dark = true;
  int rowCount(const QModelIndex &parent = {}) const override {
    return parent.isValid() ? 0 : rows.size();
  }
  int columnCount(const QModelIndex &parent = {}) const override {
    return parent.isValid() ? 0 : 3;
  }
  QVariant headerData(int section, Qt::Orientation orientation,
                      int role) const override {
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
      return QStringList{QStringLiteral("时间"),
                         http ? QStringLiteral("状态") : QStringLiteral("方向"),
                         http ? QStringLiteral("请求 / 响应")
                              : QStringLiteral("事件 / 消息")}
          .value(section);
    return {};
  }
  QVariant data(const QModelIndex &index, int role) const override {
    if (!index.isValid() || index.row() >= rows.size())
      return {};
    const auto &row = rows[index.row()];
    if (role == Qt::DisplayRole) {
      QString state = row.direction;
      if (http) {
        if (state == "PENDING")
          state = QStringLiteral("请求中");
        else if (state == "HTTP")
          state = QStringLiteral("已响应");
        else if (state == "ERROR")
          state = QStringLiteral("失败");
        else if (state == "CANCEL")
          state = QStringLiteral("已取消");
      }
      return index.column() == 0   ? row.time
             : index.column() == 1 ? state
                                   : row.detail;
    }
    if (role == Qt::ForegroundRole && row.direction == "PENDING")
      return design::soft::colors(dark).accent;
    if (role == Qt::ForegroundRole)
      return QColor(
          row.direction == "HTTP" && row.status >= 400
              ? (dark ? "#ffbd70" : "#925400")
          : row.direction == "HTTP"    ? (dark ? "#68ed9d" : "#116b35")
          : row.direction == "TX"      ? (dark ? "#ffad5c" : "#9a4300")
          : row.direction == "RX"      ? (dark ? "#68ed9d" : "#116b35")
          : row.direction == "ERROR"   ? (dark ? "#ef7e7e" : "#a93731")
                                       : (dark ? "#8b9a9f" : "#5e7379"));
    return {};
  }
  void refresh(const ProtocolDebugSession &session,
               const SecretSamples &secrets, const QString &requestId = {},
               const QString &projectId = {},
               const QHash<QString, QJsonObject> &context = {}) {
    beginResetModel();
    http = session.mode() == ProtocolDebugSession::Mode::Http;
    rows.clear();
    for (const auto &e : session.entries()) {
      // Per-request history includes only operations with known ownership.
      const auto operation = context.constFind(e.operationId);
      if (http && (operation == context.cend() ||
                   operation->value("requestId").toString() != requestId ||
                   operation->value("projectId").toString() != projectId))
        continue;
      const auto response = e.operationId == session.latestOperation()
                                ? session.latestResponse()
                                : e.response;
      rows.append({e.id,
                   QDateTime::fromMSecsSinceEpoch(e.timestampMs)
                       .toString("HH:mm:ss.zzz"),
                   e.direction, redactText(e.detail, secrets),
                   response.value("status").toInt()});
    }
    endResetModel();
  }
};
} // namespace
struct ProtocolDebugPage::Impl : QObject {
  ProtocolDebugPage *q;
  ProtocolDebugSession::Mode mode;
  QSettings *settings;
  ProtocolDebugSession *session;
  ProtocolDebugSession *backendSession = nullptr;
  ProtocolDebugSession *authenticationSession = nullptr;
  HttpPathParameters *pathParameters = nullptr;
  HttpDocumentationView *documentation = nullptr;
  void openBackendApi(bool mergeCurrent = false);
  void categorizeBackendApi();
  void applyDocumentExamples(bool replace);
  std::unique_ptr<HttpProjectStore> projects;
  std::unique_ptr<HttpSequenceRunner> sequence;
  HttpAssertionsEditor *assertions = nullptr;
  QPlainTextEdit *assertionView = nullptr, *sequenceView = nullptr;
  QPushButton *sequenceButton = nullptr;
  QJsonArray pendingAssertions;
  QJsonObject assertionReport;
  void openSequence();
  bool startSequence(const QStringList &ids, bool continueOnFailure,
                     QString *error);
  void showSequence();
  HttpProjectPanel *projectPanel = nullptr;
  QComboBox *requestFolder = nullptr;
  KeyValues *extraction = nullptr;
  QString defaultProject, browsingProject, handledResponse;
  quint64 extractionRevision = 0;
  QString extractionProject, extractionEnvironment;
  QJsonArray pendingExtraction;
  bool http, dark = true, dirty = false, loading = false, allMasked = false,
             warningError = true;
  quint64 lastEpoch = 0, selected = 0;
  SecretSamples secrets;
  QLineEdit *url, *name, *token, *username, *password, *subprotocol, *caFile,
      *closeReason;
  QComboBox *method, *auth, *bodyKind, *messageKind;
  QSpinBox *timeout, *cap, *closeCode;
  KeyValues *query, *headers, *formBody;
  QPlainTextEdit *body, *message, *responseBody, *responseJson,
      *responseHeaders, *responseHex, *requestPreview = nullptr;
  QWidget *authentication, *bodyEditor, *handshake, *composer, *libraryPanel;
  QTabWidget *requestTabs, *responseTabs;
  QStackedWidget *workspaceModes = nullptr;
  QToolButton *docsMode = nullptr, *debugMode = nullptr;
  QLabel *requestTitle = nullptr, *breadcrumb = nullptr, *savedState = nullptr;
  QWidget *debugWorkspace = nullptr;
  QDialog *identityDialog = nullptr;
  QHash<QString, int> viewModeById;
  QHash<QString, QJsonObject> operationContext;
  struct LiveEditor {
    QJsonObject execution, editor;
    QString projectId, requestId;
    qsizetype bytes = 0;
  };
  QHash<QString, LiveEditor> liveEditors;
  QJsonObject rawEditor() const;
  QString liveEditorKey(const QString &requestId) const;
  QJsonObject restoreLiveEditor(QJsonObject request) const;
  void pruneLiveEditors();
  QLabel *recordContext = nullptr;
  void updateIdentity();
  void setWorkspaceMode(int mode);
  void editRequestIdentity();
  QSplitter *vertical;
  QPushButton *primary, *messageSend, *save, *previous, *next;
  QCheckBox *paused, *showSensitive;
  QString displayPreferenceProject;
  bool displayPreferenceVisible = false;
  QLabel *status, *warning, *historyHint, *pageHint, *empty;
  QLabel *libraryEmpty = nullptr;
  QLabel *authHint = nullptr;
  QTableView *log;
  Timeline *timeline;
  QListWidget *library = nullptr;
  HttpRequestLibrary *httpLibrary = nullptr;
  QLineEdit *search;
  QSplitter *horizontal = nullptr;
  QToolButton *libraryToggle = nullptr;
  QVector<QWidget *> libraryContents;
  bool libraryCollapsed = false;
  bool sidebarRestored = false;
  QJsonArray saved;
  QString draftId;
  QString historyIdentity = QUuid::createUuid().toString(QUuid::WithoutBraces);
  int page = 0;
  QTimer refreshTimer;
  ProtocolDebugSession::Phase shownPhase = ProtocolDebugSession::Phase::Idle;
  bool shownWrite = false;
  Impl(ProtocolDebugPage *owner, ProtocolDebugSession::Mode m, QSettings *store)
      : q(owner), mode(m), settings(store),
        session(new ProtocolDebugSession(m, owner)),
        http(m == ProtocolDebugSession::Mode::Http) {
    if (http) {
      backendSession =
          new ProtocolDebugSession(ProtocolDebugSession::Mode::Http, owner);
      authenticationSession =
          new ProtocolDebugSession(ProtocolDebugSession::Mode::Http, owner);
      projects = std::make_unique<HttpProjectStore>(settings);
      defaultProject =
          projects->projects().first().toObject().value("id").toString();
      browsingProject = projects->projectId();
    }
    build();
    if (http)
      qApp->installEventFilter(this);
    if (projects) {
      sequence = std::make_unique<HttpSequenceRunner>(projects.get(), session);
      connect(sequence.get(), &HttpSequenceRunner::changed, q, [this] {
        showSequence();
        projectPanel->refresh();
        controls();
      });
    }
    if (projects)
      for (auto *protocol : {session, backendSession, authenticationSession})
        protocol->setContextValidator([this](const QJsonObject &parameters) {
          const auto context =
              parameters.value("httpProjectContext").toObject();
          if (context.isEmpty())
            return QString();
          if (context.value("projectId").toString() != projects->projectId() ||
              context.value("environmentId").toString() !=
                  projects->environmentId() ||
              context.value("revision").toDouble() !=
                  double(projects->revision()))
            return QStringLiteral(
                "确认期间项目/环境/变量已变更，请重新发送。旧活动已保留。");
          return QString();
        });
    loadLibrary();
    refresh();
  }
  bool eventFilter(QObject *watched, QEvent *event) override {
    if (http && watched == q && event->type() == QEvent::Show &&
        !sidebarRestored) {
      sidebarRestored = true;
      QTimer::singleShot(0, q, [this] { restoreSidebarWidth(); });
    }
    if (http && workspaceModes && workspaceModes->currentIndex() == 0 &&
        event->type() == QEvent::ShortcutOverride) {
      auto *keyEvent = static_cast<QKeyEvent *>(event);
      auto *widget = qobject_cast<QWidget *>(watched);
      if (widget && (widget == q || q->isAncestorOf(widget)) &&
          (keyEvent->modifiers() & Qt::ControlModifier) &&
          (keyEvent->key() == Qt::Key_Return ||
           keyEvent->key() == Qt::Key_Enter)) {
        keyEvent->accept();
        return true;
      }
    }
    // Embedded pages delegate Ctrl+K to their host's single QAction. A
    // standalone page handles the key directly without registering a competing
    // WindowShortcut.
    if (http && q->isWindow() &&
        (event->type() == QEvent::ShortcutOverride ||
         event->type() == QEvent::KeyPress)) {
      auto *keyEvent = static_cast<QKeyEvent *>(event);
      auto *widget = qobject_cast<QWidget *>(watched);
      if (widget && (widget == q || q->isAncestorOf(widget)) &&
          keyEvent->modifiers() == Qt::ControlModifier &&
          keyEvent->key() == Qt::Key_K) {
        keyEvent->accept();
        if (event->type() == QEvent::KeyPress)
          q->focusRequestSearch();
        return true;
      }
    }
    return QObject::eventFilter(watched, event);
  }
  void restoreSidebarWidth() {
    const int minimumWidth =
        libraryCollapsed ? std::max(80, libraryPanel->minimumSizeHint().width())
                         : (http ? 220 : 180);
    libraryPanel->setMinimumWidth(minimumWidth);
    libraryPanel->setMaximumWidth(libraryCollapsed ? std::max(100, minimumWidth)
                                                   : (http ? 520 : 420));
    if (!horizontal)
      return;
    const int available =
        std::max(0, horizontal->width() - horizontal->handleWidth());
    const int preferredWidth =
        libraryCollapsed
            ? minimumWidth
            : std::clamp(
                  settings ? settings->value("httpWorkbench/sidebarWidth", 280)
                                 .toInt()
                           : 280,
                  220, 520);
    const int width =
        std::min(preferredWidth, std::max(minimumWidth, available - 240));
    horizontal->setSizes({width, std::max(240, available - width)});
  }
  QString key() const {
    return http ? "manual/httpLibrary" : "manual/webSocketLibrary";
  }
  void mark() {
    if (!loading) {
      dirty = true;
      updateIdentity();
    }
  }
  void warn(const QString &value, bool failure = true) {
    warningError = failure;
    const auto theme=design::soft::colors(dark);
    warning->setStyleSheet(QString("color:%1;padding:4px 0")
                               .arg((failure?theme.error:theme.accent).name()));
    warning->setText(redactText(value.left(4096), secrets));
    warning->setVisible(!value.isEmpty());
  }
  void bounded(QPlainTextEdit *input) {
    if (input->toPlainText().size() > InputLimit) {
      QSignalBlocker block(input);
      auto cursor = input->textCursor();
      cursor.setPosition(InputLimit);
      cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
      cursor.removeSelectedText();
      warn(QStringLiteral("编辑内容超过1Mi字符；超出部分未保留，请检查内容。"));
    }
    mark();
  }
  void build();
  void pruneOperationContext();
  void refresh();
  void showEntry();
  void showHttpRecordStatus(const ProtocolDebugEntry *item);
  void controls();
  void captureSecrets();
  QJsonObject parameters(QString *error, bool templateMode = false) const;
  void projectDefinitionsChanged();
  void updateAuthPresentation();
  void processExtraction();
  QJsonArray extractionRules() const;
  void exportProject();
  bool importProjectDocument(const QJsonObject &document, QString *error);
  void importProject();
  QJsonObject draft(QString *error) const;
  bool agreeToReplace() {
    if (!dirty)
      return true;
    if (http) {
      QMessageBox dialog(
          QMessageBox::Question, QStringLiteral("切换接口"),
          QStringLiteral("当前请求有未保存编辑，请先保存或放弃。"),
          QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, q);
      dialog.setObjectName("protocolDraftReplaceConfirmation");
      dialog.setDefaultButton(QMessageBox::Cancel);
      const auto result = dialog.exec();
      if (result == QMessageBox::Save) {
        QString error;
        if (!saveDraft(&error)) {
          warn(error);
          return false;
        }
        return true;
      }
      return result == QMessageBox::Discard;
    }
    QMessageBox dialog(
        QMessageBox::Question, QStringLiteral("载入请求配置"),
        QStringLiteral("载入会放弃当前未保存编辑；不会发送请求或建立连接。"),
        QMessageBox::Yes | QMessageBox::No, q);
    dialog.setObjectName("protocolDraftReplaceConfirmation");
    dialog.setDefaultButton(QMessageBox::No);
    return dialog.exec() == QMessageBox::Yes;
  }
  bool applyDraft(const QJsonObject &doc, QString *error);
  bool saveDraft(QString *error);
  void loadLibrary();
  void refreshLibrary();
  bool writeLibrary(QString *error = nullptr);
  void primaryAction();
  void sendMessage();
};
void ProtocolDebugPage::Impl::build() {
  q->setObjectName(http ? "httpDebugPage" : "webSocketDebugPage");
  auto *outer = new QHBoxLayout(q);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);
  libraryPanel = new QWidget;
  libraryPanel->setObjectName("protocolLibraryPanel");
  libraryPanel->setMinimumWidth(http ? 220 : 180);
  libraryPanel->setMaximumWidth(http ? 520 : 420);
  auto *side = new QVBoxLayout(libraryPanel);
  side->setContentsMargins(12, 12, 12, 12);
  side->setSpacing(8);
  auto *title = text(http ? QStringLiteral("HTTP 请求")
                          : QStringLiteral("WebSocket 连接"));
  title->setFont(design::font(13, false, true));
  side->addWidget(title);
  libraryContents.append(title);
  if (http) {
    projectPanel = new HttpProjectPanel(projects.get(), q);
    side->insertWidget(1, projectPanel->navigationWidget());
    libraryContents.append(projectPanel->navigationWidget());
    projectPanel->beforeContextChange = [this](bool discardDraft) {
      if (session->active()) {
        warn(QStringLiteral("请先完成或取消请求，再切换项目/环境。"));
        return false;
      }
      return !discardDraft || agreeToReplace();
    };
    projectPanel->contextChanged = [this] {
      if (browsingProject == projects->projectId()) {
        projectDefinitionsChanged();
        return;
      }
      browsingProject = projects->projectId();
      QString error;
      applyDraft({{"schemaVersion", 1},
                  {"kind", "http"},
                  {"name", ""},
                  {"params", QJsonObject{{"url", ""}, {"method", "GET"}}},
                  {"editor", QJsonObject{}}},
                 &error);
      projectDefinitionsChanged();
    };
    projectPanel->definitionsChanged = [this] { projectDefinitionsChanged(); };
    projectPanel->exportRequested = [this] { exportProject(); };
    projectPanel->importRequested = [this] { importProject(); };
    projectPanel->categorizeRequested = [this] { categorizeBackendApi(); };
    projectPanel->updateRequested = [this] { openBackendApi(true); };
    projectPanel->sourceRequested = [this] { openBackendApi(false); };
    projectPanel->syncRequested = [this] {
      if (q->findChild<QDialog *>("backendApiSyncDialog")) {
        q->findChild<QDialog *>("backendApiSyncDialog")->raise();
        return;
      }
      showBackendApiSync(q, projects.get(), backendSession,
                         [this](const QJsonObject &incoming, QString *error) {
                           return q->importBackendApiProject(incoming, error);
                         });
    };
    projectPanel->projectRemoved = [this](const QString &) {
      saved = projects->requests();
      refreshLibrary();
    };
  }
  if (http) {
    auto *getApi = btn(QStringLiteral("导入接口定义…"), "httpBackendApiOpen");
    getApi->setToolTip(QStringLiteral(
        "读取OpenAPI/Swagger接口定义，浏览说明并导入请求。打开不会通信。"));
    side->addWidget(getApi);
    libraryContents.append(getApi);
    connect(getApi, &QPushButton::clicked, q, [this] { openBackendApi(); });
    auto *newRequest =
        btn(QStringLiteral("＋ 新建请求"), "httpQuickNewRequest");
    newRequest->setToolTip(QStringLiteral("创建未保存的HTTP调试草稿。"));
    side->addWidget(newRequest);
    libraryContents.append(newRequest);
    connect(newRequest, &QPushButton::clicked, q, [this] {
      if (session->active()) {
        warn(QStringLiteral("活动会话已保留；请先取消请求，再创建草稿。"));
        return;
      }
      if (dirty && QMessageBox::question(q, QStringLiteral("新建草稿"),
                                         QStringLiteral("放弃当前未保存编辑？"),
                                         QMessageBox::Yes | QMessageBox::No,
                                         QMessageBox::No) != QMessageBox::Yes)
        return;
      QString error;
      applyDraft(
          {{"schemaVersion", 1},
           {"kind", "http"},
           {"name", ""},
           {"params", QJsonObject{{"url", "{{base_url}}/"}, {"method", "GET"}}},
           {"editor", QJsonObject{}},
           {"folder", QString()}},
          &error);
      warn({});
    });
  }
  search = line("protocolLibrarySearch", 256);
  search->setPlaceholderText(http
                                 ? QStringLiteral("搜索名称、方法、路径、标签…")
                                 : QStringLiteral("搜索连接…"));
  side->addWidget(search);
  libraryContents.append(search);
  if (http) {
    httpLibrary = new HttpRequestLibrary;
    httpLibrary->setObjectName("protocolLibrary");
    side->addWidget(httpLibrary, 1);
    libraryContents.append(httpLibrary);
  } else {
    library = new QListWidget;
    library->setObjectName("protocolLibrary");
    library->setWordWrap(false);
    side->addWidget(library, 1);
    libraryContents.append(library);
  }
  libraryEmpty =
      text(http ? QStringLiteral(
                      "当前项目还没有请求。\n导入接口定义，或新建草稿并保存。")
                : QStringLiteral("还没有保存连接。\n编辑后点击“保存连接”。"),
           "protocolLibraryEmpty");
  side->addWidget(libraryEmpty);
  libraryContents.append(libraryEmpty);
  auto *sideHint =
      text(http ? QStringLiteral("单击接口查看 · 分类可折叠 · 不自动通信")
                : QStringLiteral("双击载入 · 不自动通信\n默认保存会遮蔽凭据"));
  sideHint->setProperty("muted", true);
  if (!http)
    side->addWidget(sideHint);
  else {
    sideHint->setParent(libraryPanel);
    sideHint->hide();
  }
  if (!http)
    libraryContents.append(sideHint);
  libraryToggle = new QToolButton(libraryPanel);
  libraryToggle->setObjectName("protocolLibraryToggle");
  libraryToggle->setText(QStringLiteral("收起目录"));
  libraryToggle->setToolTip(
      QStringLiteral("收起目录；再次点击仍可恢复接口访问"));
  libraryToggle->setCheckable(true);
  side->insertWidget(0, libraryToggle, 0, Qt::AlignTop);
  auto *work = new QWidget;
  auto *layout = new QVBoxLayout(work);
  layout->setContentsMargins(16, 12, 16, 10);
  layout->setSpacing(8);
  if (projectPanel)
    layout->addWidget(projectPanel);
  auto *heading = new QHBoxLayout;
  auto *titleText = text(http ? QStringLiteral("HTTP 请求 / 响应")
                              : QStringLiteral("WebSocket 双向消息"),
                         "protocolTitle");
  titleText->setFont(design::font(16, false, true));
  requestTitle = titleText;
  heading->addWidget(titleText, 1);
  heading->addStretch();
  auto *fresh = btn(QStringLiteral("新建草稿"), "protocolNew");
  fresh->setToolTip(
      QStringLiteral("开始未保存的编辑；保存后才加入当前请求或连接列表。"));
  save = btn(http ? QStringLiteral("保存请求") : QStringLiteral("保存连接"),
             "protocolSave");
  save->setToolTip(
      http ? QStringLiteral(
                 "保存当前请求；已载入的请求会原位更新，改名不会另建请求。")
           : QStringLiteral("保存当前连接配置；改名会更新同一条连接。"));
  auto *import =
      btn(http ? QStringLiteral("导入请求") : QStringLiteral("导入连接"),
          "protocolImport");
  auto *exportButton =
      btn(http ? QStringLiteral("导出请求") : QStringLiteral("导出连接"),
          "protocolExport");
  import->setToolTip(
      http ? QStringLiteral("导入一个请求到编辑器；保存后加入当前项目。整项目导"
                            "入请使用左侧管理菜单。")
           : QStringLiteral("导入单条WebSocket连接配置到编辑器。"));
  exportButton->setToolTip(
      http ? QStringLiteral(
                 "导出当前请求（含未保存编辑）；整项目导出请使用左侧管理菜单。")
           : QStringLiteral("导出当前连接配置（含未保存编辑）。"));
  auto *remove =
      btn(http ? QStringLiteral("删除请求") : QStringLiteral("删除连接"),
          "protocolDelete");
  remove->setToolTip(
      QStringLiteral("删除左侧列表选中的已保存项，不是清空当前编辑器。"));
  for (auto *b : {fresh, save, import, exportButton, remove}) {
    b->setProperty("textAction", true);
    if (!http || b == save)
      heading->addWidget(b);
    else {
      b->setParent(work);
      b->hide();
    }
  }
  QMenu *requestMenu = nullptr;
  if (http) {
    savedState = text({}, "httpRequestSavedState");
    savedState->setProperty("muted", true);
    heading->addWidget(savedState);
    auto *more = new QToolButton;
    more->setObjectName("httpRequestMore");
    more->setText(QStringLiteral("···"));
    more->setAccessibleName(QStringLiteral("请求更多操作"));
    more->setToolTip(QStringLiteral("重命名、调整分类、导入、导出与删除"));
    more->setPopupMode(QToolButton::InstantPopup);
    requestMenu = new QMenu(more);
    more->setMenu(requestMenu);
    auto *identity =
        requestMenu->addAction(QStringLiteral("重命名 / 调整分类…"));
    identity->setObjectName("httpRequestIdentity");
    connect(identity, &QAction::triggered, q,
            [this] { editRequestIdentity(); });
    for (auto *b : {fresh, import, exportButton, remove}) {
      auto *action = requestMenu->addAction(b->text());
      action->setObjectName(b->objectName() + "Action");
      connect(action, &QAction::triggered, b, &QPushButton::click);
    }
    heading->addWidget(more);
  }
  if (http) {
    sequenceButton = btn(QStringLiteral("顺序联调"), "httpSequenceRun");
    sequenceButton->setProperty("textAction", true);
    sequenceButton->setParent(work);
    sequenceButton->hide();
    auto *sequenceAction = requestMenu->addAction(sequenceButton->text());
    sequenceAction->setObjectName("httpSequenceRunAction");
    connect(sequenceAction, &QAction::triggered, sequenceButton,
            &QPushButton::click);
    connect(sequenceButton, &QPushButton::clicked, q,
            [this] { openSequence(); });
  }
  layout->addLayout(heading);
  if (http) {
    breadcrumb = text({}, "httpRequestBreadcrumb");
    breadcrumb->setProperty("muted", true);
    layout->addWidget(breadcrumb);
    auto *modeRow = new QHBoxLayout;
    docsMode = new QToolButton;
    docsMode->setObjectName("httpDocumentationMode");
    docsMode->setText(QStringLiteral("接口文档"));
    docsMode->setCheckable(true);
    debugMode = new QToolButton;
    debugMode->setObjectName("httpDebugMode");
    debugMode->setText(QStringLiteral("调试请求"));
    debugMode->setCheckable(true);
    modeRow->addWidget(docsMode);
    modeRow->addWidget(debugMode);
    modeRow->addStretch();
    layout->addLayout(modeRow);
    workspaceModes = new QStackedWidget;
    workspaceModes->setObjectName("httpWorkspaceModes");
    documentation = new HttpDocumentationView(true);
    workspaceModes->addWidget(documentation);
    debugWorkspace = new QWidget;
    workspaceModes->addWidget(debugWorkspace);
    layout->addWidget(workspaceModes, 1);
    layout = new QVBoxLayout(debugWorkspace);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    connect(docsMode, &QToolButton::clicked, q,
            [this] { setWorkspaceMode(0); });
    connect(debugMode, &QToolButton::clicked, q,
            [this] { setWorkspaceMode(1); });
  }
  name = line("protocolName", 128);
  name->setPlaceholderText(
      http ? QStringLiteral("请求名称，例如：用户登录、查询订单")
           : QStringLiteral("连接名称，例如：实时消息"));
  name->setToolTip(
      http
          ? QStringLiteral("名称用于在当前项目中识别接口请求，与服务地址无关。")
          : QStringLiteral("名称用于识别保存的WebSocket连接。"));
  if (!http)
    layout->addWidget(name);
  if (http) {
    identityDialog = new QDialog(q);
    identityDialog->setObjectName("httpRequestIdentityDialog");
    identityDialog->setWindowTitle(QStringLiteral("请求名称与分类"));
    identityDialog->resize(480, 200);
    auto *identityLayout = new QFormLayout(identityDialog);
    identityLayout->addRow(QStringLiteral("请求名称"), name);
    requestFolder = new QComboBox;
    requestFolder->setObjectName("httpRequestFolder");
    identityLayout->addRow(QStringLiteral("保存到分类"), requestFolder);
    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    identityLayout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, identityDialog,
            &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, identityDialog,
            &QDialog::reject);
    connect(requestFolder, &QComboBox::currentIndexChanged, q,
            [this] { mark(); });
  }
  auto *urlRow = new QHBoxLayout;
  urlRow->setSpacing(8);
  method = new QComboBox;
  method->setObjectName("protocolMethod");
  method->addItems(
      {"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"});
  method->setFixedWidth(128);
  method->setVisible(http);
  urlRow->addWidget(method);
  url = line("protocolUrl", 4096);
  url->setPlaceholderText(http ? "{{base_url}}/api/...  或完整URL"
                               : "wss://example.com/socket");
  urlRow->addWidget(url, 1);
  primary = btn(http ? QStringLiteral("发送请求") : QStringLiteral("连接"),
                "protocolPrimary");
  primary->setProperty("primary", true);
  primary->setMinimumWidth(96);
  primary->setToolTip(http ? QStringLiteral("Ctrl+Enter 发送 / 取消请求")
                           : QStringLiteral("明确建立或断开WebSocket连接"));
  urlRow->addWidget(primary);
  layout->addLayout(urlRow);
  auto *addressHelp =
      text(http ? QStringLiteral("环境配置服务地址；此处填写 "
                                 "{{base_url}}/接口路径，也可使用完整URL。")
                : QString(),
           "httpRequestAddressHelp");
  addressHelp->setProperty("muted", true);
  addressHelp->hide();
  addressHelp->setParent(q);
  warning = text({}, "protocolWarning");
  warning->setProperty("warning", true);
  warning->hide();
  if (http)
    static_cast<QVBoxLayout *>(work->layout())
        ->insertWidget(
            static_cast<QVBoxLayout *>(work->layout())->indexOf(workspaceModes),
            warning);
  else
    layout->addWidget(warning);
  vertical = new QSplitter(Qt::Vertical);
  vertical->setObjectName("protocolVerticalSplitter");
  vertical->setChildrenCollapsible(false);
  vertical->setHandleWidth(5);
  layout->addWidget(vertical, 1);
  auto *request = new design::soft::Panel;
  request->setObjectName("protocolRequestCard");
  auto *requestLayout = new QVBoxLayout(request);
  requestLayout->setContentsMargins(8, 6, 8, 8);
  requestLayout->setSpacing(6);
  requestTabs = new QTabWidget;
  requestTabs->setObjectName("protocolRequestTabs");
  query = new KeyValues(
      "protocolQuery",
      QStringLiteral("只发送启用的参数；保留URL自带query，并追加这些参数。"));
  headers = new KeyValues(
      "protocolHeaders",
      QStringLiteral("只发送启用的请求头；认证页签可生成Authorization。"));
  if (http) {
    auto *parametersPane = new QWidget;
    auto *parametersLayout = new QVBoxLayout(parametersPane);
    parametersLayout->setContentsMargins(0, 0, 0, 0);
    parametersLayout->setSizeConstraint(QLayout::SetMinimumSize);
    pathParameters = new HttpPathParameters;
    parametersLayout->addWidget(pathParameters);
    parametersLayout->addWidget(query, 1);
    // Keep each section's layout minimum intact when the response pane leaves
    // less height than the parameters need; overflow belongs in this viewport.
    auto *parametersScroll = new QScrollArea;
    parametersScroll->setObjectName("httpParametersScroll");
    parametersScroll->setFrameShape(QFrame::NoFrame);
    parametersScroll->setWidgetResizable(true);
    parametersScroll->setWidget(parametersPane);
    requestTabs->addTab(parametersScroll, QStringLiteral("参数"));
    connect(pathParameters, &HttpPathParameters::changed, q,
            [this] { mark(); });
  } else
    requestTabs->addTab(query, QStringLiteral("参数"));
  requestTabs->addTab(headers, QStringLiteral("请求头"));
  authentication = new QWidget;
  auto *authLayout = new QFormLayout(authentication);
  authLayout->setContentsMargins(12, 12, 12, 12);
  authLayout->setSpacing(8);
  auth = new QComboBox;
  auth->setObjectName("protocolAuthKind");
  auth->addItems({QStringLiteral("无认证（此请求不生成认证头）"),
                  httpAuthName("bearer"), httpAuthName("basic")});
  if (http) {
    auth->addItem(QStringLiteral("继承项目认证"));
    auth->setCurrentIndex(3);
  }
  token = line("protocolBearer", 16384);
  token->setEchoMode(QLineEdit::Password);
  username = line("protocolUsername", 4096);
  password = line("protocolPassword", 16384);
  password->setEchoMode(QLineEdit::Password);
  authLayout->addRow(QStringLiteral("认证方式"), auth);
  authLayout->addRow("Token", token);
  authLayout->addRow(QStringLiteral("用户名"), username);
  authLayout->addRow(QStringLiteral("密码"), password);
  authHint = text({}, "protocolAuthDescription");
  authLayout->addRow(authHint);
  if (http) {
    auto *oauthButton =
        btn(QStringLiteral("OAuth / OIDC 登录…"), "httpOAuthLogin");
    authLayout->addRow(oauthButton);
    connect(oauthButton, &QPushButton::clicked, q, [this] {
      if (authenticationSession->active()) {
        warn(QStringLiteral("请先结束当前认证活动。"));
        return;
      }
      const auto schemes =
          documentation->documentation().value("securitySchemes").toObject();
      QJsonObject scheme;
      for (auto it = schemes.begin(); it != schemes.end(); ++it) {
        const auto candidate = it.value().toObject();
        if (candidate.value("type") == "oauth2" ||
            candidate.value("type") == "openIdConnect") {
          scheme = candidate;
          break;
        }
      }
      const QJsonObject context{{"projectId", projects->projectId()},
                                {"environmentId", projects->environmentId()},
                                {"revision", double(projects->revision())}};
      showOAuthLogin(q, authenticationSession, scheme, context,
                     [this](const QString &accessToken) {
                       auth->setCurrentIndex(1);
                       token->setText(accessToken);
                       mark();
                     });
    });
  }
  requestTabs->addTab(authentication, QStringLiteral("认证"));
  bodyEditor = new QWidget(q);
  auto *bodyLayout = new QVBoxLayout(bodyEditor);
  bodyLayout->setContentsMargins(10, 8, 10, 8);
  bodyLayout->setSpacing(6);
  bodyKind = new QComboBox;
  bodyKind->setObjectName("protocolBodyKind");
  bodyKind->addItems({QStringLiteral("无Body"), QStringLiteral("原文（UTF-8）"),
                      "JSON", QStringLiteral("表单（URL编码 / multipart）")});
  bodyLayout->addWidget(bodyKind);
  body = editor("protocolRequestBody");
  body->setPlaceholderText(
      QStringLiteral("请求体；编辑不发送。JSON模式会验证并设置Content-Type。"));
  bodyLayout->addWidget(body, 1);
  formBody = new KeyValues(
      "protocolFormBody",
      QStringLiteral("文本字段按UTF-8编码；文件字段可右键选择本地文件。"));
  bodyLayout->addWidget(formBody, 1);
  if (http)
    requestTabs->addTab(bodyEditor, QStringLiteral("Body"));
  else
    bodyEditor->hide();
  handshake = new QWidget;
  auto *advanced = new QFormLayout(handshake);
  advanced->setContentsMargins(12, 10, 12, 10);
  advanced->setSpacing(8);
  timeout = new QSpinBox;
  timeout->setObjectName("protocolTimeout");
  timeout->setRange(1, 60000);
  timeout->setValue(10000);
  timeout->setSuffix(" ms");
  cap = new QSpinBox;
  cap->setObjectName("protocolCapacity");
  cap->setRange(1, 8192);
  cap->setValue(1024);
  cap->setSuffix(" KiB");
  subprotocol = line("protocolSubprotocol", 256);
  subprotocol->setParent(q);
  subprotocol->setVisible(!http);
  caFile = line("protocolCaFile", 4096);
  advanced->addRow(QStringLiteral("操作超时"), timeout);
  advanced->addRow(http ? QStringLiteral("响应Body上限")
                        : QStringLiteral("单条消息上限"),
                   cap);
  if (!http)
    advanced->addRow(QStringLiteral("子协议（可选）"), subprotocol);
  advanced->addRow(QStringLiteral("CA文件（可选）"), caFile);
  advanced->addRow(text(QStringLiteral(
      "TLS校验证书链与主机名；HTTP重定向保留原响应，不自动跟随。")));
  requestTabs->addTab(handshake, QStringLiteral("设置"));
  if (http) {
    extraction = new KeyValues(
        "httpExtractionRules",
        QStringLiteral(
            "启用规则后，成功响应保存为当前环境运行变量（默认敏感）。名称为变量"
            "名，值为$.data.access_token等字段路径；响应头用header:名称。"));
    requestTabs->addTab(extraction, QStringLiteral("响应提取"));
    extraction->changed = [this] { mark(); };
    assertions = new HttpAssertionsEditor;
    assertions->changed = [this] { mark(); };
    requestTabs->addTab(assertions, QStringLiteral("响应断言"));
  }
  requestLayout->addWidget(requestTabs, 1);
  composer = new QWidget(q);
  auto *compose = new QVBoxLayout(composer);
  compose->setContentsMargins(0, 0, 0, 0);
  compose->setSpacing(5);
  auto *messageTools = new QHBoxLayout;
  messageKind = new QComboBox;
  messageKind->setObjectName("protocolMessageKind");
  messageKind->addItems(
      {QStringLiteral("UTF-8 文本"), QStringLiteral("HEX 二进制")});
  messageTools->addWidget(messageKind);
  messageTools->addStretch();
  messageSend = btn(QStringLiteral("发送消息"), "protocolSendMessage");
  messageSend->setProperty("primary", true);
  messageTools->addWidget(messageSend);
  compose->addLayout(messageTools);
  message = editor("protocolMessage");
  message->setMinimumHeight(68);
  message->setMaximumHeight(140);
  message->setPlaceholderText(QStringLiteral(
      "完整一条消息；不会自动添加换行，支持空消息。Ctrl+Enter发送。"));
  compose->addWidget(message, 1);
  auto *closing = new QHBoxLayout;
  closeCode = new QSpinBox;
  closeCode->setObjectName("protocolCloseCode");
  closeCode->setRange(1000, 4999);
  closeCode->setValue(1000);
  closeCode->setFixedWidth(80);
  closeReason = line("protocolCloseReason", 123);
  closeReason->setPlaceholderText(
      QStringLiteral("断开原因（可选，最多123 UTF-8字节）"));
  closing->addWidget(text(QStringLiteral("关闭码")));
  closing->addWidget(closeCode);
  closing->addWidget(closeReason, 1);
  compose->addLayout(closing);
  if (!http)
    requestLayout->addWidget(composer);
  else
    composer->hide();
  vertical->addWidget(request);
  auto *response = new design::soft::Panel;
  response->setObjectName("protocolResponseCard");
  auto *responseLayout = new QVBoxLayout(response);
  responseLayout->setContentsMargins(12, 10, 12, 8);
  responseLayout->setSpacing(6);
  auto *statusRow = new QHBoxLayout;
  status = text({}, "protocolStatus");
  status->setFont(design::font(12, false, true));
  statusRow->addWidget(status, 1);
  showSensitive = new QCheckBox(QStringLiteral("显示敏感值"));
  showSensitive->setObjectName("protocolShowSensitive");
  showSensitive->setToolTip(QStringLiteral(
      "显示真实Token、认证头与响应值；复制和导出使用当前显示内容。"));
  statusRow->addWidget(showSensitive);
  connect(showSensitive, &QCheckBox::toggled, q, [this](bool visible) {
    token->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
    password->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
    showEntry();
    if (http && visible &&
        QJsonDocument(rawEditor())
            .toJson(QJsonDocument::Compact)
            .contains(QStringLiteral("已遮蔽").toUtf8()))
      warn(QStringLiteral("这些字段只有已保存的遮蔽占位，原值不在当前运行期；请"
                          "重新填写或引用登录运行变量，显示开关不会猜测原值。"),
           false);
  });
  paused = new QCheckBox(QStringLiteral("暂停显示"));
  paused->setObjectName("protocolPauseDisplay");
  paused->setVisible(!http);
  statusRow->addWidget(paused);
  auto *clear = btn(QStringLiteral("清空"), "protocolClear");
  auto *copy = btn(QStringLiteral("复制预览"), "protocolCopy");
  auto *exportPreview =
      btn(QStringLiteral("导出预览"), "protocolExportPreview");
  for (auto *b : {clear, copy, exportPreview}) {
    b->setProperty("textAction", true);
    statusRow->addWidget(b);
  }
  if (http) {
    auto *history = new QToolButton;
    history->setObjectName("httpHistoryToggle");
    history->setText(QStringLiteral("历史"));
    history->setAccessibleName(QStringLiteral("打开或关闭请求历史"));
    history->setCheckable(true);
    heading->addWidget(history);
    connect(history, &QToolButton::toggled, q, [this](bool open) {
      if (open)
        setWorkspaceMode(1);
      log->setVisible(open);
      historyHint->setVisible(open);
    });
  }
  responseLayout->addLayout(statusRow);
  if (http) {
    recordContext = text({}, "httpResponseRecordContext");
    recordContext->setProperty("muted", true);
    responseLayout->addWidget(recordContext);
  }
  historyHint = text({}, "protocolHistoryHint");
  historyHint->setProperty("muted", true);
  responseLayout->addWidget(historyHint);
  auto *resultSplit = new QSplitter(Qt::Horizontal);
  resultSplit->setObjectName("protocolResultSplitter");
  timeline = new Timeline;
  timeline->setParent(q);
  log = new QTableView;
  log->setObjectName("protocolHistory");
  log->setModel(timeline);
  log->setSelectionBehavior(QAbstractItemView::SelectRows);
  log->setSelectionMode(QAbstractItemView::SingleSelection);
  log->setEditTriggers(QAbstractItemView::NoEditTriggers);
  log->verticalHeader()->hide();
  log->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
  log->setColumnWidth(0, 138);
  log->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
  log->setColumnWidth(1, 86);
  log->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  log->setMinimumWidth(http ? 220 : 340);
  resultSplit->addWidget(log);
  if (http) {
    log->hide();
    historyHint->hide();
  }
  auto *details = new QWidget;
  auto *detailLayout = new QVBoxLayout(details);
  detailLayout->setContentsMargins(0, 0, 0, 0);
  detailLayout->setSpacing(4);
  responseTabs = new QTabWidget;
  responseTabs->setObjectName("protocolResponseTabs");
  responseBody = editor("protocolResponseBody", true);
  responseJson = editor("protocolResponseJson", true);
  responseHeaders = editor("protocolResponseHeaders", true);
  responseHex = editor("protocolResponseHex", true);
  responseTabs->addTab(responseBody, http ? "Body" : QStringLiteral("消息"));
  if (http) {
    responseTabs->addTab(responseJson, "JSON");
    responseTabs->addTab(responseHeaders, "Headers");
  } else {
    responseJson->setParent(q);
    responseHeaders->setParent(q);
    responseJson->hide();
    responseHeaders->hide();
  }
  responseTabs->addTab(responseHex, "HEX");
  if (http) {
    requestPreview = editor("protocolSentRequest", true);
    responseTabs->addTab(requestPreview, QStringLiteral("已发送请求"));
  }
  if (http) {
    assertionView = editor("httpAssertionResults", true);
    assertionView->setPlainText(
        QStringLiteral("发送请求后检查已配置的响应断言。"));
    responseTabs->addTab(assertionView, QStringLiteral("断言"));
    auto *pane = new QWidget;
    auto *box = new QVBoxLayout(pane);
    box->setContentsMargins(0, 0, 0, 0);
    sequenceView = editor("httpSequenceResults", true);
    sequenceView->setPlainText(
        QStringLiteral("选择已保存请求，点击“顺序联调”开始。"));
    box->addWidget(sequenceView, 1);
    auto *exportResult =
        btn(QStringLiteral("导出联调报告（值省略）"), "httpSequenceExport");
    box->addWidget(exportResult);
    connect(exportResult, &QPushButton::clicked, q, [this] {
      if (!sequence || sequence->report().value("runId").toString().isEmpty())
        return;
      const auto path = QFileDialog::getSaveFileName(
          q, QStringLiteral("导出联调结果"), {}, "JSON (*.json)");
      if (path.isEmpty())
        return;
      QSaveFile file(path);
      const auto bytes = QJsonDocument(sequence->report()).toJson();
      if (!file.open(QIODevice::WriteOnly) ||
          file.write(bytes) != bytes.size() || !file.commit())
        warn(QStringLiteral("联调报告导出失败。"));
    });
    responseTabs->addTab(pane, QStringLiteral("联调结果"));
  }
  detailLayout->addWidget(responseTabs, 1);
  auto *pageRow = new QHBoxLayout;
  previous = btn(QStringLiteral("上一页"), "protocolPrevious");
  next = btn(QStringLiteral("下一页"), "protocolNext");
  pageHint = text({}, "protocolPageHint");
  pageHint->setProperty("muted", true);
  pageRow->addWidget(previous);
  pageRow->addWidget(pageHint, 1);
  pageRow->addWidget(next);
  detailLayout->addLayout(pageRow);
  resultSplit->addWidget(details);
  resultSplit->setStretchFactor(0, 0);
  resultSplit->setStretchFactor(1, 1);
  resultSplit->setSizes({360, 600});
  responseLayout->addWidget(resultSplit, 1);
  empty = text(
      http
          ? QStringLiteral(
                "尚未发送请求。选择方法、填写URL后点击发送；这里展示真实响应。")
          : QStringLiteral(
                "尚未建立连接。明确连接后收发完整消息；切换页面不会断开。"),
      "protocolEmptyState");
  responseLayout->addWidget(empty);
  vertical->addWidget(response);
  vertical->setStretchFactor(0, 0);
  vertical->setStretchFactor(1, 1);
  vertical->setSizes(http ? QList<int>{200, 350} : QList<int>{300, 300});
  if (http) {
    connect(documentation, &HttpDocumentationView::applyExamples, q,
            [this](bool replace) { applyDocumentExamples(replace); });
    connect(url, &QLineEdit::textChanged, q, [this] {
      documentation->setRequestAddress(method->currentText(), url->text());
    });
    connect(method, &QComboBox::currentTextChanged, q, [this] {
      documentation->setRequestAddress(method->currentText(), url->text());
    });
  }
  auto authVisibility = [this, authLayout] {
    const int kind = auth->currentIndex();
    authLayout->setRowVisible(token, kind == 1);
    authLayout->setRowVisible(username, kind == 2);
    authLayout->setRowVisible(password, kind == 2);
    updateAuthPresentation();
  };
  authVisibility();
  connect(auth, &QComboBox::currentIndexChanged, q, [this, authVisibility] {
    authVisibility();
    mark();
  });
  auto bodyVisibility = [this] {
    body->setVisible(bodyKind->currentIndex() == 1 ||
                     bodyKind->currentIndex() == 2);
    formBody->setVisible(bodyKind->currentIndex() == 3);
  };
  bodyVisibility();
  connect(bodyKind, &QComboBox::currentIndexChanged, q, [this, bodyVisibility] {
    bodyVisibility();
    mark();
  });
  for (auto *input :
       {url, name, token, username, password, subprotocol, caFile, closeReason})
    connect(input, &QLineEdit::textChanged, q, [this] { mark(); });
  for (auto *combo : {method, messageKind})
    connect(combo, &QComboBox::currentIndexChanged, q, [this] { mark(); });
  for (auto *spin : {timeout, cap, closeCode})
    connect(spin, &QSpinBox::valueChanged, q, [this] { mark(); });
  for (auto *table : {query, headers, formBody})
    table->changed = [this] { mark(); };
  connect(body, &QPlainTextEdit::textChanged, q, [this] { bounded(body); });
  connect(message, &QPlainTextEdit::textChanged, q,
          [this] { bounded(message); });
  connect(primary, &QPushButton::clicked, q, [this] { primaryAction(); });
  connect(messageSend, &QPushButton::clicked, q, [this] { sendMessage(); });
  connect(paused, &QCheckBox::toggled, q, [this](bool p) {
    if (!p)
      refresh();
  });
  connect(clear, &QPushButton::clicked, q, [this] {
    selected = 0;
    page = 0;
    secrets.clear();
    allMasked = false;
    lastEpoch = 0;
    session->clearHistory();
    operationContext.clear();
    captureSecrets();
    refresh();
  });
  connect(&refreshTimer, &QTimer::timeout, q, [this] {
    if (!paused->isChecked())
      refresh();
  });
  refreshTimer.setSingleShot(true);
  refreshTimer.setInterval(50);
  connect(session, &ProtocolDebugSession::changed, q, [this] {
    if (http && session->phase() == ProtocolDebugSession::Phase::Requesting) {
      const auto snapshot = session->requestSnapshot();
      const auto context = snapshot.value("httpProjectContext").toObject();
      const auto requestId = snapshot.value("httpSequenceRequestId").toString();
      const auto operation = session->requestOperation();
      // The immutable sent snapshot supplies the runner's actual step identity.
      // Resolve labels only against that saved ID in its validated send
      // context, never against the editor, and retain them unchanged for this
      // operation.
      if (!snapshot.value("httpSequenceId").toString().isEmpty() &&
          !requestId.isEmpty() && !operation.isEmpty() &&
          context.value("projectId").toString() == projects->projectId() &&
          context.value("environmentId").toString() ==
              projects->environmentId() &&
          context.value("revision").toDouble() ==
              double(projects->revision()) &&
          !operationContext.contains(operation)) {
        QJsonObject record{
            {"requestId", requestId},
            {"projectId", context.value("projectId")},
            {"environmentId", context.value("environmentId")},
            {"environment", projects->environment().value("name")}};
        for (const auto &value : projects->requests()) {
          const auto request = value.toObject();
          if (request.value("id").toString() == requestId &&
              request.value("projectId") == context.value("projectId")) {
            record["name"] = request.value("name");
            break;
          }
        }
        operationContext.insert(operation, record);
      }
    }
    pruneOperationContext();
    processExtraction();
    captureSecrets();
    if (session->phase() != shownPhase || session->writing() != shownWrite)
      controls();
    if (!refreshTimer.isActive())
      refreshTimer.start();
  });
  connect(log->selectionModel(), &QItemSelectionModel::currentRowChanged, q,
          [this](const QModelIndex &index) {
            if (index.isValid() && index.row() < timeline->rows.size()) {
              selected = timeline->rows[index.row()].id;
              page = 0;
              showEntry();
            }
          });
  connect(previous, &QPushButton::clicked, q, [this] {
    if (page > 0)
      --page;
    showEntry();
  });
  connect(next, &QPushButton::clicked, q, [this] {
    ++page;
    showEntry();
  });
  connect(copy, &QPushButton::clicked, q, [this] {
    auto *current = previewEditor(responseTabs->currentWidget());
    if (current)
      QApplication::clipboard()->setText(current->toPlainText());
  });
  connect(exportPreview, &QPushButton::clicked, q, [this] {
    const auto path =
        QFileDialog::getSaveFileName(q, QStringLiteral("导出当前预览"),
                                     "protocol-preview.json", "JSON (*.json)");
    if (path.isEmpty())
      return;
    auto *current = previewEditor(responseTabs->currentWidget());
    QSaveFile file(path);
    const QJsonObject value{
        {"schemaVersion", 1},
        {"scope", showSensitive->isChecked()
                      ? "visible-preview-with-sensitive-values"
                      : "masked-visible-preview"},
        {"sensitiveValuesVisible", showSensitive->isChecked()},
        {"status", status->text()},
        {"page", page + 1},
        {"view", responseTabs->tabText(responseTabs->currentIndex())},
        {"text", current ? current->toPlainText() : QString()}};
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(QJsonDocument(value).toJson()) < 0 || !file.commit())
      warn(QStringLiteral("预览导出失败：") + file.errorString());
  });
  connect(search, &QLineEdit::textChanged, q, [this] {
    if (http) {
      httpLibrary->setSearch(search->text());
      libraryEmpty->setVisible(!libraryCollapsed &&
                               httpLibrary->requestCount() == 0);
      libraryEmpty->setText(
          QStringLiteral("没有匹配接口，试试其他名称、方法、分类或路径。"));
    } else
      refreshLibrary();
  });
  if (http) {
    connect(httpLibrary, &HttpRequestLibrary::requestActivated, q,
            [this](const QString &id) {
              if (id == draftId)
                return;
              if (session->active()) {
                warn(QStringLiteral(
                    "当前活动已保留；请先取消请求或断开连接后载入配置。"));
                httpLibrary->setCurrentRequestId(draftId);
                return;
              }
              if (!agreeToReplace()) {
                httpLibrary->setCurrentRequestId(draftId);
                return;
              }
              for (const auto &value : saved)
                if (value.toObject().value("id").toString() == id) {
                  QString error;
                  if (!applyDraft(value.toObject(), &error)) {
                    httpLibrary->setCurrentRequestId(draftId);
                    warn(error);
                  }
                  return;
                }
              httpLibrary->setCurrentRequestId(draftId);
              warn(QStringLiteral("请求已不存在；当前编辑请求已保留。"));
            });
  } else {
    connect(library, &QListWidget::itemDoubleClicked, q,
            [this](QListWidgetItem *item) {
              if (session->active()) {
                warn(QStringLiteral(
                    "当前活动已保留；请先取消请求或断开连接后载入配置。"));
                return;
              }
              if (!agreeToReplace())
                return;
              for (const auto &value : saved)
                if (value.toObject().value("id").toString() ==
                    item->data(Qt::UserRole).toString()) {
                  QString error;
                  if (!applyDraft(value.toObject(), &error))
                    warn(error);
                  break;
                }
            });
  }
  connect(save, &QPushButton::clicked, q, [this] {
    QString error;
    if (!saveDraft(&error))
      warn(error);
  });
  connect(fresh, &QPushButton::clicked, q, [this] {
    if (session->active()) {
      warn(QStringLiteral(
          "活动会话已保留；请先取消请求或断开连接，再创建请求或连接。"));
      return;
    }
    if (dirty && QMessageBox::question(
                     q, QStringLiteral("新建草稿"),
                     QStringLiteral("放弃当前未保存编辑？新草稿不会自动保存。"),
                     QMessageBox::Yes | QMessageBox::No,
                     QMessageBox::No) != QMessageBox::Yes)
      return;
    QString error;
    applyDraft({{"schemaVersion", 1},
                {"kind", http ? "http" : "webSocket"},
                {"name", ""},
                {"params", QJsonObject{{"url", http ? "{{base_url}}/" : ""},
                                       {"method", "GET"}}},
                {"editor", QJsonObject{}},
                {"folder", projectPanel && projectPanel->folderFilter() != "*"
                               ? projectPanel->folderFilter()
                               : QString()}},
               &error);
    warn({});
  });
  connect(remove, &QPushButton::clicked, q, [this] {
    if (http && session->active()) {
      warn(QStringLiteral("请先完成或取消请求，再删除接口。"));
      return;
    }
    const auto id =
        http ? draftId
             : (library->currentItem()
                    ? library->currentItem()->data(Qt::UserRole).toString()
                    : QString());
    if (id.isEmpty())
      return;
    if (QMessageBox::question(
            q, QStringLiteral("删除已保存配置"),
            QStringLiteral("删除选中的已保存请求或连接？活动连接不受影响。"),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No) != QMessageBox::Yes)
      return;
    const auto previous = saved;
    for (int i = 0; i < saved.size(); ++i)
      if (saved[i].toObject().value("id").toString() == id) {
        saved.removeAt(i);
        break;
      }
    QString error;
    if (!writeLibrary(&error)) {
      saved = previous;
      warn(error);
    } else if (http && draftId == id) {
      draftId.clear();
      dirty = true;
      updateIdentity();
    }
    refreshLibrary();
  });
  connect(exportButton, &QPushButton::clicked, q, [this] {
    QString error;
    const auto document = draft(&error);
    if (!error.isEmpty()) {
      warn(error);
      return;
    }
    const auto path = QFileDialog::getSaveFileName(
        q, QStringLiteral("导出遮蔽后的请求配置"),
        http ? "request.pbhttp.json" : "connection.pbws.json", "JSON (*.json)");
    if (path.isEmpty())
      return;
    QSaveFile file(path);
    const auto bytes = QJsonDocument(document).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
        !file.commit())
      warn(QStringLiteral("配置导出失败：") + file.errorString());
  });
  connect(import, &QPushButton::clicked, q, [this] {
    if (session->active()) {
      warn(QStringLiteral(
          "请先取消请求或断开连接，再导入配置；当前活动已保留。"));
      return;
    }
    const auto path = QFileDialog::getOpenFileName(
        q, QStringLiteral("载入请求配置"), {}, "JSON (*.json)");
    if (path.isEmpty())
      return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > DraftLimit) {
      warn(QStringLiteral("无法读取配置，或文件超过8MiB。"));
      return;
    }
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
    QString error;
    if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
      warn(QStringLiteral("配置JSON格式无效。"));
      return;
    }
    if (!agreeToReplace())
      return;
    if (!applyDraft(doc.object(), &error))
      warn(error.isEmpty() ? QStringLiteral("配置JSON格式无效。") : error);
  });
  libraryToggle->setChecked(false);
  connect(libraryToggle, &QToolButton::toggled, q, [this](bool collapsed) {
    libraryCollapsed = collapsed;
    if (http && settings)
      settings->setValue("httpWorkbench/sidebarCollapsed", collapsed);
    for (auto *widget : libraryContents)
      widget->setVisible(!collapsed);
    // The filtered directory remains intact while hidden; reopening only
    // restores presentation, including the empty state for its current count.
    libraryEmpty->setVisible(
        !collapsed &&
        (http ? httpLibrary->requestCount() == 0 : library->count() == 0));
    libraryToggle->setText(collapsed ? QStringLiteral("展开目录")
                                     : QStringLiteral("收起目录"));
    restoreSidebarWidth();
  });
  horizontal = new QSplitter(Qt::Horizontal);
  horizontal->setObjectName("protocolWorkspaceSplitter");
  horizontal->setChildrenCollapsible(false);
  horizontal->addWidget(libraryPanel);
  auto *workParent = work;
  horizontal->addWidget(workParent);
  horizontal->setStretchFactor(1, 1);
  const int sidebarWidth =
      settings ? settings->value("httpWorkbench/sidebarWidth", 280).toInt()
               : 280;
  horizontal->setSizes({std::clamp(sidebarWidth, 220, 520), 900});
  if (http)
    setWorkspaceMode(1);
  connect(horizontal, &QSplitter::splitterMoved, q, [this](int position, int) {
    if (!libraryCollapsed && settings && position >= 220 && position <= 520)
      settings->setValue("httpWorkbench/sidebarWidth", position);
  });
  if (!http) {
    libraryToggle->hide();
    libraryPanel->setFixedWidth(200);
    outer->addWidget(libraryPanel);
    outer->addWidget(work, 1);
    delete horizontal;
    horizontal = nullptr;
  } else {
    outer->addWidget(horizontal);
    if (settings &&
        settings->value("httpWorkbench/sidebarCollapsed", false).toBool())
      libraryToggle->setChecked(true);
  }
}
void ProtocolDebugPage::Impl::updateIdentity() {
  if (!http || !requestTitle)
    return;
  const auto label = name->text().trimmed();
  requestTitle->setText(label.isEmpty() ? QStringLiteral("新建 HTTP 请求")
                                        : label);
  requestTitle->setToolTip(requestTitle->text());
  if (breadcrumb && requestFolder)
    breadcrumb->setText(
        QStringLiteral("%1 / %2 / %3")
            .arg(projects->project().value("name").toString(),
                 requestFolder->currentData().toString().isEmpty()
                     ? QStringLiteral("未分类")
                     : requestFolder->currentData().toString(),
                 label.isEmpty() ? QStringLiteral("未命名请求") : label));
  if (savedState)
    savedState->setText(dirty               ? QStringLiteral("● 未保存")
                        : draftId.isEmpty() ? QStringLiteral("草稿")
                                            : QStringLiteral("已保存"));
  q->setProperty("httpCurrentRequestId", draftId);
}
void ProtocolDebugPage::Impl::setWorkspaceMode(int value) {
  if (!workspaceModes)
    return;
  workspaceModes->setCurrentIndex(value == 0 ? 0 : 1);
  docsMode->setChecked(value == 0);
  debugMode->setChecked(value != 0);
  if (!draftId.isEmpty())
    viewModeById[draftId] = workspaceModes->currentIndex();
}
void ProtocolDebugPage::Impl::editRequestIdentity() {
  if (!identityDialog || session->active())
    return;
  const auto oldName = name->text();
  const auto oldFolder = requestFolder->currentIndex();
  const auto wasDirty = dirty;
  if (identityDialog->exec() != QDialog::Accepted) {
    loading = true;
    name->setText(oldName);
    requestFolder->setCurrentIndex(oldFolder);
    loading = false;
    dirty = wasDirty;
  }
  updateIdentity();
}
QJsonArray ProtocolDebugPage::Impl::extractionRules() const {
  QJsonArray rules;
  if (!extraction)
    return rules;
  for (const auto &value : extraction->rows()) {
    const auto row = value.toObject();
    if (!row.value("enabled").toBool(true))
      continue;
    const auto path = row.value("value").toString().trimmed();
    rules.append(
        QJsonObject{{"variable", row.value("key").toString().trimmed()},
                    {"source", path.startsWith("header:") ? "header" : "json"},
                    {"path", path.startsWith("header:") ? path.mid(7) : path},
                    {"secret", true}});
  }
  return rules;
}
void ProtocolDebugPage::Impl::projectDefinitionsChanged() {
  if (!projects || !requestFolder)
    return;
  if (showSensitive &&
      (displayPreferenceProject != projects->projectId() ||
       displayPreferenceVisible != projects->showSensitiveValues())) {
    displayPreferenceProject = projects->projectId();
    displayPreferenceVisible = projects->showSensitiveValues();
    showSensitive->setChecked(displayPreferenceVisible);
  }
  pruneLiveEditors();
  saved = projects->requests();
  const bool wasLoading = loading;
  loading = true;
  auto chosen = requestFolder->currentData().toString();
  if (!chosen.isEmpty() &&
      !projects->project().value("folders").toArray().contains(chosen)) {
    for (const auto &value : saved) {
      const auto r = value.toObject();
      if (r.value("id").toString() == draftId &&
          r.value("projectId").toString() == projects->projectId()) {
        chosen = r.value("folder").toString();
        break;
      }
    }
  }
  requestFolder->clear();
  requestFolder->addItem(QStringLiteral("未分类"), "");
  for (const auto &f : projects->project().value("folders").toArray())
    requestFolder->addItem(f.toString(), f.toString());
  const int at = requestFolder->findData(chosen);
  requestFolder->setCurrentIndex(at < 0 ? 0 : at);
  loading = wasLoading;
  if (projectPanel)
    projectPanel->refresh();
  if (library || httpLibrary)
    refreshLibrary();
  const auto kind =
      projects->project().value("auth").toObject().value("kind").toString(
          "none");
  auth->setItemText(3, QStringLiteral("继承项目 · ") + httpAuthName(kind));
  updateAuthPresentation();
  updateIdentity();
}
void ProtocolDebugPage::Impl::updateAuthPresentation() {
  if (!authHint)
    return;
  QString kind = auth->currentIndex() == 1   ? "bearer"
                 : auth->currentIndex() == 2 ? "basic"
                                             : "none";
  QString source =
      QStringLiteral("此请求自行配置认证；保存与默认导出会遮蔽实际凭据。");
  if (http && projects && auth->currentIndex() == 3) {
    kind = projects->project().value("auth").toObject().value("kind").toString(
        "none");
    source = QStringLiteral(
                 "继承项目“%1”的%2。变量使用当前环境“%3”；在项目设置中修改。")
                 .arg(projects->project().value("name").toString(),
                      httpAuthName(kind),
                      projects->environment().value("name").toString());
  }
  authHint->setText(source + '\n' + httpAuthDescription(kind) + '\n' +
                    httpAuthHeaderPreview(kind));
}
void ProtocolDebugPage::Impl::processExtraction() {
  if (!projects || session->active() || (sequence && sequence->running()))
    return;
  const auto id = session->latestOperation();
  if (id.isEmpty() || id == handledResponse)
    return;
  handledResponse = id;
  if (!session->requestSnapshot().value("httpSequenceId").toString().isEmpty())
    return;
  if (session->lastError().isEmpty()) {
    const auto results =
        HttpAssertions::evaluate(session->latestResponse(), pendingAssertions);
    assertionReport = {{"operationId", id},
                       {"results", results},
                       {"passed", HttpAssertions::passed(results)},
                       {"valuesExcluded", true}};
    QStringList lines;
    lines << QStringLiteral("断言 %1 项 · %2")
                 .arg(results.size())
                 .arg(HttpAssertions::passed(results) ? QStringLiteral("通过")
                                                      : QStringLiteral("失败"));
    for (const auto &v : results) {
      const auto r = v.toObject();
      lines << QStringLiteral("#%1 · %2")
                   .arg(r.value("index").toInt())
                   .arg(r.value("message").toString());
    }
    assertionView->setPlainText(lines.join('\n'));
  } else {
    assertionReport = {{"operationId", id},
                       {"passed", false},
                       {"message", QStringLiteral("网络失败，未评估断言")},
                       {"valuesExcluded", true}};
    assertionView->setPlainText(QStringLiteral("网络失败，未评估断言。"));
  }
  if (pendingExtraction.isEmpty() || !session->lastError().isEmpty())
    return;
  if (extractionProject != projects->projectId() ||
      extractionEnvironment != projects->environmentId() ||
      extractionRevision != projects->revision()) {
    warn(QStringLiteral("响应属于原项目/环境，未更新当前环境变量。"));
    return;
  }
  QString error;
  if (!projects->extract(session->latestResponse(), pendingExtraction,
                         extractionProject, extractionEnvironment, &error))
    warn(error);
  else {
    projectPanel->refresh();
    warn(QStringLiteral("已提取%1个运行变量；可供本环境后续请求使用。")
             .arg(pendingExtraction.size()),
         false);
  }
}
void ProtocolDebugPage::Impl::exportProject() {
  QJsonArray requests;
  for (const auto &v : saved)
    if (v.toObject().value("projectId").toString(defaultProject) ==
        projects->projectId())
      requests.append(v);
  const auto file = QFileDialog::getSaveFileName(
      q, QStringLiteral("导出HTTP项目（敏感值省略）"), {},
      QStringLiteral("HTTP项目 (*.pbhttp-project.json)"));
  if (file.isEmpty())
    return;
  QSaveFile output(file);
  const auto bytes = QJsonDocument(projects->exportProject(requests))
                         .toJson(QJsonDocument::Indented);
  if (!output.open(QIODevice::WriteOnly) ||
      output.write(bytes) != bytes.size() || !output.commit())
    warn(QStringLiteral("项目导出失败。"));
  else
    warn(QStringLiteral("已导出保存的请求和环境定义；敏感运行值未导出。"),
         false);
}
void ProtocolDebugPage::Impl::categorizeBackendApi() {
  if (!projects || session->active() || backendSession->active() ||
      authenticationSession->active()) {
    warn(QStringLiteral("请先完成或取消活动，再整理接口分类。"));
    return;
  }
  int count = 0;
  for (const auto &value : projects->requests()) {
    const auto request = value.toObject();
    const auto metadata = request.value("documentation").toObject();
    const auto tags = metadata.value("tags").toArray();
    if (request.value("projectId").toString() == projects->projectId() &&
        request.value("folder").toString().isEmpty() &&
        !metadata.value("method").toString().isEmpty() &&
        metadata.value("path").toString().startsWith('/') && !tags.isEmpty() &&
        !tags.first().toString().trimmed().isEmpty())
      ++count;
  }
  if (!count) {
    warn(QStringLiteral(
             "没有需要整理的接口；已有分类保留，无标签接口留在未分类。"),
         false);
    return;
  }
  const auto pid = projects->projectId(), eid = projects->environmentId();
  const auto revision = projects->revision();
  QMessageBox confirm(QMessageBox::Question,
                      QStringLiteral("按后端标签整理分类"),
                      QStringLiteral("将 %1 个未分类接口按第一个后端 tag "
                                     "分组。已有分类和自定义分类保留；请求内容"
                                     "、认证与登录Token保留，不发送请求。")
                          .arg(count),
                      QMessageBox::Ok | QMessageBox::Cancel, q);
  confirm.setObjectName("httpBackendApiCategorizeConfirmation");
  confirm.setDefaultButton(QMessageBox::Cancel);
  if (confirm.exec() != QMessageBox::Ok)
    return;
  QString error;
  if (session->active() || backendSession->active() ||
      authenticationSession->active() ||
      !projects->categorizeBackendApi(pid, eid, revision, &error)) {
    warn(error.isEmpty() ? QStringLiteral("活动已变化，未整理分类。") : error);
    return;
  }
  projectDefinitionsChanged();
  if (requestFolder->currentData().toString().isEmpty())
    for (const auto &value : saved) {
      const auto request = value.toObject();
      if (request.value("id").toString() == draftId &&
          request.value("projectId").toString() == pid) {
        QSignalBlocker block(requestFolder);
        requestFolder->setCurrentIndex(std::max(
            0, requestFolder->findData(request.value("folder").toString())));
        break;
      }
    }
  updateIdentity();
  warn(QStringLiteral("已按后端标签整理 %1 个接口；已有分类保留，未发送。")
           .arg(count),
       false);
}
void ProtocolDebugPage::Impl::openBackendApi(bool mergeCurrent) {
  if (!projects || !backendSession)
    return;
  QString initialSource;
  if (mergeCurrent) {
    QStringList available;
    for (const auto &v : projects->requests()) {
      const auto r = v.toObject();
      const auto source =
          r.value("documentation").toObject().value("source").toString();
      if (r.value("projectId").toString() == projects->projectId() &&
          !source.isEmpty() && !available.contains(source))
        available << source;
    }
    if (available.isEmpty()) {
      warn(
          QStringLiteral("当前项目没有已记录来源的接口，请先获取并导入定义。"));
      return;
    }
    if (available.size() == 1)
      initialSource = available.first();
    else {
      bool ok = false;
      initialSource = QInputDialog::getItem(
          q, QStringLiteral("选择要更新的接口来源"), QStringLiteral("来源"),
          available,
          std::max<int>(
              0,
              available.indexOf(
                  documentation->documentation().value("source").toString())),
          false, &ok);
      if (!ok)
        return;
    }
  }
  BackendApiImportDialog dialog(
      backendSession,
      [this] {
        return QJsonObject{{"projectId", projects->projectId()},
                           {"environmentId", projects->environmentId()},
                           {"revision", double(projects->revision())}};
      },
      [this] { return 512 - projects->requests().size(); },
      [this](const QJsonObject &document, QString *error) {
        return q->importBackendApiProject(document, error);
      },
      dark, q, projects.get(), initialSource, mergeCurrent);
  dialog.exec();
}
void ProtocolDebugPage::Impl::applyDocumentExamples(bool replace) {
  if (!documentation || session->active() || backendSession->active())
    return;
  const auto doc = documentation->documentation();
  auto usableExample = [](const QJsonValue &value) {
    if (value.isBool() || value.isDouble())
      return true;
    if (!value.isString())
      return false;
    const auto text = value.toString();
    return !text.trimmed().isEmpty() &&
           !text.contains(QStringLiteral("已遮蔽")) &&
           !text.contains(QStringLiteral("[结构过深]"));
  };
  auto paths = pathParameters->rows();
  for (int i = 0; i < paths.size(); ++i) {
    auto r = paths[i].toObject();
    if ((replace || r.value("value").toString().isEmpty()) &&
        !sensitive(r.value("key").toString())) {
      QJsonValue example(QJsonValue::Undefined);
      for (const auto &value : doc.value("parameters").toArray()) {
        const auto parameter = value.toObject();
        if (parameter.value("in") != "path" ||
            parameter.value("name") != r.value("key"))
          continue;
        const auto schema = parameter.value("schema").toObject();
        example = parameter.value("example");
        if (example.isUndefined())
          example = schema.value("example");
        if (example.isUndefined())
          example = schema.value("default");
        if (example.isUndefined() && !schema.value("enum").toArray().isEmpty())
          example = schema.value("enum").toArray().first();
        break;
      }
      if (usableExample(example))
        r["value"] = jsonText(example);
    }
    paths[i] = r;
  }
  pathParameters->setRows(paths);
  for (auto *table : {query, headers, formBody}) {
    auto rows = table->rows();
    for (int i = 0; i < rows.size(); ++i) {
      auto r = rows[i].toObject();
      // A document example must never become a local upload selection, in any
      // example branch. Preserve even an already selected file path verbatim.
      if (table == formBody && r.value("kind") == "file")
        continue;
      if ((replace || r.value("value").toString().isEmpty()) &&
          !sensitive(r.value("key").toString()) &&
          usableExample(r.value("example")))
        r["value"] = jsonText(r.value("example"));
      // Saved KeyValues rows carry only key/value. Look up examples in the
      // definition.
      for (const auto &v : doc.value("parameters").toArray()) {
        const auto p = v.toObject();
        const auto location = table == query     ? "query"
                              : table == headers ? "header"
                                                 : "formData";
        if (p.value("in").toString() != location ||
            p.value("name") != r.value("key") ||
            sensitive(r.value("key").toString()) ||
            (!replace && !r.value("value").toString().isEmpty()))
          continue;
        const auto schema = p.value("schema").toObject();
        if (table == formBody &&
            (p.value("type") == "file" || p.value("kind") == "file" ||
             schema.value("format") == "binary"))
          continue;
        auto value = p.value("example");
        if (value.isUndefined())
          value = schema.value("example");
        if (value.isUndefined())
          value = schema.value("default");
        if (usableExample(value))
          r["value"] = jsonText(value);
      }
      if (table == formBody) {
        for (const auto &v : doc.value("formExamples").toArray()) {
          const auto p = v.toObject();
          if (p.value("key") == r.value("key") && p.value("kind") != "file" &&
              !sensitive(r.value("key").toString()) &&
              p.value("example").isString() &&
              usableExample(p.value("example")) &&
              (replace || r.value("value").toString().isEmpty()))
            r["value"] = p.value("example").toString();
        }
      }
      rows[i] = r;
    }
    table->setRows(rows);
  }
  if ((replace || body->toPlainText().isEmpty()) &&
      doc.value("bodyExample").isString() &&
      usableExample(doc.value("bodyExample")))
    body->setPlainText(doc.value("bodyExample").toString());
  mark();
  warn(QStringLiteral(
           "已应用文档示例；请核对参数后发送。认证、断言与提取规则保留。"),
       false);
}
void ProtocolDebugPage::Impl::importProject() {
  const auto file = QFileDialog::getOpenFileName(
      q, QStringLiteral("导入HTTP项目"), {},
      QStringLiteral("HTTP项目 (*.pbhttp-project.json)"));
  if (file.isEmpty())
    return;
  QFile input(file);
  if (!input.open(QIODevice::ReadOnly) || input.size() > DraftLimit) {
    warn(QStringLiteral("项目文件无法读取或超过8MiB。"));
    return;
  }
  QJsonParseError parse;
  const auto doc = QJsonDocument::fromJson(input.readAll(), &parse);
  if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
    warn(QStringLiteral("项目JSON无效。"));
    return;
  }
  QString error;
  if (!importProjectDocument(doc.object(), &error))
    warn(error);
}
bool ProtocolDebugPage::Impl::importProjectDocument(const QJsonObject &document,
                                                    QString *error) {
  auto fail = [&](const QString &why) {
    if (error)
      *error = why;
    return false;
  };
  if (!projects || session->active())
    return fail(QStringLiteral("HTTP项目导入要求空闲HTTP页；当前活动已保留。"));
  if (!document.value("requests").isArray() ||
      document.value("prototypeOnly").toBool() ||
      QJsonDocument(document).toJson(QJsonDocument::Compact).size() >
          DraftLimit)
    return fail(QStringLiteral("项目请求格式、原型标记或大小无效。"));
  QElapsedTimer importClock;
  importClock.start();
  const bool traceImport =
      qEnvironmentVariableIsSet("PORTBRIDGE_API_IMPORT_TIMINGS");
  auto trace = [&](const char *stage) {
    if (traceImport)
      qInfo() << "backend API import stage" << stage << "elapsed ms"
              << importClock.elapsed();
  };
  const auto incoming = document.value("requests").toArray();
  if (saved.size() + incoming.size() > 512)
    return fail(QStringLiteral("请求库最多512个请求。"));
  QJsonArray safeRequests;
  ProtocolDebugPage checker(ProtocolDebugSession::Mode::Http, nullptr);
  // Validation does not need edit/visibility/preview notifications. Keep all
  // values and validators active while suppressing hidden presentation work.
  checker.blockSignals(true);
  for (auto *child : checker.findChildren<QObject *>())
    child->blockSignals(true);
  trace("checker-created");
  QHash<QByteArray, QJsonObject> executionCache;
  static const QRegularExpression plainAddress(
      "\\A\\{\\{base_url\\}\\}/[A-Za-z0-9/._~-]*\\z");
  QString why;
  for (const auto &value : incoming) {
    if (!value.isObject())
      return fail(QStringLiteral("项目请求格式无效。"));
    auto execution = value.toObject();
    const auto metadata = execution.value("documentation");
    const auto metadataError = openapi::validateDocumentation(metadata);
    if (!metadataError.isEmpty())
      return fail(metadataError);
    // The checker validates editor/execution contracts. Metadata has its own
    // bounded validator; creating documentation widgets for every imported
    // operation is unnecessary and blocks large imports.
    execution.remove("documentation");
    // Plain, unauthenticated requests can differ only in name/id/address. All
    // remaining input participates in the key and is validated by the checker
    // on the first occurrence. Limit address variants to one fixed variable
    // and literal ASCII path characters, with no query, credentials, or other
    // expansion. Complex requests always use the complete checker.
    auto params = execution.value("params").toObject();
    auto edit = execution.value("editor").toObject();
    const auto address = edit.value("baseUrl").toString();
    bool cacheable = address.size() <= 4096 && params.value("url") == address &&
                     plainAddress.match(address).hasMatch() &&
                     edit.value("authKind").toInt(-1) == 0 &&
                     edit.value("bodyKind").toInt(-1) == 0 &&
                     edit.value("body").toString().isEmpty() &&
                     edit.value("token").toString().isEmpty() &&
                     edit.value("username").toString().isEmpty() &&
                     edit.value("password").toString().isEmpty();
    for (const auto *key : {"query", "headers", "formBody", "pathParameters"})
      cacheable &= edit.value(key).toArray().isEmpty();
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
      cacheable &= QStringList{"url", "method", "timeoutMs", "maxResponseBytes",
                               "caFile"}
                       .contains(it.key());
    QByteArray cacheKey;
    if (cacheable) {
      auto signature = execution;
      signature.remove("id");
      signature.remove("name");
      params["url"] = "{{base_url}}/";
      edit["baseUrl"] = "{{base_url}}/";
      signature["params"] = params;
      signature["editor"] = edit;
      cacheKey = QJsonDocument(signature).toJson(QJsonDocument::Compact);
    }
    QJsonObject safe;
    if (cacheable && executionCache.contains(cacheKey)) {
      safe = executionCache.value(cacheKey);
      safe["id"] = execution.value("id").toString().left(128);
      const auto title = execution.value("name").toString().left(128).trimmed();
      safe["name"] = redactText(
          title.isEmpty() ? QStringLiteral("未命名HTTP请求") : title);
      auto savedParams = safe.value("params").toObject();
      savedParams["url"] = safeUrl(address, {});
      safe["params"] = savedParams;
      auto savedEditor = safe.value("editor").toObject();
      savedEditor["baseUrl"] = safeUrl(address, {});
      safe["editor"] = savedEditor;
    } else {
      if (!checker.loadDraft(execution, &why))
        return fail(why.isEmpty() ? QStringLiteral("项目请求格式无效。") : why);
      safe = checker.exportDraft(&why);
      if (!why.isEmpty())
        return fail(why);
      if (cacheable)
        executionCache.insert(cacheKey, safe);
    }
    // The hidden checker has its own empty project and cannot resolve imported
    // categories. Retain the validated folder instead of its default choice.
    safe["folder"] = execution.value("folder").toString();
    if (!metadata.isUndefined())
      safe["documentation"] = openapi::safeMetadata(metadata);
    safeRequests.append(safe);
  }
  trace("requests-validated");
  auto candidate = document;
  candidate["requests"] = safeRequests;
  auto project = candidate.value("project").toObject();
  auto folders = project.value("folders").toArray();
  for (const auto &value : safeRequests) {
    const auto folder = value.toObject().value("folder").toString();
    if (!folder.isEmpty() && !folders.contains(folder))
      folders.append(folder);
  }
  project["folders"] = folders;
  candidate["project"] = project;
  QJsonArray requests;
  if (!projects->importProject(candidate, &requests, &why))
    return fail(why);
  trace("store-imported");
  saved = projects->requests();
  browsingProject = projects->projectId();
  applyDraft({{"schemaVersion", 1},
              {"kind", "http"},
              {"name", ""},
              {"params", QJsonObject{{"url", ""}, {"method", "GET"}}},
              {"editor", QJsonObject{}}},
             &why);
  trace("draft-loaded");
  projectPanel->refresh();
  projectDefinitionsChanged();
  trace("lists-refreshed");
  warn(QStringLiteral("项目已导入；未发送任何请求。"), false);
  if (error)
    error->clear();
  return true;
}
QJsonObject ProtocolDebugPage::Impl::parameters(QString *error,
                                                bool templateMode) const {
  QString localError;
  if (!error)
    error = &localError;
  if (error)
    error->clear();
  auto fail = [&](const QString &why) {
    if (error)
      *error = why;
    return QJsonObject{};
  };
  if (http && !templateMode) {
    const auto assertionError = HttpAssertions::validate(assertions->rules());
    if (!assertionError.isEmpty())
      return fail(assertionError);
    if (extraction->rows().size() > 32)
      return fail(QStringLiteral("最多32行响应提取设置。"));
    const auto rulesError = HttpProjectStore::validateRules(extractionRules());
    if (!rulesError.isEmpty())
      return fail(rulesError);
    QJsonObject raw{
        {"schemaVersion", 1},
        {"kind", "http"},
        {"params", QJsonObject{{"method", method->currentText()},
                               {"timeoutMs", timeout->value()},
                               {"maxResponseBytes", cap->value() * 1024},
                               {"caFile", caFile->text()}}},
        {"editor", QJsonObject{{"baseUrl", url->text()},
                               {"query", query->rows()},
                               {"headers", headers->rows()},
                               {"authKind", auth->currentIndex()},
                               {"token", token->text()},
                               {"username", username->text()},
                               {"password", password->text()},
                               {"bodyKind", bodyKind->currentIndex()},
                               {"body", body->toPlainText()},
                               {"formBody", formBody->rows()},
                               {"pathParameters", pathParameters->rows()}}},
        {"documentation", documentation->documentation()}};
    return resolveHttpRequest(raw, *projects, error);
  }
  auto resolve = [&](const QString &source, bool json = false) {
    if (error && !error->isEmpty())
      return QString();
    return projects && !templateMode ? projects->expand(source, error, json)
                                     : source;
  };
  const auto resolvedUrl =
      projects && !templateMode
          ? projects->expandUrl(url->text().trimmed(), error)
          : resolve(url->text().trimmed());
  if (error && !error->isEmpty())
    return {};
  QUrl target(resolvedUrl, QUrl::StrictMode);
  QByteArray encodedQuery = target.query(QUrl::FullyEncoded).toUtf8();
  QJsonObject hs;
  for (const auto &row : query->rows()) {
    const auto r = row.toObject();
    if (!r.value("enabled").toBool() || r.value("key").toString().isEmpty())
      continue;
    if (!encodedQuery.isEmpty())
      encodedQuery += '&';
    encodedQuery +=
        QUrl::toPercentEncoding(resolve(r.value("key").toString())) + '=' +
        QUrl::toPercentEncoding(resolve(r.value("value").toString()));
    if (error && !error->isEmpty())
      return {};
  }
  if (!encodedQuery.isEmpty() || target.hasQuery())
    target.setQuery(QString::fromLatin1(encodedQuery), QUrl::StrictMode);
  const QUrlQuery qs(target);
  for (const auto &row : headers->rows()) {
    const auto r = row.toObject();
    if (!r.value("enabled").toBool() || r.value("key").toString().isEmpty())
      continue;
    const auto k = resolve(r.value("key").toString()).trimmed();
    for (auto it = hs.constBegin(); it != hs.constEnd(); ++it)
      if (it.key().compare(k, Qt::CaseInsensitive) == 0)
        return fail(QStringLiteral("重复请求头：") + k);
    hs[k] = resolve(r.value("value").toString());
    if (error && !error->isEmpty())
      return {};
  }
  auto contains = [&](const QString &key) {
    for (auto it = hs.constBegin(); it != hs.constEnd(); ++it)
      if (it.key().compare(key, Qt::CaseInsensitive) == 0)
        return true;
    return false;
  };
  int authKind = auth->currentIndex();
  QString authToken = token->text(), authUsername = username->text(),
          authPassword = password->text();
  if (projects && authKind == 3) {
    const auto inherited = projects->project().value("auth").toObject();
    const auto kind = inherited.value("kind").toString("none");
    authKind = kind == "bearer" ? 1 : kind == "basic" ? 2 : 0;
    authToken = inherited.value("token").toString();
    authUsername = inherited.value("username").toString();
    authPassword = inherited.value("password").toString();
  }
  if (authKind != 0) {
    if (contains("Authorization"))
      return fail(
          QStringLiteral("认证页签与Authorization请求头重复，请保留一种。"));
    if (authKind == 1) {
      authToken = resolve(authToken);
      if (error && !error->isEmpty())
        return {};
      if (authToken.isEmpty())
        return fail(QStringLiteral("请填写Bearer Token或配置项目Token变量。"));
      hs["Authorization"] = "Bearer " + authToken;
    } else {
      authUsername = resolve(authUsername);
      authPassword = resolve(authPassword);
      if (error && !error->isEmpty())
        return {};
      if (authUsername.contains(':'))
        return fail(QStringLiteral("Basic用户名不能含冒号。"));
      hs["Authorization"] =
          "Basic " +
          QString::fromLatin1(
              (authUsername + ':' + authPassword).toUtf8().toBase64());
    }
  }
  QJsonObject p{
      {"url", templateMode && url->text().contains("{{")
                  ? url->text().trimmed()
                  : target.toString(QUrl::FullyEncoded)},
      {"headers", hs},
      {"timeoutMs", timeout->value()},
      {"connectTimeoutMs", std::min(5000, timeout->value())},
      {http ? "maxResponseBytes" : "maxMessageBytes", cap->value() * 1024},
      {"caFile", caFile->text()}};
  if (http) {
    p["method"] = method->currentText();
    const int kind = bodyKind->currentIndex();
    if (kind == 1)
      p["body"] = resolve(body->toPlainText());
    else if (kind == 2) {
      QJsonParseError parse;
      const auto resolvedBody = resolve(body->toPlainText(), true);
      if (error && !error->isEmpty())
        return {};
      const auto doc = QJsonDocument::fromJson(resolvedBody.toUtf8(), &parse);
      if (!(templateMode && resolvedBody.contains("{{")) &&
          (parse.error != QJsonParseError::NoError ||
           (!doc.isObject() && !doc.isArray())))
        return fail(QStringLiteral("JSON Body须为有效对象或数组：") +
                    parse.errorString());
      p["body"] = resolvedBody;
      if (!contains("Content-Type"))
        hs["Content-Type"] = "application/json; charset=utf-8";
    } else if (kind == 3) {
      QByteArray encoded;
      auto escape = [](const QString &v) {
        auto b = QUrl::toPercentEncoding(v);
        b.replace("%20", "+");
        return b;
      };
      for (const auto &row : formBody->rows()) {
        const auto r = row.toObject();
        if (!r.value("enabled").toBool() || r.value("key").toString().isEmpty())
          continue;
        if (!encoded.isEmpty())
          encoded += '&';
        encoded += escape(resolve(r.value("key").toString())) + '=' +
                   escape(resolve(r.value("value").toString()));
        if (error && !error->isEmpty())
          return {};
      }
      p["body"] = QString::fromLatin1(encoded);
      if (!contains("Content-Type"))
        hs["Content-Type"] = "application/x-www-form-urlencoded; charset=utf-8";
    }
    p["headers"] = hs;
  } else
    p["subprotocol"] = subprotocol->text().trimmed();
  // Keep only bounded credential samples in the immutable snapshot; these are
  // not wire fields and allow echoed Basic/Bearer values to be masked reliably.
  QJsonObject samples;
  if (authKind == 1)
    samples["token"] = authToken;
  if (authKind == 2) {
    samples["password"] = authPassword;
    samples["credential"] = hs.value("Authorization").toString().mid(6);
  }
  for (const auto &item : qs.queryItems(QUrl::FullyDecoded))
    if (sensitive(item.first))
      samples[item.first] = item.second;
  if (http && bodyKind->currentIndex() == 3)
    for (const auto &row : formBody->rows()) {
      const auto item = row.toObject();
      if (item.value("enabled").toBool() &&
          sensitive(item.value("key").toString()))
        samples[item.value("key").toString()] = item.value("value");
    }
  if (projects && !templateMode) {
    const auto runtime = projects->runtimeVariables();
    for (auto it = runtime.begin(); it != runtime.end(); ++it)
      if (it.value().toObject().value("secret").toBool())
        samples[it.key()] = it.value().toObject().value("value");
    p["httpProjectContext"] =
        QJsonObject{{"projectId", projects->projectId()},
                    {"environmentId", projects->environmentId()},
                    {"revision", double(projects->revision())}};
  }
  if (error && !error->isEmpty())
    return {};
  if (assertions) {
    const auto assertionError = HttpAssertions::validate(assertions->rules());
    if (!assertionError.isEmpty())
      return fail(assertionError);
  }
  if (extraction && extraction->rows().size() > 32)
    return fail(QStringLiteral("最多32行响应提取设置，请先删除多余行。"));
  const auto ruleError =
      projects ? HttpProjectStore::validateRules(extractionRules()) : QString();
  if (!ruleError.isEmpty())
    return fail(ruleError);
  p["credentialSamples"] = samples;
  const bool unresolved =
      templateMode &&
      QString::fromUtf8(QJsonDocument(p).toJson(QJsonDocument::Compact))
          .contains("{{");
  const auto why =
      unresolved ? QString() : ProtocolDebugSession::validate(p, mode);
  if (!why.isEmpty())
    return fail(why);
  const QRegularExpression masked(
      QStringLiteral("\\[[^\\]\\r\\n]{0,96}已遮蔽\\]"));
  if (!templateMode &&
      (QString::fromUtf8(QJsonDocument(p).toJson(QJsonDocument::Compact))
           .contains(masked) ||
       QUrl::fromPercentEncoding(p.value("url").toString().toUtf8())
           .contains(masked)))
    return fail(QStringLiteral("配置中的凭据已被遮蔽，请补填有效值后再发送。"));
  return p;
}
void ProtocolDebugPage::Impl::captureSecrets() {
  if (projects) {
    const auto values = projects->runtimeVariables();
    for (auto it = values.begin(); it != values.end(); ++it)
      if (it.value().toObject().value("secret").toBool())
        appendSecret(jsonText(it.value().toObject().value("value")), secrets);
  }
  if (lastEpoch == session->epoch())
    return;
  lastEpoch = session->epoch();
  if (secrets.size() > 900) {
    session->clearHistory();
    secrets.clear();
    selected = 0;
  }
  collectSecrets(session->requestSnapshot(), secrets);
  const auto rawBody = session->requestSnapshot().value("body").toString();
  if (rawBody.size() <= InputLimit) {
    const auto doc = QJsonDocument::fromJson(rawBody.toUtf8());
    if (doc.isObject())
      collectSecrets(doc.object(), secrets);
    else if (doc.isArray())
      collectSecrets(doc.array(), secrets);
  }
  allMasked = secrets.size() >= 1024;
  for (const auto &sample : secrets)
    allMasked |= sample.partial;
}
void ProtocolDebugPage::Impl::primaryAction() {
  if (http && workspaceModes && workspaceModes->currentIndex() != 1 &&
      !session->active())
    return;
  if (sequence && sequence->running()) {
    sequence->stop();
    controls();
    return;
  }
  if (session->active()) {
    if (session->connected())
      session->close(closeCode->value(), closeReason->text());
    else
      session->cancel();
    controls();
    return;
  }
  if (projects && url->text().contains("{{base_url}}")) {
    const auto base = projects->effectiveVariables().value("base_url");
    if (!base.isString() || base.toString().trimmed().isEmpty()) {
      warn(QStringLiteral("当前环境的服务地址未配置或不是文本。请点击“配置环境”"
                          "，或填写完整请求URL。"));
      return;
    }
  }
  QString error;
  const auto p = parameters(&error);
  if (!error.isEmpty()) {
    warn(error);
    if (pathParameters && error.contains(QStringLiteral("路径参数"))) {
      requestTabs->setCurrentIndex(0);
      pathParameters->focusMissing();
    }
    return;
  }
  warn({});
  if (projects) {
    pendingAssertions =
        HttpAssertions::resolve(assertions->rules(), *projects, &error);
    if (!error.isEmpty()) {
      warn(error);
      return;
    }
    assertionReport = {};
    assertionView->setPlainText(QStringLiteral("等待本次响应…"));
    extractionProject = projects->projectId();
    extractionEnvironment = projects->environmentId();
    pendingExtraction = extractionRules();
    extractionRevision = projects->revision();
  }
  if (!session->start(p, &error))
    warn(error);
  else if (http) {
    operationContext[session->requestOperation()] =
        QJsonObject{{"requestId", historyIdentity},
                    {"name", name->text()},
                    {"environment", projects->environment().value("name")},
                    {"environmentId", projects->environmentId()},
                    {"projectId", projects->projectId()}};
  }
  controls();
}
void ProtocolDebugPage::Impl::sendMessage() {
  if (message->toPlainText().contains(QRegularExpression(
          QStringLiteral("\\[[^\\]\\r\\n]{0,96}已遮蔽\\]")))) {
    warn(QStringLiteral("消息中的凭据已被遮蔽，请补填后再发送。"));
    return;
  }
  QByteArray bytes;
  const bool binary = messageKind->currentIndex() == 1;
  const auto source = message->toPlainText();
  if (binary) {
    QString hex = source;
    hex.remove(QRegularExpression("\\s"));
    if (hex.size() % 2 || hex.contains(QRegularExpression("[^0-9a-fA-F]"))) {
      warn(QStringLiteral("HEX须为完整的十六进制字节，可用空白分隔；未发送。"));
      return;
    }
    bytes = QByteArray::fromHex(hex.toLatin1());
  } else
    bytes = source.toUtf8();
  QString error;
  if (!session->sendMessage(bytes, binary, &error))
    warn(error);
  else {
    if (secrets.size() > 900) {
      session->clearHistory();
      secrets.clear();
      collectSecrets(session->requestSnapshot(), secrets);
    }
    const auto doc = QJsonDocument::fromJson(bytes);
    if (doc.isObject())
      collectSecrets(doc.object(), secrets);
    else if (doc.isArray())
      collectSecrets(doc.array(), secrets);
    allMasked = secrets.size() >= 1024;
    for (const auto &sample : secrets)
      allMasked |= sample.partial;
    warn({});
  }
  controls();
}
void ProtocolDebugPage::Impl::controls() {
  shownPhase = session->phase();
  shownWrite = session->writing();
  const bool active = session->active();
  requestTabs->setEnabled(true);
  for (int i = 0; i < requestTabs->count(); ++i)
    requestTabs->widget(i)->setEnabled(!active);
  if (http && extraction)
    extraction->setEnabled(!active);
  if (projectPanel)
    projectPanel->setActive(active);
  if (requestFolder)
    requestFolder->setEnabled(!active);
  url->setEnabled(!active);
  method->setEnabled(!active);
  name->setEnabled(!active);
  save->setEnabled(!active);
  if (sequenceButton)
    sequenceButton->setEnabled(!active);
  primary->setText(sequence && sequence->running() ? QStringLiteral("停止联调")
                   : http ? (active ? QStringLiteral("取消请求")
                                    : QStringLiteral("发送请求"))
                          : (session->connected() ? QStringLiteral("断开")
                             : active ? QStringLiteral("取消连接")
                                      : QStringLiteral("连接")));
  messageSend->setEnabled(session->connected() && !session->writing());
  message->setEnabled(
      true); // Preparing a message is silent, including while disconnected.
  const auto phase = session->phase();
  QString value = phase == ProtocolDebugSession::Phase::Requesting
                      ? QStringLiteral("等待HTTP响应…")
                  : phase == ProtocolDebugSession::Phase::Connecting
                      ? QStringLiteral("WebSocket握手中…")
                  : phase == ProtocolDebugSession::Phase::Connected
                      ? QStringLiteral("已连接 · RX %1B / 本地写出 %2B")
                            .arg(session->receivedBytes())
                            .arg(session->transmittedBytes())
                  : phase == ProtocolDebugSession::Phase::Closing
                      ? QStringLiteral("正在关闭WebSocket…")
                  : http ? QStringLiteral("未在发送请求")
                         : QStringLiteral("未连接");
  if (http && !session->latestResponse().isEmpty() && !active) {
    const auto r = session->latestResponse();
    value = QStringLiteral("HTTP %1 · %2ms · Body %3B")
                .arg(r.value("status").toInt())
                .arg(r.value("elapsedMs").toDouble())
                .arg(r.value("bodyBytes").toDouble());
  }
  if (!session->lastError().isEmpty())
    value = QStringLiteral("操作错误 · ") +
            redactText(session->lastError().left(2048), secrets);
  status->setText(value);
  const auto theme=design::soft::colors(dark);
  status->setStyleSheet(
      QString("color:%1")
          .arg((!session->lastError().isEmpty()?theme.error
               :http&&session->latestResponse().value("status").toInt()>=400?theme.warning
               :theme.accent).name()));
  if (http && !active) {
    const ProtocolDebugEntry *item = nullptr;
    for (const auto &entry : session->entries())
      if (entry.id == selected) {
        item = &entry;
        break;
      }
    showHttpRecordStatus(item);
  }
}
void ProtocolDebugPage::Impl::showHttpRecordStatus(
    const ProtocolDebugEntry *item) {
  QString value = QStringLiteral("当前请求尚无发送记录");
  QString color = design::soft::colors(dark).accent.name();
  if (item) {
    const auto response = item->operationId == session->latestOperation()
                              ? session->latestResponse()
                              : item->response;
    if (!response.isEmpty()) {
      value = QStringLiteral("选中响应 · HTTP %1 · %2ms · Body %3B")
                  .arg(response.value("status").toInt())
                  .arg(response.value("elapsedMs").toDouble())
                  .arg(response.value("bodyBytes").toDouble());
      if (response.value("status").toInt() >= 400)
        color = dark ? "#ffbd70" : "#925400";
    } else {
      const auto detail = redactText(item->detail, secrets);
      if (item->direction == "ERROR") {
        value = QStringLiteral("选中请求失败 · ") + detail;
        color = dark ? "#ef7e7e" : "#a93731";
      } else if (item->direction == "CANCEL") {
        value = QStringLiteral("选中请求已取消 · ") + detail;
        color = dark ? "#ffbd70" : "#925400";
      } else if (item->direction == "PENDING") {
        value = QStringLiteral("选中请求等待响应 · ") + detail;
      } else if (item->direction == "HTTP") {
        value = QStringLiteral("选中响应未保留 · 仅保留事件元数据");
        color = dark ? "#ffbd70" : "#925400";
      } else {
        value = QStringLiteral("选中记录 · ") + detail;
      }
    }
  }
  status->setText(value);
  status->setStyleSheet(QString("color:%1").arg(color));
}
void ProtocolDebugPage::Impl::pruneOperationContext() {
  QSet<QString> retainedOperations;
  for (const auto &entry : session->entries())
    retainedOperations.insert(entry.operationId);
  retainedOperations.insert(session->requestOperation());
  for (auto it = operationContext.begin(); it != operationContext.end();)
    if (!retainedOperations.contains(it.key()))
      it = operationContext.erase(it);
    else
      ++it;
}
void ProtocolDebugPage::Impl::refresh() {
  controls();
  pruneOperationContext();
  if (paused->isChecked())
    return;
  const auto old = selected;
  const bool follow = selected == 0 || (!timeline->rows.isEmpty() &&
                                        selected == timeline->rows.back().id);
  QSignalBlocker block(log->selectionModel());
  timeline->refresh(*session, secrets, historyIdentity,
                    projects ? projects->projectId() : QString(),
                    operationContext);
  if (follow && !timeline->rows.isEmpty())
    selected = timeline->rows.back().id;
  int row = -1;
  for (int i = 0; i < timeline->rows.size(); ++i)
    if (timeline->rows[i].id == selected)
      row = i;
  if (row < 0 && !timeline->rows.isEmpty()) {
    row = timeline->rows.size() - 1;
    selected = timeline->rows[row].id;
  }
  if (row < 0) {
    selected = 0;
    log->clearSelection();
  }
  if (row >= 0) {
    log->setCurrentIndex(timeline->index(row, 0));
    if (follow)
      log->scrollToBottom();
  }
  if (old != selected)
    page = 0;
  empty->setVisible(timeline->rows.isEmpty());
  historyHint->setText(
      QStringLiteral("保留 %1 项 · 历史预算 %2 / %3 KiB%4")
          .arg(session->entries().size())
          .arg(session->retainedBytes() / 1024)
          .arg(http ? 16384 : 4096)
          .arg(session->omitted()
                   ? QStringLiteral(" · 显示历史未保留 %1 项（不代表网络丢包）")
                         .arg(session->omitted())
                   : QString()));
  showEntry();
}
void ProtocolDebugPage::Impl::showEntry() {
  const ProtocolDebugEntry *item = nullptr;
  for (const auto &e : session->entries())
    if (e.id == selected) {
      item = &e;
      break;
    }
  if (http && !session->active())
    showHttpRecordStatus(item);
  if (recordContext) {
    const auto context =
        item ? operationContext.value(item->operationId) : QJsonObject{};
    recordContext->setText(
        item ? QStringLiteral("记录环境：%1 · 当前环境：%2 · 记录请求：%3")
                   .arg(context.value("environment")
                            .toString(QStringLiteral("该记录未保留环境名称")),
                        projects->environment().value("name").toString(),
                        context.value("name").toString(
                            QStringLiteral("该记录未保留请求名称")))
             : QStringLiteral("当前环境：%1 · 尚无选中发送记录")
                   .arg(projects->environment().value("name").toString()));
  }
  QJsonObject r;
  if (item)
    r = item->response;
  if (item && item->operationId == session->latestOperation() &&
      !session->latestResponse().isEmpty())
    r = session->latestResponse();
  QByteArray bytes;
  int total = 0;
  const bool maskSensitive = !showSensitive->isChecked();
  auto visibleText = [&](const QString &text) {
    return maskSensitive ? redactText(text, secrets) : text;
  };
  auto visibleValue = [&](const QJsonValue &value) {
    return previewValue(value, secrets, {}, maskSensitive);
  };
  bool structured = false, hidden = maskSensitive && allMasked,
       unretained = false;
  QString bodyText, json, headerText, hex;
  if (http && !r.isEmpty()) {
    total = r.value("bodyBytes").toInt();
    const auto parsed = r.value("body");
    structured = parsed.isObject() || parsed.isArray();
    headerText = visibleValue(r.value("headers"));
    json = structured
               ? visibleValue(parsed)
               : QStringLiteral("响应不是JSON对象/数组；请使用Body或HEX查看。");
    if (structured) {
      bodyText = json;
      hex =
          maskSensitive
              ? QStringLiteral(
                    "结构化JSON的原始HEX默认遮蔽；开启“显示敏感值”可查看。")
              : QString::fromLatin1(
                    QByteArray::fromBase64(
                        r.value("bodyBase64").toString().left(5460).toLatin1())
                        .left(4095)
                        .toHex(' ')
                        .toUpper());
    } else {
      const auto encoded = r.value("bodyBase64").toString();
      const int start = std::max(0, page * 5460 - 4);
      bytes = QByteArray::fromBase64(encoded.mid(start, 5460 + 8).toLatin1());
      const auto view =
          byteTextPage(QByteArrayView(bytes), page ? 3 : 0, PageBytes);
      bodyText = visibleText(view.text);
      const auto guard = encoded.mid(std::max(0, page * 5460 - 5464), 16388);
      hidden |= maskSensitive && encodedNeedsMasking(guard, secrets);
      if (view.invalidUtf8)
        bodyText = QStringLiteral("[部分字节不是有效UTF-8；原始字节仍保留]\n") +
                   bodyText;
      bytes = bytes.mid(page ? 3 : 0, PageBytes);
    }
  } else if (!http && item && item->payloadBytes > item->payload.size()) {
    unretained = true;
    structured = true;
    total = int(item->payloadBytes);
    bodyText = visibleText(item->detail);
    hex = QStringLiteral("该消息内容未保留；仅保留事件元数据。");
  } else if (!http && item &&
             (item->direction == "TX" || item->direction == "RX")) {
    total = item->payload.size();
    const auto &raw = item->payload;
    structured = maskSensitive && (raw.contains('{') || raw.contains('['));
    if (structured) {
      if (raw.size() <= 262144) {
        const auto doc = QJsonDocument::fromJson(raw);
        if (doc.isObject())
          bodyText = visibleValue(doc.object());
        else if (doc.isArray())
          bodyText = visibleValue(doc.array());
        else
          bodyText =
              QStringLiteral("结构化或无法安全检查的消息，默认正文已遮蔽。");
      } else
        bodyText = QStringLiteral(
            "大型结构化消息无法安全预览，默认正文已遮蔽；原始消息仍保留。");
      hex = QStringLiteral("结构化消息的原始HEX默认遮蔽。");
    } else {
      const auto view = byteTextPage(QByteArrayView(raw),
                                     qsizetype(page) * PageBytes, PageBytes);
      bodyText = visibleText(view.text);
      if (view.invalidUtf8)
        bodyText =
            QStringLiteral("[二进制或无效UTF-8，使用HEX检查]\n") + bodyText;
      const auto guard =
          raw.mid(std::max(0, page * PageBytes - 4096), PageBytes + 8192);
      hidden |=
          maskSensitive && redactText(QString::fromUtf8(guard), secrets) !=
                               QString::fromUtf8(guard);
      bytes = raw.mid(page * PageBytes, PageBytes);
    }
  } else
    bodyText = item ? visibleText(item->detail)
               : http ? QStringLiteral("选择请求记录查看响应详情。")
                      : QStringLiteral("选择时间线中的响应或消息查看详情。");
  const int pages =
      structured ? 1 : std::max(1, (total + PageBytes - 1) / PageBytes);
  if (page >= pages) {
    page = pages - 1;
    showEntry();
    return;
  }
  if (hidden) {
    bodyText = QStringLiteral(
        "[存在长凭据、凭据数量超限或无法安全分页的凭据，正文已遮蔽]");
    json = bodyText;
    hex = bodyText;
  } else if (!structured && !bytes.isEmpty()) {
    const int visible = std::min(4095, int(bytes.size()));
    hex = QString::fromLatin1(bytes.left(visible).toHex(' ').toUpper());
    if (visible < bytes.size())
      hex += QStringLiteral(
          "\n… 本页HEX预览仅显示前4095B；切换字节页查看后续页。");
  }
  if (requestPreview) {
    // Only one immutable request snapshot is retained. Do not associate it
    // with an older history entry.
    auto sent = session->requestSnapshot();
    sent.remove("credentialSamples");
    sent.remove("httpProjectContext");
    requestPreview->setPlainText(
        item && item->operationId == session->requestOperation()
            ? visibleValue(sent)
            : QStringLiteral(
                  "仅保留最近一次已发送请求的快照；请选择最近的请求记录。"));
  }
  responseBody->setPlainText(bodyText.left(32768 + 256));
  responseJson->setPlainText(json.left(32768 + 256));
  responseHeaders->setPlainText(headerText.left(32768 + 256));
  responseHex->setPlainText(hex.left(32768));
  previous->setEnabled(page > 0);
  next->setEnabled(page + 1 < pages);
  pageHint->setText(
      unretained ? QStringLiteral("原始 %1B · 超出历史预算，仅保留事件元数据")
                       .arg(total)
      : structured ? QStringLiteral("结构化预览 · %1 · 字段有界")
                         .arg(maskSensitive ? QStringLiteral("敏感值隐藏")
                                            : QStringLiteral("敏感值可见"))
                   : QStringLiteral("字节页 %1 / %2 · 原始 %3B · %4")
                         .arg(page + 1)
                         .arg(pages)
                         .arg(total)
                         .arg(maskSensitive ? QStringLiteral("敏感值隐藏")
                                            : QStringLiteral("敏感值可见")));
}
QJsonObject ProtocolDebugPage::Impl::rawEditor() const {
  QJsonObject edit{{"baseUrl", url->text()},
                   {"query", query->rows()},
                   {"headers", headers->rows()},
                   {"authKind", auth->currentIndex()},
                   {"token", token->text()},
                   {"username", username->text()},
                   {"password", password->text()},
                   {"bodyKind", bodyKind->currentIndex()},
                   {"body", body->toPlainText()},
                   {"formBody", formBody->rows()},
                   {"messageKind", messageKind->currentIndex()},
                   {"message", message->toPlainText()}};
  if (http)
    edit["pathParameters"] = pathParameters->rows();
  return edit;
}
QString ProtocolDebugPage::Impl::liveEditorKey(const QString &id) const {
  if (!projects || id.isEmpty())
    return {};
  return QString::fromUtf8(
      QJsonDocument(
          QJsonArray{projects->projectId(), projects->environmentId(), id})
          .toJson(QJsonDocument::Compact));
}
QJsonObject
ProtocolDebugPage::Impl::restoreLiveEditor(QJsonObject request) const {
  if (!http || request.value("projectId").toString() != projects->projectId())
    return request;
  const auto found =
      liveEditors.constFind(liveEditorKey(request.value("id").toString()));
  if (found != liveEditors.cend() &&
      found->execution == QJsonObject{{"editor", request.value("editor")},
                                      {"params", request.value("params")}})
    request["editor"] = found->editor;
  return request;
}
void ProtocolDebugPage::Impl::pruneLiveEditors() {
  if (!projects)
    return;
  QHash<QString, QJsonObject> executions;
  for (const auto &value : projects->requests()) {
    const auto request = value.toObject();
    const auto identity =
        QString::fromUtf8(QJsonDocument(QJsonArray{request.value("projectId"),
                                                   request.value("id")})
                              .toJson(QJsonDocument::Compact));
    executions[identity] = QJsonObject{{"editor", request.value("editor")},
                                       {"params", request.value("params")}};
  }
  for (auto it = liveEditors.begin(); it != liveEditors.end();) {
    const auto identity = QString::fromUtf8(
        QJsonDocument(QJsonArray{it->projectId, it->requestId})
            .toJson(QJsonDocument::Compact));
    if (executions.value(identity) != it->execution)
      it = liveEditors.erase(it);
    else
      ++it;
  }
}
QJsonObject ProtocolDebugPage::Impl::draft(QString *error) const {
  const auto p = parameters(error, http);
  if (p.isEmpty() || (error && !error->isEmpty()))
    return {};
  SecretSamples samples;
  collectSecrets(p, samples);
  if (projects) {
    const auto runtime = projects->runtimeVariables();
    for (auto it = runtime.begin(); it != runtime.end(); ++it)
      if (it.value().toObject().value("secret").toBool())
        appendSecret(jsonText(it.value().toObject().value("value")), samples);
  }
  appendSecret(token->text(), samples);
  appendSecret(password->text(), samples);
  auto maskRows = [&](QJsonArray rows) {
    for (int i = 0; i < rows.size(); ++i) {
      auto row = rows[i].toObject();
      row["value"] = redactTemplate(row.value("value"), samples,
                                    row.value("key").toString());
      rows[i] = row;
    }
    return rows;
  };
  auto savedMessage = redact(message->toPlainText(), {}, samples);
  if (!http && messageKind->currentIndex() == 1) {
    QString source = message->toPlainText();
    source.remove(QRegularExpression("\\s"));
    const auto bytes = QByteArray::fromHex(source.toLatin1());
    if (encodedNeedsMasking(QString::fromLatin1(bytes.toBase64()), samples))
      savedMessage = QStringLiteral("[二进制消息可能包含凭据，已遮蔽]");
  }
  QJsonObject edit{
      {"baseUrl", safeUrl(url->text(), samples)},
      {"query", maskRows(query->rows())},
      {"headers", maskRows(headers->rows())},
      {"authKind", auth->currentIndex()},
      {"token", token->text().isEmpty() || referenceOnly(token->text())
                    ? token->text()
                    : QStringLiteral("[已遮蔽]")},
      {"username", username->text()},
      {"password", password->text().isEmpty() || referenceOnly(password->text())
                       ? password->text()
                       : QStringLiteral("[已遮蔽]")},
      {"bodyKind", bodyKind->currentIndex()},
      {"body", redactTemplate(body->toPlainText(), samples)},
      {"formBody", maskRows(formBody->rows())},
      {"messageKind", messageKind->currentIndex()},
      {"message", savedMessage}};
  if (http)
    edit["pathParameters"] = maskRows(pathParameters->rows());
  auto safe = redactTemplate(p, samples).toObject();
  safe["url"] = safeUrl(p.value("url").toString(), samples);
  safe.remove("credentialSamples");
  return {
      {"schemaVersion", 1},
      {"kind", http ? "http" : "webSocket"},
      {"id", draftId},
      {"name", redactText(name->text().trimmed().isEmpty()
                              ? (http ? QStringLiteral("未命名HTTP请求")
                                      : QStringLiteral("未命名WebSocket连接"))
                              : name->text().trimmed(),
                          samples)},
      {"params", safe},
      {"editor", edit},
      {"projectId", projects ? projects->projectId() : QString()},
      {"folder",
       requestFolder ? requestFolder->currentData().toString() : QString()},
      {"assertions",
       assertions ? httpTemplate::safeAssertions(assertions->rules(), samples)
                  : QJsonArray{}},
      {"extractionRows", extraction ? extraction->rows() : QJsonArray{}},
      {"documentation", http ? documentation->documentation() : QJsonObject{}},
      {"credentialsMasked", true}};
}
bool ProtocolDebugPage::Impl::applyDraft(const QJsonObject &incoming,
                                         QString *error) {
  // Only restore an exact local saved execution in the same
  // project/environment. Imported, changed or old masked definitions never
  // borrow another request's values. Raw values remain runtime-only and pass
  // the usual draft validation.
  const auto doc = restoreLiveEditor(incoming);
  auto fail = [&](const QString &why) {
    if (error)
      *error = why;
    return false;
  };
  if (error)
    error->clear();
  if (session->active())
    return fail(
        QStringLiteral("当前活动已保留，请先取消请求或断开连接后载入配置。"));
  if (doc.value("schemaVersion").toInt() != 1 ||
      doc.value("kind").toString() != (http ? "http" : "webSocket") ||
      !doc.value("params").isObject() ||
      QJsonDocument(doc).toJson(QJsonDocument::Compact).size() > DraftLimit)
    return fail(QStringLiteral("请求/连接配置的版本、类型或大小不匹配。"));
  const auto p = doc.value("params").toObject(),
             e = doc.value("editor").toObject();
  if (doc.value("prototypeOnly").toBool())
    return fail(QStringLiteral("模拟原型配置不能作为正式请求/连接载入。"));
  for (const auto &k : {"query", "headers", "formBody"}) {
    if (e.contains(k) && !e.value(k).isArray())
      return fail(QStringLiteral("配置键值表格式无效。"));
    const auto rows = e.value(k).toArray();
    if (rows.size() > 64)
      return fail(QStringLiteral("键值表超过64行。"));
    for (const auto &row : rows) {
      const auto r = row.toObject();
      if (!row.isObject() || !r.value("key").isString() ||
          !r.value("value").isString() ||
          r.value("key").toString().size() > 256 ||
          r.value("value").toString().size() > 8192)
        return fail(QStringLiteral("配置键值字段超过限制或格式无效；未载入。"));
    }
  }
  for (const auto &key : {"body", "message"})
    if (e.value(key).toString().size() > InputLimit)
      return fail(QStringLiteral("编辑内容超过1Mi字符；未载入。"));
  if (p.value("body").isString() &&
      p.value("body").toString().size() > InputLimit)
    return fail(QStringLiteral("请求体超过编辑上限；未载入。"));
  const auto incomingUrl =
      e.value("baseUrl").toString(p.value("url").toString());
  if (incomingUrl.size() > 4096 || e.value("token").toString().size() > 16384 ||
      e.value("password").toString().size() > 16384 ||
      e.value("username").toString().size() > 4096 ||
      p.value("caFile").toString().size() > 4096 ||
      p.value("subprotocol").toString().size() > 256)
    return fail(QStringLiteral("配置字段超过编辑上限；未载入。"));
  const int incomingCap = p.value(http ? "maxResponseBytes" : "maxMessageBytes")
                              .toInt(1024 * 1024),
            incomingTimeout = p.value("timeoutMs").toInt(10000);
  if (incomingCap < 1024 || incomingCap > 8 * 1024 * 1024 ||
      incomingCap % 1024 || incomingTimeout < 1 || incomingTimeout > 60000)
    return fail(
        QStringLiteral("容量须为1–8192整KiB，超时须为1–60000ms；未载入。"));
  if (p.value("headers").toObject().size() > 64)
    return fail(QStringLiteral("请求头超过64条；未载入。"));
  if (http &&
      !QStringList{"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"}
           .contains(p.value("method").toString("GET")))
    return fail(QStringLiteral("配置中的HTTP方法无效；未载入。"));
  const auto incomingHeaders = p.value("headers").toObject();
  for (auto it = incomingHeaders.constBegin(); it != incomingHeaders.constEnd();
       ++it)
    if (!it.value().isString() || it.key().size() > 256 ||
        it.value().toString().size() > 8192)
      return fail(QStringLiteral("配置请求头格式无效或超过限制；未载入。"));
  if (e.contains("body") && !e.value("body").isString())
    return fail(QStringLiteral("编辑Body须为文本；未载入。"));
  const auto incomingBody = e.contains("body")   ? e.value("body").toString()
                            : p.contains("body") ? jsonText(p.value("body"))
                                                 : QString();
  if (incomingBody.size() > InputLimit)
    return fail(QStringLiteral("Body超过编辑上限；未载入。"));
  if (http) {
    const auto docError =
        openapi::validateDocumentation(doc.value("documentation"));
    const auto pathError =
        openapi::validatePathParameters(e.value("pathParameters"));
    if (!docError.isEmpty() || !pathError.isEmpty())
      return fail(docError + pathError);
    if (doc.contains("assertions") && !doc.value("assertions").isArray())
      return fail(QStringLiteral("断言设置须为数组。"));
    const auto assertionError =
        HttpAssertions::validate(doc.value("assertions").toArray());
    if (!assertionError.isEmpty())
      return fail(assertionError);
    const auto rows = doc.value("extractionRows").toArray();
    if (rows.size() > 32)
      return fail(QStringLiteral("提取规则超过32行。"));
    QJsonArray rules;
    for (const auto &v : rows) {
      const auto r = v.toObject();
      if (!v.isObject() || !r.value("key").isString() ||
          !r.value("value").isString())
        return fail(QStringLiteral("提取规则格式无效。"));
      if (r.value("enabled").toBool(true)) {
        const auto path = r.value("value").toString();
        rules.append(QJsonObject{
            {"variable", r.value("key")},
            {"source", path.startsWith("header:") ? "header" : "json"},
            {"path", path.startsWith("header:") ? path.mid(7) : path}});
      }
    }
    const auto why = HttpProjectStore::validateRules(rules);
    if (!why.isEmpty())
      return fail(why);
    if (doc.value("folder").toString().size() > 128)
      return fail(QStringLiteral("文件夹名称过长。"));
  }
  loading = true;
  draftId = doc.value("id").toString().left(128);
  historyIdentity = draftId.isEmpty()
                        ? QUuid::createUuid().toString(QUuid::WithoutBraces)
                        : draftId;
  name->setText(doc.value("name").toString().left(128));
  url->setText(e.value("baseUrl").toString(p.value("url").toString()));
  method->setCurrentText(p.value("method").toString("GET"));
  query->setRows(e.value("query").toArray());
  if (http) {
    pathParameters->setRows(e.value("pathParameters").toArray());
    documentation->setDocumentation(doc.value("documentation").toObject());
    documentation->setRequestAddress(method->currentText(), url->text());
  }
  if (e.contains("headers"))
    headers->setRows(e.value("headers").toArray());
  else {
    QJsonArray rows;
    const auto hs = p.value("headers").toObject();
    for (auto it = hs.constBegin(); it != hs.constEnd(); ++it)
      rows.append(QJsonObject{
          {"enabled", true}, {"key", it.key()}, {"value", it.value()}});
    headers->setRows(rows);
  }
  auth->setCurrentIndex(
      std::clamp(e.value("authKind").toInt(http && !doc.contains("id") ? 3 : 0),
                 0, http ? 3 : 2));
  token->setText(e.value("token").toString());
  username->setText(e.value("username").toString());
  password->setText(e.value("password").toString());
  bodyKind->setCurrentIndex(std::clamp(
      e.value("bodyKind")
          .toInt(p.value("body").isObject() || p.value("body").isArray() ? 2
                 : p.contains("body")                                    ? 1
                                                                         : 0),
      0, 3));
  body->setPlainText(incomingBody);
  formBody->setRows(e.value("formBody").toArray());
  messageKind->setCurrentIndex(
      std::clamp(e.value("messageKind").toInt(), 0, 1));
  message->setPlainText(e.value("message").toString().left(InputLimit));
  timeout->setValue(p.value("timeoutMs").toInt(10000));
  cap->setValue(p.value(http ? "maxResponseBytes" : "maxMessageBytes")
                    .toInt(1024 * 1024) /
                1024);
  subprotocol->setText(p.value("subprotocol").toString());
  caFile->setText(p.value("caFile").toString());
  if (projects) {
    projectDefinitionsChanged();
    const int at = requestFolder->findData(doc.value("folder").toString());
    requestFolder->setCurrentIndex(at < 0 ? 0 : at);
    extraction->setRows(doc.value("extractionRows").toArray());
    assertions->setRules(doc.value("assertions").toArray());
  }
  dirty = false;
  loading = false;
  if (http) {
    httpLibrary->setCurrentRequestId(draftId);
    const bool imported = !doc.value("documentation")
                               .toObject()
                               .value("method")
                               .toString()
                               .isEmpty() &&
                          !doc.value("documentation")
                               .toObject()
                               .value("path")
                               .toString()
                               .isEmpty();
    docsMode->setEnabled(imported);
    setWorkspaceMode(viewModeById.value(draftId, imported ? 0 : 1));
    updateIdentity();
    refresh();
  }
  const bool restoredRuntime = doc.value("editor") != incoming.value("editor");
  warn(doc.value("credentialsMasked").toBool() &&
               (QJsonDocument(e).toJson().contains(
                    QStringLiteral("已遮蔽").toUtf8()) ||
                (!restoredRuntime && QJsonDocument(p).toJson().contains(
                                         QStringLiteral("已遮蔽").toUtf8())))
           ? QStringLiteral("已保存定义含遮蔽占位，当前运行期未保留原值；显示开"
                            "关无法恢复，请重新填写或使用登录运行变量。")
           : QString(),
       false);
  return true;
}
bool ProtocolDebugPage::Impl::saveDraft(QString *error) {
  auto doc = draft(error);
  if (error && !error->isEmpty())
    return false;
  const auto savingId = draftId.isEmpty()
                            ? QUuid::createUuid().toString(QUuid::WithoutBraces)
                            : draftId;
  doc["id"] = savingId;
  auto candidate = saved;
  int at = -1;
  for (int i = 0; i < candidate.size(); ++i)
    if (candidate[i].toObject().value("id").toString() == savingId)
      at = i;
  if (at >= 0)
    candidate[at] = doc;
  else {
    if (candidate.size() >= (http ? 512 : 64)) {
      if (error)
        *error = QStringLiteral("最多保存%1个请求或连接，请先删除旧项。")
                     .arg(http ? 512 : 64);
      return false;
    }
    candidate.append(doc);
  }
  if (QJsonDocument(candidate).toJson(QJsonDocument::Compact).size() >
      DraftLimit) {
    if (error)
      *error = QStringLiteral("保存列表超过8MiB；请减少请求数量或Body大小。");
    return false;
  }
  const auto editor = http ? rawEditor() : QJsonObject{};
  const auto runtimeKey = http ? liveEditorKey(savingId) : QString();
  const auto runtimeBytes =
      http ? 2 * QJsonDocument(editor).toJson(QJsonDocument::Compact).size() +
                 2 * QJsonDocument(doc).toJson(QJsonDocument::Compact).size()
           : 0;
  qsizetype retainedBytes = runtimeBytes;
  if (http && editor != doc.value("editor").toObject()) {
    for (auto it = liveEditors.cbegin(); it != liveEditors.cend(); ++it)
      if (it.key() != runtimeKey)
        retainedBytes += it->bytes;
    if (retainedBytes > 16 * 1024 * 1024) {
      if (error)
        *error = QStringLiteral("当前运行期请求值超过16MiB；本次保存未提交。请"
                                "减少Body或参数内容。");
      return false;
    }
  }
  const auto previous = saved;
  saved = candidate;
  if (!writeLibrary(error)) {
    saved = previous;
    return false;
  }
  if (http) {
    liveEditors.remove(runtimeKey);
    if (editor != doc.value("editor").toObject()) {
      // Use the store's final masked representation as the restoration fence.
      for (const auto &value : projects->requests()) {
        const auto stored = value.toObject();
        if (stored.value("id").toString() == savingId &&
            stored.value("projectId").toString() == projects->projectId()) {
          liveEditors.insert(
              runtimeKey,
              LiveEditor{QJsonObject{{"editor", stored.value("editor")},
                                     {"params", stored.value("params")}},
                         editor, projects->projectId(), savingId,
                         runtimeBytes});
          break;
        }
      }
    }
  }
  for (auto it = operationContext.begin(); it != operationContext.end(); ++it)
    if (projects &&
        it.value().value("requestId").toString() == historyIdentity &&
        it.value().value("projectId").toString() == projects->projectId())
      it.value()["requestId"] = savingId;
  historyIdentity = savingId;
  draftId = savingId;
  dirty = false;
  refreshLibrary();
  updateIdentity();
  warn(http ? QStringLiteral("请求定义已保存（凭据已遮蔽）；本次运行保留原始参"
                             "数与Body，切换接口不会丢失；不会自动发送。")
            : QStringLiteral("连接已保存（凭据已遮蔽）；不会自动连接。"),
       false);
  return true;
}
bool ProtocolDebugPage::Impl::writeLibrary(QString *error) {
  if (!settings) {
    if (error)
      *error = QStringLiteral("未提供配置存储位置，不能宣称已保存。");
    return false;
  }
  if (projects)
    return projects->setRequests(saved, error);
  settings->setValue(key(), QJsonDocument(QJsonObject{{"schemaVersion", 1},
                                                      {"entries", saved}})
                                .toJson(QJsonDocument::Compact));
  settings->sync();
  if (settings->status() != QSettings::NoError) {
    if (error)
      *error =
          QStringLiteral("请求配置写入失败；请检查配置目录权限与可用空间。");
    return false;
  }
  return true;
}
void ProtocolDebugPage::Impl::loadLibrary() {
  if (projects) {
    saved = projects->requests();
    projectDefinitionsChanged();
    if (!projects->loadError().isEmpty())
      warn(projects->loadError());
    return;
  }
  if (!settings)
    return;
  const auto bytes = settings->value(key()).toByteArray();
  if (bytes.size() > DraftLimit)
    return;
  const auto doc = QJsonDocument::fromJson(bytes).object();
  if (doc.value("schemaVersion").toInt() != 1)
    return;
  const auto entries = doc.value("entries").toArray();
  if (entries.size() > 64)
    return;
  for (const auto &row : entries) {
    const auto item = row.toObject();
    if (item.value("schemaVersion").toInt() == 1 &&
        item.value("kind").toString() == (http ? "http" : "webSocket"))
      saved.append(item);
  }
  if (projects)
    projectDefinitionsChanged();
  refreshLibrary();
}
void ProtocolDebugPage::Impl::refreshLibrary() {
  if (http) {
    httpLibrary->setRequests(saved, projects->projectId());
    httpLibrary->setFolderFilter(projectPanel->folderFilter());
    httpLibrary->setSearch(search->text());
    httpLibrary->setCurrentRequestId(draftId);
    libraryEmpty->setVisible(!libraryCollapsed &&
                             httpLibrary->requestCount() == 0);
    libraryEmpty->setText(
        !search->text().isEmpty()
            ? QStringLiteral("没有匹配接口，试试其他名称、方法、分类或路径。")
        : saved.isEmpty()
            ? QStringLiteral(
                  "当前项目还没有请求。\n导入接口定义，或新建草稿并保存。")
            : QStringLiteral("当前分类没有请求。切换全部请求查看其他接口。"));
    return;
  }
  const auto selectedId =
      library->currentItem()
          ? library->currentItem()->data(Qt::UserRole).toString()
          : QString();
  library->clear();
  int projectCount = 0;
  QHash<QString, QVector<QJsonObject>> groups;
  QStringList order;
  for (const auto &row : saved) {
    const auto r = row.toObject();
    if (http &&
        r.value("projectId").toString(defaultProject) == projects->projectId())
      ++projectCount;
    if (projectPanel && !projectPanel->matches(r, defaultProject))
      continue;
    const auto label = r.value("name").toString();
    const auto endpoint = r.value("params").toObject().value("url").toString();
    const auto folder = http ? r.value("folder").toString() : QString();
    if (!search->text().isEmpty() &&
        !label.contains(search->text(), Qt::CaseInsensitive) &&
        !endpoint.contains(search->text(), Qt::CaseInsensitive) &&
        !folder.contains(search->text(), Qt::CaseInsensitive))
      continue;
    if (!groups.contains(folder))
      order << folder;
    groups[folder].append(r);
  }
  if (http) {
    QStringList sorted;
    for (const auto &folder : projects->project().value("folders").toArray())
      if (groups.contains(folder.toString()) &&
          !sorted.contains(folder.toString()))
        sorted << folder.toString();
    for (const auto &folder : order)
      if (!folder.isEmpty() && !sorted.contains(folder))
        sorted << folder;
    if (groups.contains(QString()))
      sorted << QString();
    order = sorted;
  }
  for (const auto &folder : order) {
    const auto &requests = groups[folder];
    for (int i = 0; i < requests.size(); ++i) {
      const auto &r = requests[i];
      const auto label = r.value("name").toString();
      const auto endpoint =
          r.value("params").toObject().value("url").toString();
      auto *item = new QListWidgetItem(
          (http ? r.value("params").toObject().value("method").toString("GET")
                : QString("WS")) +
              "  " + label,
          library);
      item->setData(Qt::UserRole, r.value("id"));
      item->setData(Qt::UserRole + 1, folder);
      const bool heading = http && i == 0;
      if (heading)
        item->setData(
            Qt::UserRole + 2,
            QStringLiteral("%1 · %2")
                .arg(folder.isEmpty() ? QStringLiteral("未分类") : folder)
                .arg(requests.size()));
      item->setToolTip(
          (http ? (folder.isEmpty() ? QStringLiteral("未分类") : folder) + '\n'
                : QString()) +
          label + '\n' + endpoint);
      item->setSizeHint(
          {160, 42 + (heading ? library->fontMetrics().height() + 12 : 0)});
      if (item->data(Qt::UserRole).toString() == selectedId)
        library->setCurrentItem(item);
    }
  }
  libraryEmpty->setVisible(library->count() == 0);
  const auto emptyText =
      !search->text().isEmpty()
          ? QStringLiteral("没有匹配请求或连接，试试其他名称、分类或地址。")
      : http && projectCount > 0
          ? QStringLiteral("当前分类没有请求。切换到“全部请求”查看其他接口。")
      : http ? QStringLiteral(
                   "当前项目还没有请求。\n新建草稿并保存，或从顶部创建请求。")
             : QStringLiteral("还没有保存连接。\n新建草稿后点击“保存连接”。");
  libraryEmpty->setText(emptyText);
}
void ProtocolDebugPage::Impl::openSequence() {
  if (!sequence || session->active())
    return;
  QDialog dialog(q);
  dialog.setObjectName("httpSequenceDialog");
  dialog.setWindowTitle(QStringLiteral("项目顺序联调"));
  dialog.resize(760, 520);
  auto *layout = new QVBoxLayout(&dialog);
  auto *hint = text(QStringLiteral(
      "勾选已保存请求，用上移/"
      "下移调整执行顺序。点击运行才发送；使用当前环境，每步完成提取后再"
      "解析下一步。未保存的编辑不参与。"));
  layout->addWidget(hint);
  auto *table = new QTableWidget(0, 3);
  table->setObjectName("httpSequenceSelection");
  table->setHorizontalHeaderLabels({QStringLiteral("执行"),
                                    QStringLiteral("请求"),
                                    QStringLiteral("文件夹")});
  table->setColumnWidth(0, 48);
  table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  table->verticalHeader()->hide();
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  for (const auto &value : projects->requests()) {
    const auto r = value.toObject();
    if (r.value("projectId").toString() != projects->projectId())
      continue;
    const int at = table->rowCount();
    table->insertRow(at);
    auto *check = new QTableWidgetItem;
    check->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable |
                    Qt::ItemIsSelectable);
    check->setCheckState(Qt::Unchecked);
    check->setData(Qt::UserRole, r.value("id").toString());
    table->setItem(at, 0, check);
    table->setItem(
        at, 1,
        new QTableWidgetItem(redactText(r.value("name").toString(), secrets)));
    table->setItem(at, 2, new QTableWidgetItem(r.value("folder").toString()));
  }
  layout->addWidget(table, 1);
  auto *tools = new QHBoxLayout;
  auto *up = btn(QStringLiteral("上移"), "httpSequenceUp");
  auto *down = btn(QStringLiteral("下移"), "httpSequenceDown");
  tools->addWidget(up);
  tools->addWidget(down);
  auto *policy = new QCheckBox(QStringLiteral("失败后继续后续请求"));
  policy->setObjectName("httpSequenceContinue");
  tools->addWidget(policy);
  tools->addStretch();
  layout->addLayout(tools);
  auto move = [table](int delta) {
    const int row = table->currentRow(), target = row + delta;
    if (row < 0 || target < 0 || target >= table->rowCount())
      return;
    for (int c = 0; c < 3; ++c) {
      auto *a = table->takeItem(row, c);
      auto *b = table->takeItem(target, c);
      table->setItem(row, c, b);
      table->setItem(target, c, a);
    }
    table->setCurrentCell(target, 1);
  };
  connect(up, &QPushButton::clicked, &dialog, [move] { move(-1); });
  connect(down, &QPushButton::clicked, &dialog, [move] { move(1); });
  auto *buttons =
      new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  buttons->button(QDialogButtonBox::Ok)
      ->setText(QStringLiteral("运行选定请求"));
  buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
  layout->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  if (dialog.exec() != QDialog::Accepted)
    return;
  QStringList ids;
  for (int row = 0; row < table->rowCount(); ++row)
    if (table->item(row, 0)->checkState() == Qt::Checked)
      ids << table->item(row, 0)->data(Qt::UserRole).toString();
  QString error;
  if (!startSequence(ids, policy->isChecked(), &error))
    warn(error);
}
bool ProtocolDebugPage::Impl::startSequence(const QStringList &ids,
                                            bool continueOnFailure,
                                            QString *error) {
  QString local;
  if (!error)
    error = &local;
  error->clear();
  if (!sequence || session->active()) {
    *error = QStringLiteral("顺序联调要求空闲HTTP页。");
    return false;
  }
  if (ids.isEmpty() || ids.size() > 128) {
    *error = QStringLiteral("请选择1–128个已保存请求。");
    return false;
  }
  QJsonArray snapshots;
  ProtocolDebugPage checker(ProtocolDebugSession::Mode::Http, nullptr);
  for (const auto &id : ids) {
    QJsonObject found;
    for (const auto &value : projects->requests()) {
      const auto r = value.toObject();
      if (r.value("id").toString() == id &&
          r.value("projectId").toString() == projects->projectId()) {
        found = r;
        break;
      }
    }
    if (found.isEmpty() || !checker.loadDraft(found, error)) {
      if (error->isEmpty())
        *error = QStringLiteral("请求不存在或已移出当前项目。");
      return false;
    }
    snapshots.append(found);
  }
  if (!sequence->start(snapshots, continueOnFailure, error))
    return false;
  responseTabs->setCurrentIndex(responseTabs->count() - 1);
  return true;
}
void ProtocolDebugPage::Impl::showSequence() {
  if (!sequence || !sequenceView)
    return;
  const auto report = sequence->report();
  const auto counts = report.value("counts").toObject();
  QStringList lines;
  lines << QStringLiteral("%1 · 共%2步 · 通过%3 / 失败%4 / 取消%5 / 跳过%6")
               .arg(sequence->running() ? QStringLiteral("顺序联调运行中")
                                        : QStringLiteral("顺序联调已结束"))
               .arg(report.value("plannedSteps").toInt())
               .arg(counts.value("passed").toInt())
               .arg(counts.value("failed").toInt())
               .arg(counts.value("cancelled").toInt())
               .arg(counts.value("skipped").toInt());
  for (const auto &value : report.value("results").toArray()) {
    const auto r = value.toObject();
    lines << QStringLiteral("\n第%1步 · HTTP %2 · %3")
                 .arg(r.value("step").toInt())
                 .arg(r.value("status").toInt())
                 .arg(r.value("message").toString());
    for (const auto &v : r.value("assertions").toArray()) {
      const auto a = v.toObject();
      lines << QStringLiteral("  断言#%1：%2")
                   .arg(a.value("index").toInt())
                   .arg(a.value("message").toString());
    }
  }
  sequenceView->setPlainText(lines.join('\n'));
}
ProtocolDebugPage::ProtocolDebugPage(ProtocolDebugSession::Mode mode,
                                     QSettings *settings, QWidget *parent)
    : QWidget(parent), d(std::make_unique<Impl>(this, mode, settings)) {}
ProtocolDebugPage::~ProtocolDebugPage() {
  // QWidget deletes its child widgets before QObject disconnects receivers.
  // Cancel while the Impl and form are alive; then sever callbacks into Impl.
  d->refreshTimer.stop();
  if (auto *sync = findChild<QDialog *>("backendApiSyncDialog")) {
    sync->reject();
    delete sync;
  }
  if (d->sequence)
    d->sequence->stop();
  d->session->cancel();
  if (d->backendSession)
    d->backendSession->cancel();
  if (d->authenticationSession)
    d->authenticationSession->cancel();
  for (auto *sender : findChildren<QObject *>())
    QObject::disconnect(sender, nullptr, this, nullptr);
  QObject::disconnect(&d->refreshTimer, nullptr, this, nullptr);
}
HttpSequenceRunner *ProtocolDebugPage::sequenceRunner() const {
  return d->sequence.get();
}
bool ProtocolDebugPage::startHttpSequence(const QStringList &ids,
                                          bool continueOnFailure,
                                          QString *error) {
  return d->startSequence(ids, continueOnFailure, error);
}
QJsonObject ProtocolDebugPage::assertionResult() const {
  return d->assertionReport;
}
HttpProjectStore *ProtocolDebugPage::projectStore() const {
  return d->projects.get();
}
QJsonObject ProtocolDebugPage::exportHttpProject(QString *error) const {
  if (error)
    error->clear();
  if (!d->projects) {
    if (error)
      *error = QStringLiteral("WebSocket页不使用HTTP项目。");
    return {};
  }
  QJsonArray requests;
  for (const auto &value : d->projects->requests())
    if (value.toObject().value("projectId").toString() ==
        d->projects->projectId())
      requests.append(value);
  return d->projects->exportProject(requests);
}
bool ProtocolDebugPage::importHttpProject(const QJsonObject &document,
                                          QString *error) {
  if (d->session->active()) {
    if (error)
      *error = QStringLiteral("当前活动已保留，请先取消请求。");
    return false;
  }
  if (!d->agreeToReplace()) {
    if (error)
      *error = QStringLiteral("保留未保存编辑，未导入项目。");
    return false;
  }
  return d->importProjectDocument(document, error);
}
bool ProtocolDebugPage::importBackendApiProject(const QJsonObject &document,
                                                QString *error) {
  auto fail = [&](const QString &why) {
    if (error)
      *error = why;
    return false;
  };
  if (!d->projects || !d->settings)
    return fail(QStringLiteral("未提供HTTP项目存储位置。"));
  if (d->session->active() || d->backendSession->active() ||
      d->authenticationSession->active())
    return fail(
        QStringLiteral("活动仍在运行，请完成或取消后导入；原活动已保留。"));
  const bool merge = document.value("backendApiMerge").toBool();
  if (merge && document.value("mergeContext").toObject() !=
                   QJsonObject{{"projectId", d->projects->projectId()},
                               {"environmentId", d->projects->environmentId()},
                               {"revision", double(d->projects->revision())}})
    return fail(QStringLiteral("合并来源的项目上下文已变化，请重新预览。"));
  const auto initialDraftId = d->draftId;
  const auto initialProject = d->projects->projectId();
  const auto initialEnvironment = d->projects->environmentId();
  auto expectedRevision = d->projects->revision();
  if (d->dirty) {
    QMessageBox confirm(this);
    confirm.setObjectName("backendApiDraftConfirmation");
    confirm.setWindowTitle(QStringLiteral("保留当前请求编辑"));
    confirm.setText(
        merge ? QStringLiteral("合并前请先处理当前未保存编辑。选择保存后，本地"
                               "执行配置仍保留。")
              : QStringLiteral(
                    "导入后会载入新项目请求。请先处理当前未保存编辑。"));
    auto *save = confirm.addButton(QStringLiteral("保存当前请求并继续"),
                                   QMessageBox::AcceptRole);
    auto *discard = confirm.addButton(QStringLiteral("放弃编辑并继续"),
                                      QMessageBox::DestructiveRole);
    auto *keep =
        confirm.addButton(QStringLiteral("返回编辑"), QMessageBox::RejectRole);
    confirm.setDefaultButton(keep);
    confirm.exec();
    if (d->projects->projectId() != initialProject ||
        d->projects->environmentId() != initialEnvironment ||
        d->projects->revision() != expectedRevision)
      return fail(QStringLiteral("确认期间项目/环境已变化，未导入。"));
    if (confirm.clickedButton() == save) {
      if (!d->saveDraft(error))
        return false;
      expectedRevision = d->projects->revision();
    } else if (confirm.clickedButton() != discard)
      return fail(QStringLiteral("保留当前编辑，未创建项目。"));
  }
  if (d->projects->projectId() != initialProject ||
      d->projects->environmentId() != initialEnvironment ||
      d->projects->revision() != expectedRevision ||
      d->backendSession->active() || d->authenticationSession->active())
    return fail(QStringLiteral("导入上下文或活动已变化，未提交。"));
  if (merge) {
    if (!confirmBackendApiMerge(
            this, d->projects.get(), document, error, [this] {
              return !d->session->active() && !d->backendSession->active() &&
                     !d->authenticationSession->active();
            }))
      return false;
    d->projectDefinitionsChanged();
    auto selectedRequest = QJsonObject{};
    for (const auto &v : d->projects->requests()) {
      const auto r = v.toObject();
      if (r.value("projectId").toString() != initialProject)
        continue;
      if (selectedRequest.isEmpty())
        selectedRequest = r;
      if (r.value("id").toString() == initialDraftId) {
        selectedRequest = r;
        break;
      }
    }
    if (!selectedRequest.isEmpty() && !d->applyDraft(selectedRequest, error))
      return false;
    d->warn(QStringLiteral("接口定义已合并；本地执行配置保留，尚未发送。"),
            false);
    return true;
  }
  if (!d->importProjectDocument(document, error))
    return false;
  d->search->clear();
  if (auto *filter = findChild<QComboBox *>("httpFolderFilter"))
    filter->setCurrentIndex(0);
  for (const auto &value : d->projects->requests()) {
    const auto request = value.toObject();
    if (request.value("projectId").toString() != d->projects->projectId())
      continue;
    if (!d->applyDraft(request, error))
      return false;
    d->refreshLibrary();
    d->httpLibrary->setCurrentRequestId(request.value("id").toString());
    break;
  }
  d->warn(
      QStringLiteral("已导入 %1 个请求，尚未发送。请配置路径参数与业务认证。")
          .arg(document.value("requests").toArray().size()),
      false);
  if (d->pathParameters->isVisible())
    d->pathParameters->focusMissing();
  else
    d->name->setFocus();
  return true;
}
ProtocolDebugSession *ProtocolDebugPage::backendApiSession() const {
  return d->backendSession;
}
ProtocolDebugSession *ProtocolDebugPage::authenticationSession() const {
  return d->authenticationSession;
}
ProtocolDebugSession *ProtocolDebugPage::session() const { return d->session; }
void ProtocolDebugPage::setDarkTheme(bool dark) {
  d->dark = dark;
  setProperty("darkTheme", dark);
  setFont(design::font(16));
  setPalette(design::textPalette(palette(), dark));
  d->warn(d->warning->text(), d->warningError);
  const auto theme=design::soft::colors(dark);
  design::soft::enable(this, dark);
  setStyleSheet(design::soft::restyle(
      QString("#protocolLibraryPanel {background:%1;border-right:1px "
              "solid %2;} #protocolTitle "
              "{font-size:20px;font-weight:600;} "
              "#protocolLibraryEmpty {color:%3;padding:10px 4px;} "
              "QToolButton#httpDocumentationMode, "
              "QToolButton#httpDebugMode {background:transparent;"
              "color:%3;border:0;border-bottom:2px solid transparent;"
              "border-radius:0;} "
              "QToolButton#httpDocumentationMode:checked, "
              "QToolButton#httpDebugMode:checked {background:%5;"
              "color:%4;border-bottom:2px solid %4;font-weight:600;}")
          .arg(theme.side.name(),theme.border.name(),theme.muted.name(),theme.accent.name(),
               theme.selection.name()), dark) + design::soft::chrome(dark));
  if (d->http) {
    // Apply after stylesheet polish, which can restore the old content palette.
    // setWidget() enables content auto-fill; theme its surface explicitly too.
    auto *scroll = findChild<QScrollArea *>("httpParametersScroll");
    const QColor surface = design::soft::colors(dark).surface;
    for (auto *widget : {scroll->viewport(), scroll->widget()}) {
      auto colors = design::textPalette(widget->palette(), dark);
      colors.setColor(QPalette::Window, surface);
      colors.setColor(QPalette::Base, surface);
      widget->setPalette(colors);
      widget->setAutoFillBackground(true);
    }
  }
  if (d->documentation)
    d->documentation->setDarkTheme(dark);
  if (d->httpLibrary)
    d->httpLibrary->setDarkTheme(dark);
  d->timeline->dark = dark;
  d->refresh();
}
void ProtocolDebugPage::triggerSend() {
  if (d->http) {
    d->setWorkspaceMode(1);
    d->primaryAction();
  } else if (d->session->connected())
    d->sendMessage();
  else if (!d->session->active())
    d->primaryAction();
}
void ProtocolDebugPage::triggerShortcutSend() {
  if (d->http && d->workspaceModes->currentIndex() != 1)
    return;
  triggerSend();
}
void ProtocolDebugPage::focusRequestSearch() {
  if (!d->http) {
    focusUrl();
    return;
  }
  d->libraryToggle->setChecked(false);
  d->search->setFocus();
  d->search->selectAll();
}
void ProtocolDebugPage::focusUrl() {
  d->url->setFocus();
  d->url->selectAll();
}
bool ProtocolDebugPage::dirty() const { return d->dirty; }
bool ProtocolDebugPage::createSavedRequest(const QString &name,
                                           const QString &url, QString *error) {
  auto fail = [&](const QString &message) {
    if (error)
      *error = message;
    return false;
  };
  if (error)
    error->clear();
  if (name.trimmed().isEmpty() || name.trimmed().size() > 128)
    return fail(QStringLiteral("请求或连接名称须为1–128个字符。"));
  if (d->session->active())
    return fail(QStringLiteral(
        "当前协议活动已保留，请先取消请求或断开连接，再创建请求或连接。"));
  const auto initialUrl = d->http && url.trimmed().isEmpty()
                              ? QStringLiteral("{{base_url}}/")
                              : url.trimmed();
  QJsonObject params{
      {"url", initialUrl},
      {"method", "GET"},
      {"timeoutMs", 10000},
      {"connectTimeoutMs", 5000},
      {d->http ? "maxResponseBytes" : "maxMessageBytes", 1048576}};
  const auto validation =
      d->http && initialUrl.contains("{{")
          ? QString()
          : ProtocolDebugSession::validate(params, d->session->mode());
  if (!validation.isEmpty())
    return fail(validation);
  if (!d->agreeToReplace())
    return fail(QStringLiteral("已保留当前未保存编辑。"));
  if (!d->applyDraft(
          {{"schemaVersion", 1},
           {"kind", d->http ? "http" : "webSocket"},
           {"name", name.trimmed()},
           {"params", params},
           {"editor", QJsonObject{}},
           {"folder", d->projectPanel && d->projectPanel->folderFilter() != "*"
                          ? d->projectPanel->folderFilter()
                          : QString()}},
          error))
    return false;
  return d->saveDraft(error);
}
bool ProtocolDebugPage::saveDraft(QString *error) {
  QString local;
  return d->saveDraft(error ? error : &local);
}
bool ProtocolDebugPage::loadDraft(const QJsonObject &draft, QString *error) {
  return d->applyDraft(draft, error);
}
QJsonObject ProtocolDebugPage::exportDraft(QString *error) const {
  QString local;
  return d->draft(error ? error : &local);
}
QJsonObject ProtocolDebugPage::requestParameters(QString *error) const {
  QString local;
  return d->parameters(error ? error : &local);
}
QString ProtocolDebugPage::summary() const { return d->status->text(); }
} // namespace portbridge
