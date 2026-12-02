#include "workflow_page.hpp"
#include "workflow_canvas.hpp"
#include "protocol_preview.hpp"
#include "workspace_project_dialogs.hpp"
#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QTabBar>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace portbridge {
using namespace workflowUi;
using namespace QtNodes;
namespace {
constexpr int PreviewCharacters = 32768;
constexpr int HistoryBytes = 16 * 1024 * 1024;
QString preview(const QJsonValue &value, const SecretSamples &secrets = {}, const QString &key = {}) {
    return previewValue(value,secrets,key);
}
QPushButton *button(const QString &text, const QString &name, QWidget *parent = nullptr) {
    auto *b = new QPushButton(text, parent);
    b->setObjectName(name);
    b->setAccessibleName(text);
    b->setMinimumHeight(30);
    return b;
}
QString htmlEscape(const QString &s) {
    QString out = s;
    out.replace('&', QStringLiteral("&amp;"));
    out.replace('<', QStringLiteral("&lt;"));
    out.replace('>', QStringLiteral("&gt;"));
    out.replace('"', QStringLiteral("&quot;"));
    return out;
}
} // namespace

struct WorkflowPage::Impl {
    WorkflowPage *q;
    WorkflowRunner *runner;
    WorkflowGraphModel *model;
    BasicGraphicsScene *scene;
    View *view;
    bool dark = true, restoring = false, compact = false;
    QString selected, path;
    QJsonObject saved, lastRunVariables;
    std::function<QVector<ConnectionConfig>()> profiles;
    std::function<bool(const WorkflowDocument &, QString *)> prepare;
    std::function<bool(const QString &)> projectSwitchCallback;
    std::function<void()> newProjectCallback;
    QLineEdit *title;
    QLabel *eyebrow = nullptr, *saveState, *description, *resource, *status, *issue, *graphInfo,
           *inspectorHead, *inspectorMeta, *inspectorIcon, *canvasTitle, *resultStatus,
           *resultDetail, *paletteEmpty, *projectSummaryLabel = nullptr;
    QTabWidget *responseTabs;
    QPlainTextEdit *responseBody, *responseHeaders;
    QPushButton *recordTab, *variableTab, *initVarsTab;
    QPushButton *run, *stepBtn, *testNodeBtn, *pause, *stop, *reportBtn, *save, *templates, *open,
        *exportFile, *undo, *redo, *remove, *copy, *autoLayoutBtn, *bpBtn, *zoom, *minimapBtn, *collapse;
    QComboBox *projectCombo = nullptr;
    QPushButton *newProjectBtn = nullptr, *editProjectMetaBtn = nullptr, *addFlowBtn = nullptr,
                *saveLibBtn = nullptr, *runSuiteBtn = nullptr, *delLibBtn = nullptr;
    QSplitter *leftSplitter = nullptr;
    QListWidget *libraryList = nullptr;
    QWidget *palettePanel, *inspector, *logPanel;
    Palette *palette;
    QLineEdit *search;
    QSplitter *editor, *vertical;
    QTabWidget *tabs, *logTabs;
    QScrollArea *parameters;
    QPlainTextEdit *result;
    QStandardItemModel *logs, *variables;
    QTableView *logView, *variableView;
    QTableWidget *initVarsTable;
    bool syncingInitVars = false;
    QString displayedRun;
    WorkflowLogEntry lastLog;
    bool hasLastLog = false;
    QStringList suiteQueue;
    int suiteCurrentIdx = -1, suitePassCount = 0, suiteFailCount = 0;
    bool runningSuite = false;
    QVector<int> editorSizes{242, 620, 296}, verticalSizes{540, 200};
    qint64 historyEstimate = 0;
    int historyCount = 0;

    explicit Impl(WorkflowPage *owner)
        : q(owner), runner(new WorkflowRunner(owner)), model(new WorkflowGraphModel(owner)),
          scene(new BasicGraphicsScene(*model, owner)), view(new View(scene, model, &dark, runner)) {}

    void layout();
    void wire();
    void form();
    void runtime();
    void records();
    void variableRows();
    void syncInitVarsTable();
    void commitInitVarsTable();
    void refreshLibraryList();
    void refreshProjectSelector();
    void startNextSuiteWorkflow();
    QStringList collectKnownVariableExpressions() const;
    void updateDocumentUi();
    void filter();
    void reveal(const QString &);

    void message(const QString &text) {
        issue->setText(text);
        issue->setVisible(!text.isEmpty());
    }
    SecretSamples secrets() const {
        SecretSamples values;
        int remaining=65536;
        collectSecrets(runner->variables(), values, {}, &remaining);
        collectSecrets(model->document().toJson(), values, {}, &remaining);
        for (const auto &n : model->document().nodes)
            collectSecrets(runner->result(n.id).output, values, {}, &remaining);
        return values;
    }
    void mutate(const QString &text, std::function<void()> before, std::function<void()> after,
                qint64 bytes = 0) {
        if (runner->active())
            return;
        if (!bytes)
            bytes = QJsonDocument(model->document().toJson()).toJson(QJsonDocument::Compact).size() * 2;
        if (bytes > HistoryBytes) {
            scene->undoStack().clear();
            historyEstimate = 0;
            after();
            message(QStringLiteral("本次修改超过撤销容量，已清理历史；可先保存文件保留版本。"));
            return;
        }
        if (historyEstimate + bytes > HistoryBytes) {
            scene->undoStack().clear();
            historyEstimate = 0;
        }
        historyEstimate += bytes;
        scene->undoStack().push(new EditCommand(text, std::move(before), std::move(after)));
    }
    void setParameter(QString key, QJsonValue value, QString id = {}) {
        if (id.isEmpty())
            id = selected;
        auto *n = model->node(model->graphId(id));
        if (!n || runner->active())
            return;
        auto before = *n, after = before;
        if (value.isUndefined())
            after.parameters.remove(key);
        else
            after.parameters[key] = value;
        if (before.parameters == after.parameters)
            return;
        mutate(
            QStringLiteral("修改参数"),
            [this, before] { model->updateNode(before.id, before.title, before.parameters); },
            [this, after] { model->updateNode(after.id, after.title, after.parameters); },
            QJsonDocument(before.parameters).toJson(QJsonDocument::Compact).size() +
                QJsonDocument(after.parameters).toJson(QJsonDocument::Compact).size());
    }
};

WorkflowPage::WorkflowPage(QWidget *parent) : QWidget(parent), d(std::make_unique<Impl>(this)) {
    setObjectName("workflowPage");
    setFont(design::font(12));
    setMinimumSize(620, 440);
    d->layout();
    d->wire();
    setDarkTheme(true);
    auto doc = WorkflowDocument::templateDocument("login");
    doc.description = QStringLiteral("获取凭据，建立消息订阅，验证设备响应。");
    for (int i = 0; i < doc.nodes.size(); ++i)
        doc.nodes[i].position = i < 4 ? QPointF(i ? 210 + (i - 1) * 280 : 36, i ? 96 : 124)
                                      : QPointF(i == 7 ? 36 : 210 + (6 - i) * 280, i == 7 ? 364 : 336);
    setDocument(doc);
    d->saved = {};
    refreshProjectContext(false);
    d->updateDocumentUi();
}

WorkflowPage::~WorkflowPage() {
    QSettings settings;
    settings.setValue("workflow/editorSizes", d->editor->saveState());
    settings.setValue("workflow/verticalSizes", d->vertical->saveState());
    settings.setValue("workflow/logCollapsed", d->logTabs->isHidden());
    d->runner->stop();
    for (auto *child : findChildren<QObject *>())
        QObject::disconnect(child, nullptr, this, nullptr);
    delete d->view;
    delete d->scene;
    delete d->runner;
}

WorkflowRunner *WorkflowPage::runner() const { return d->runner; }
WorkflowDocument WorkflowPage::document() const { return d->model->document(); }
WorkflowGraphModel *WorkflowPage::graphModel() const { return d->model; }
BasicGraphicsScene *WorkflowPage::graphScene() const { return d->scene; }
GraphicsView *WorkflowPage::graphView() const { return d->view; }
QString WorkflowPage::selectedNodeId() const { return d->selected; }
QString WorkflowPage::currentWorkflowFilePath() const { return d->path; }
bool WorkflowPage::isDirty() const { return document().toJson() != d->saved; }

void WorkflowPage::setSessionProvider(std::function<SessionController *()> p) {
    d->runner->setSessionProvider(std::move(p));
}
void WorkflowPage::setNamedSessionProvider(std::function<SessionController *(const QString &)> p) {
    d->runner->setNamedSessionProvider(std::move(p));
}
void WorkflowPage::setNamedSessionsListingProvider(std::function<QStringList()> p) {
    d->runner->setNamedSessionsListingProvider(std::move(p));
}
void WorkflowPage::setProfilesProvider(std::function<QVector<ConnectionConfig>()> p) {
    d->profiles = p;
    d->runner->setProfilesProvider(std::move(p));
    d->form();
}
void WorkflowPage::setRunPreparation(std::function<bool(const WorkflowDocument &, QString *)> p) {
    d->prepare = std::move(p);
}
void WorkflowPage::setProjectSwitchCallback(std::function<bool(const QString &projectId)> cb) {
    d->projectSwitchCallback = std::move(cb);
}
void WorkflowPage::setNewProjectCallback(std::function<void()> cb) {
    d->newProjectCallback = std::move(cb);
}

void WorkflowPage::refreshProjectContext(bool loadProjectActiveFlow) {
    d->refreshProjectSelector();
    if (loadProjectActiveFlow && !d->runner->active()) {
        const auto proj = activeWorkspaceProject();
        const auto savedFlows = listSavedWorkflows();
        QString targetPath;
        if (!proj.activeWorkflowFile.isEmpty()) {
            const QString candidate = QDir(workflowLibraryDirectory()).filePath(proj.activeWorkflowFile);
            if (QFileInfo::exists(candidate))
                targetPath = candidate;
        }
        if (targetPath.isEmpty() && !savedFlows.isEmpty())
            targetPath = savedFlows.first().path;

        if (!targetPath.isEmpty()) {
            QString why;
            loadFile(targetPath, &why);
        } else {
            auto blankDoc = WorkflowDocument::templateDocument("blank");
            setDocument(blankDoc);
            d->path.clear();
            d->saved = blankDoc.toJson();
            d->message(QStringLiteral("已切换至工程「%1」，可点击“+ 流程”或“模板”向工程添加测试流程。").arg(proj.name));
        }
    }
    d->refreshLibraryList();
    d->updateDocumentUi();
}

bool WorkflowPage::addWorkflowFromTemplateToProject(const QString &templateKey, const QString &customName,
                                                    QString *savedPath, QString *error) {
    if (d->runner->active()) {
        if (error) *error = QStringLiteral("运行中不能新增工程流程。");
        return false;
    }
    if (!d->path.isEmpty() && isDirty()) {
        QString ignoreErr;
        saveFile(d->path, &ignoreErr);
    }
    auto doc = WorkflowDocument::templateDocument(templateKey);
    if (templateKey == "login") {
        doc.description = QStringLiteral("获取凭据，建立消息订阅，验证设备响应。");
        for (int i = 0; i < doc.nodes.size(); ++i)
            doc.nodes[i].position = i < 4 ? QPointF(i ? 210 + (i - 1) * 280 : 36, i ? 96 : 124)
                                          : QPointF(i == 7 ? 36 : 210 + (6 - i) * 280, i == 7 ? 364 : 336);
    } else if (templateKey == "udp") {
        doc.description = QStringLiteral("使用明确连接资源，发送指令并校验响应。");
    }
    if (!customName.trimmed().isEmpty())
        doc.name = customName.trimmed();

    QString baseName = doc.name.trimmed();
    static const QRegularExpression unsafeChars(QStringLiteral("[\\\\/:*?\"<>|]+"));
    baseName.replace(unsafeChars, QStringLiteral("_"));
    if (baseName.isEmpty()) baseName = QStringLiteral("workflow");

    const QDir libDir(workflowLibraryDirectory());
    QDir().mkpath(libDir.absolutePath());
    QString target = libDir.filePath(baseName + QStringLiteral(".pbflow.json"));
    int suffix = 2;
    while (QFileInfo::exists(target)) {
        target = libDir.filePath(QStringLiteral("%1_%2.pbflow.json").arg(baseName).arg(suffix++));
    }

    if (!setDocument(doc, error))
        return false;
    if (!saveFile(target, error))
        return false;

    auto proj = activeWorkspaceProject();
    proj.activeWorkflowFile = QFileInfo(target).fileName();
    updateWorkspaceProjectMeta(proj, nullptr);

    d->refreshLibraryList();
    d->message(QStringLiteral("已向工程「%1」新增流程：%2").arg(proj.name, QFileInfo(target).fileName()));
    if (savedPath) *savedPath = target;
    return true;
}

QStringList WorkflowPage::Impl::collectKnownVariableExpressions() const {
    QStringList items;
    auto addUnique = [&](const QString &s) {
        if (!s.isEmpty() && !items.contains(s))
            items.append(s);
    };
    const auto projVars = activeWorkspaceProject().projectVariables;
    for (auto it = projVars.constBegin(); it != projVars.constEnd(); ++it)
        addUnique(QStringLiteral("${%1}").arg(it.key()));
    const auto doc = model->document();
    for (auto it = doc.initialVariables.constBegin(); it != doc.initialVariables.constEnd(); ++it)
        addUnique(QStringLiteral("${%1}").arg(it.key()));
    const auto live = runner->variables();
    for (auto it = live.constBegin(); it != live.constEnd(); ++it)
        addUnique(QStringLiteral("${%1}").arg(it.key()));

    for (const auto &n : doc.nodes) {
        const auto &p = n.parameters;
        if (n.type == "http") {
            const QString out = p.value("output").toString("httpResponse");
            addUnique(QStringLiteral("${%1.status}").arg(out));
            addUnique(QStringLiteral("${%1.body}").arg(out));
            addUnique(QStringLiteral("${%1.bodyText}").arg(out));
        } else if (n.type == "sendWait" || n.type == "wait") {
            const QString out = p.value("output").toString("message");
            addUnique(QStringLiteral("${%1.hex}").arg(out));
            addUnique(QStringLiteral("${%1.text}").arg(out));
            addUnique(QStringLiteral("${%1.textGbk}").arg(out));
            addUnique(QStringLiteral("${%1.length}").arg(out));
        } else if (n.type == "extract" || n.type == "variable") {
            const QString v = p.value("variable").toString();
            if (!v.isEmpty()) addUnique(QStringLiteral("${%1}").arg(v));
        } else if (n.type == "binaryUnpack") {
            for (const auto &f : p.value("fields").toArray()) {
                const QString fname = f.toObject().value("name").toString();
                if (!fname.isEmpty()) addUnique(QStringLiteral("${%1}").arg(fname));
            }
        } else if (n.type == "regexExtract") {
            for (const auto &part : p.value("variables").toString().split(',', Qt::SkipEmptyParts)) {
                const QString v = part.trimmed();
                if (!v.isEmpty()) addUnique(QStringLiteral("${%1}").arg(v));
            }
        } else if (n.type == "transform") {
            for (const auto &rawLine : p.value("assignments").toString().split('\n', Qt::SkipEmptyParts)) {
                const int eq = rawLine.indexOf('=');
                if (eq > 0) {
                    const QString v = rawLine.left(eq).trimmed();
                    if (!v.isEmpty() && !v.startsWith('#')) addUnique(QStringLiteral("${%1}").arg(v));
                }
            }
        } else if (n.type == "loop") {
            addUnique(QStringLiteral("${loop.iteration}"));
            addUnique(QStringLiteral("${loop.index}"));
        } else if (n.type == "forEach") {
            addUnique(QStringLiteral("${%1}").arg(p.value("itemVariable").toString("item")));
            addUnique(QStringLiteral("${%1}").arg(p.value("indexVariable").toString("index")));
        }
    }
    return items;
}

void WorkflowPage::Impl::layout() {
    auto *root = new QVBoxLayout(q);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *heading = new QWidget;
    heading->setObjectName("workflowHeading");
    auto *row = new QHBoxLayout(heading);
    row->setContentsMargins(22, 13, 22, 13);
    auto *words = new QVBoxLayout;
    eyebrow = new QLabel("AUTOMATION / WORKFLOW STUDIO 2.0");
    eyebrow->setObjectName("workflowEyebrow");
    eyebrow->setFont(design::font(11));
    words->addWidget(eyebrow);
    auto *titleRow = new QHBoxLayout;
    title = new QLineEdit;
    title->setObjectName("workflowTitle");
    title->setAccessibleName(QStringLiteral("流程名称"));
    title->setFont(design::font(21, false, true));
    title->setMaxLength(256);
    saveState = new QLabel(QStringLiteral("草稿"));
    saveState->setObjectName("workflowSaveState");
    titleRow->addWidget(title);
    titleRow->addWidget(saveState);
    titleRow->addStretch();
    words->addLayout(titleRow);
    description = new QLabel(QStringLiteral("组合步骤，验证设备响应；只有显式运行才执行通信。"));
    description->setObjectName("workflowDescription");
    description->setTextFormat(Qt::PlainText);
    description->setFont(design::font(11));
    description->setWordWrap(true);
    words->addWidget(description);
    row->addLayout(words, 1);
    templates = button(QStringLiteral("模板中心"), "workflowTemplates");
    save = button(QStringLiteral("保存"), "workflowSave");
    run = button(QStringLiteral("运行"), "workflowRun");
    run->setProperty("primary", true);
    for (auto *b : {templates, save, run})
        row->addWidget(b);
    root->addWidget(heading);

    auto *toolbar = new QWidget;
    toolbar->setObjectName("workflowToolbar");
    auto *tools = new QHBoxLayout(toolbar);
    tools->setContentsMargins(20, 4, 20, 4);
    tools->setSpacing(5);
    toolbar->setMinimumHeight(42);
    auto *paletteToggle = button(QStringLiteral("工程/节点"), "workflowPaletteToggle");
    auto *inspectToggle = button(QStringLiteral("参数"), "workflowInspectorToggle");
    undo = button(QStringLiteral("撤销"), "workflowUndo");
    redo = button(QStringLiteral("重做"), "workflowRedo");
    copy = button(QStringLiteral("复制"), "workflowDuplicate");
    remove = button(QStringLiteral("删除"), "workflowDelete");
    autoLayoutBtn = button(QStringLiteral("自动排版"), "workflowAutoLayout");
    bpBtn = button(QStringLiteral("断点"), "workflowToggleBreakpoint");
    auto *validate = button(QStringLiteral("检查流程"), "workflowValidate");
    open = button(QStringLiteral("导入"), "workflowImport");
    exportFile = button(QStringLiteral("导出"), "workflowExport");
    for (auto *b : {paletteToggle, undo, redo, copy, remove, autoLayoutBtn, bpBtn, validate, open, exportFile}) {
        b->setProperty("quiet", true);
        b->setToolTip(b->text());
        if (b == undo || b == redo || b == copy || b == remove || b == open || b == exportFile) {
            b->setText({});
            b->setFixedWidth(32);
        }
        tools->addWidget(b);
        if (b == paletteToggle || b == remove || b == bpBtn) {
            auto *divider = new QFrame;
            divider->setProperty("divider", true);
            divider->setFixedSize(1, 18);
            tools->addWidget(divider);
        }
    }
    bpBtn->setToolTip(QStringLiteral("切换选中节点断点 (F9)"));
    autoLayoutBtn->setToolTip(QStringLiteral("按执行拓扑自动整齐排列节点"));
    tools->addStretch();
    resource = new QLabel(QStringLiteral("未绑定资源"));
    resource->setObjectName("workflowResource");
    resource->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    resource->setMinimumWidth(70);
    tools->addWidget(resource, 1, Qt::AlignRight);
    inspectToggle->setProperty("quiet", true);
    tools->addWidget(inspectToggle);
    root->addWidget(toolbar);

    issue = new QLabel;
    issue->setObjectName("workflowIssue");
    issue->setWordWrap(true);
    issue->setContentsMargins(16, 7, 16, 7);
    issue->setAccessibleName(QStringLiteral("流程问题"));
    issue->hide();
    root->addWidget(issue);

    vertical = new QSplitter(Qt::Vertical);
    vertical->setObjectName("workflowVerticalSplitter");
    vertical->setChildrenCollapsible(false);
    vertical->setHandleWidth(3);
    editor = new QSplitter;
    editor->setObjectName("workflowEditorSplitter");
    editor->setHandleWidth(1);

    // Left panel: Unified [联调工程目录 (Top) + 步骤节点库 (Bottom)]
    palettePanel = new QWidget;
    palettePanel->setObjectName("workflowPalettePanel");
    palettePanel->setMinimumWidth(210);
    auto *left = new QVBoxLayout(palettePanel);
    left->setContentsMargins(10, 10, 10, 8);
    left->setSpacing(6);

    leftSplitter = new QSplitter(Qt::Vertical);
    leftSplitter->setObjectName("workflowLeftSplitter");
    leftSplitter->setChildrenCollapsible(false);
    leftSplitter->setHandleWidth(4);

    // Top section: Project Explorer & Multi-Workflow Suite Manager
    auto *projectBox = new QWidget;
    projectBox->setObjectName("workflowProjectBox");
    auto *projLayout = new QVBoxLayout(projectBox);
    projLayout->setContentsMargins(0, 0, 0, 4);
    projLayout->setSpacing(6);

    auto *projHead = new QHBoxLayout;
    projHead->setSpacing(4);
    auto *projTitle = new QLabel(QStringLiteral("联调工程"));
    projTitle->setObjectName("workflowProjectTitle");
    newProjectBtn = button(QStringLiteral("+ 新建"), "workflowNewProjectBtn");
    newProjectBtn->setProperty("quiet", true);
    newProjectBtn->setMinimumHeight(24);
    newProjectBtn->setMinimumWidth(0);
    newProjectBtn->setToolTip(QStringLiteral("从工业协议蓝图新建独立联调工程"));
    editProjectMetaBtn = button(QStringLiteral("变量"), "workflowEditProjectMetaBtn");
    editProjectMetaBtn->setProperty("quiet", true);
    editProjectMetaBtn->setMinimumHeight(24);
    editProjectMetaBtn->setMinimumWidth(0);
    editProjectMetaBtn->setToolTip(QStringLiteral("编辑当前工程名称、说明与公共环境变量"));
    projHead->addWidget(projTitle);
    projHead->addStretch();
    projHead->addWidget(editProjectMetaBtn);
    projHead->addWidget(newProjectBtn);
    projLayout->addLayout(projHead);

    projectCombo = new QComboBox;
    projectCombo->setObjectName("workflowProjectCombo");
    projectCombo->setAccessibleName(QStringLiteral("当前联调工程"));
    projectCombo->setToolTip(QStringLiteral("切换联调工程（同步切换工作台连接方案、快捷指令与工程流程）"));
    projLayout->addWidget(projectCombo);

    projectSummaryLabel = new QLabel;
    projectSummaryLabel->setObjectName("workflowProjectSummary");
    projectSummaryLabel->setProperty("muted", true);
    projectSummaryLabel->setWordWrap(true);
    projLayout->addWidget(projectSummaryLabel);

    auto *libActions = new QHBoxLayout;
    libActions->setSpacing(4);
    addFlowBtn = button(QStringLiteral("+流程"), "workflowAddFlowToProject");
    addFlowBtn->setToolTip(QStringLiteral("从模板向当前工程新增一条工作流"));
    saveLibBtn = button(QStringLiteral("存入"), "workflowSaveToLibrary");
    saveLibBtn->setToolTip(QStringLiteral("将当前画布工作流保存到本工程目录"));
    runSuiteBtn = button(QStringLiteral("套件"), "workflowRunProjectSuite");
    runSuiteBtn->setToolTip(QStringLiteral("按顺序批量运行本工程内全部工作流"));
    delLibBtn = button(QStringLiteral("删"), "workflowDeleteFromLibrary");
    delLibBtn->setToolTip(QStringLiteral("从当前工程删除选中的工作流"));
    for (auto *b : {addFlowBtn, saveLibBtn, runSuiteBtn, delLibBtn}) {
        b->setMinimumHeight(26);
        b->setMinimumWidth(0);
        b->setStyleSheet(QStringLiteral("padding:3px 6px;"));
        libActions->addWidget(b);
    }
    projLayout->addLayout(libActions);

    libraryList = new QListWidget;
    libraryList->setObjectName("workflowLibraryList");
    libraryList->setAccessibleName(QStringLiteral("当前工程工作流列表"));
    libraryList->setMinimumHeight(86);
    projLayout->addWidget(libraryList, 1);
    leftSplitter->addWidget(projectBox);

    // Bottom section: Step Node Palette (always visible for drag & drop)
    auto *nodesPage = new QWidget;
    auto *nodesLayout = new QVBoxLayout(nodesPage);
    nodesLayout->setContentsMargins(0, 4, 0, 0);
    nodesLayout->setSpacing(6);
    auto *libraryTitle = new QLabel(QStringLiteral("步骤节点"));
    libraryTitle->setObjectName("workflowLibraryTitle");
    auto *libraryHint = new QLabel(QStringLiteral("拖入画布"));
    libraryHint->setProperty("muted", true);
    auto *libraryHeading = new QHBoxLayout;
    libraryHeading->addWidget(libraryTitle);
    libraryHeading->addStretch();
    libraryHeading->addWidget(libraryHint);
    nodesLayout->addLayout(libraryHeading);

    search = new QLineEdit;
    search->setObjectName("workflowNodeSearch");
    search->setPlaceholderText(QStringLiteral("搜索节点 / 协议"));
    search->setAccessibleName(QStringLiteral("搜索节点"));
    nodesLayout->addWidget(search);

    paletteEmpty = new QLabel(QStringLiteral("没有匹配的节点\n试试协议名或步骤名称"));
    paletteEmpty->setObjectName("workflowPaletteEmpty");
    paletteEmpty->setProperty("muted", true);
    paletteEmpty->setWordWrap(true);
    paletteEmpty->hide();
    nodesLayout->addWidget(paletteEmpty);

    palette = new Palette;
    palette->setObjectName("workflowPalette");
    palette->setHeaderHidden(true);
    palette->setIndentation(0);
    palette->setRootIsDecorated(false);
    palette->setDragEnabled(true);
    palette->setSelectionMode(QAbstractItemView::SingleSelection);
    palette->setAccessibleName(QStringLiteral("节点库：双击或回车添加，拖入画布"));
    palette->setItemDelegate(new PaletteDelegate(&dark, palette));
    palette->setMouseTracking(true);
    palette->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    nodesLayout->addWidget(palette, 1);

    auto *hint = new QLabel(QStringLiteral("从出口拖至入口连接 · 右键节点设断点/试跑"));
    hint->setFont(design::font(11));
    hint->setProperty("muted", true);
    hint->setWordWrap(true);
    nodesLayout->addWidget(hint);

    QMap<QString, QTreeWidgetItem *> groups;
    for (const auto &def : workflowNodeDefinitions()) {
        auto *group = groups.value(def.group);
        if (!group) {
            group = new QTreeWidgetItem(palette, {def.group});
            group->setFlags(Qt::ItemIsEnabled);
            group->setFont(0, design::font(11));
            groups.insert(def.group, group);
        }
        auto *item = new QTreeWidgetItem(group, {def.name});
        item->setData(0, Qt::UserRole, def.type);
        item->setData(0, Qt::UserRole + 1, def.name + " " + def.protocol);
        item->setToolTip(0, def.description + QStringLiteral("；双击或拖入画布"));
        item->setSizeHint(0, {160, 32});
    }
    palette->expandAll();
    leftSplitter->addWidget(nodesPage);
    leftSplitter->setStretchFactor(0, 2);
    leftSplitter->setStretchFactor(1, 3);
    leftSplitter->setSizes({220, 340});

    left->addWidget(leftSplitter, 1);
    editor->addWidget(palettePanel);

    connect(projectCombo, &QComboBox::activated, q, [this](int idx) {
        if (idx < 0 || runner->active()) {
            refreshProjectSelector();
            return;
        }
        const QString targetId = projectCombo->itemData(idx).toString();
        if (targetId.isEmpty() || targetId == activeWorkspaceProjectId())
            return;
        if (projectSwitchCallback) {
            if (!projectSwitchCallback(targetId))
                refreshProjectSelector();
        } else {
            if (!path.isEmpty() && q->isDirty()) {
                QString ignore;
                q->saveFile(path, &ignore);
            }
            if (setActiveWorkspaceProject(targetId))
                q->refreshProjectContext(true);
            else
                refreshProjectSelector();
        }
    });
    connect(newProjectBtn, &QPushButton::clicked, q, [this] {
        if (runner->active()) return;
        if (newProjectCallback) {
            newProjectCallback();
            return;
        }
        QString why;
        auto created = projectUi::showNewProjectWizard(q, &why);
        if (!created) return;
        if (projectSwitchCallback)
            projectSwitchCallback(created->id);
        else if (setActiveWorkspaceProject(created->id))
            q->refreshProjectContext(true);
    });
    connect(editProjectMetaBtn, &QPushButton::clicked, q, [this] {
        auto proj = activeWorkspaceProject();
        if (projectUi::showEditProjectMetaDialog(q, &proj)) {
            refreshProjectSelector();
            refreshLibraryList();
            form();
            updateDocumentUi();
            message(QStringLiteral("已更新工程「%1」公共环境变量，本工程内所有流程均可直接引用。").arg(proj.name));
        }
    });
    connect(addFlowBtn, &QPushButton::clicked, q, &WorkflowPage::showTemplates);
    connect(saveLibBtn, &QPushButton::clicked, q, [this] {
        QString savedPath, why;
        if (q->saveToLibrary(&savedPath, &why)) {
            auto proj = activeWorkspaceProject();
            proj.activeWorkflowFile = QFileInfo(savedPath).fileName();
            updateWorkspaceProjectMeta(proj, nullptr);
            refreshLibraryList();
            message(QStringLiteral("已存入当前工程「%1」：%2").arg(proj.name, QFileInfo(savedPath).fileName()));
        } else if (!why.isEmpty()) {
            message(why);
        }
    });
    connect(runSuiteBtn, &QPushButton::clicked, q, &WorkflowPage::runProjectSuite);
    auto loadSelectedLibraryItem = [this](QListWidgetItem *item) {
        if (runner->active() || !item) return;
        const QString filePath = item->data(Qt::UserRole).toString();
        if (filePath.isEmpty() || QFileInfo(filePath).canonicalFilePath() == QFileInfo(path).canonicalFilePath())
            return;
        if (!path.isEmpty() && q->isDirty()) {
            QString ignoreErr;
            q->saveFile(path, &ignoreErr);
        } else if (path.isEmpty() && q->isDirty()) {
            if (!q->confirmLeave()) return;
        }
        QString why;
        if (!q->loadFile(filePath, &why)) {
            message(why);
            return;
        }
        auto proj = activeWorkspaceProject();
        proj.activeWorkflowFile = QFileInfo(filePath).fileName();
        updateWorkspaceProjectMeta(proj, nullptr);
        refreshLibraryList();
    };
    connect(libraryList, &QListWidget::itemClicked, q, loadSelectedLibraryItem);
    connect(libraryList, &QListWidget::itemActivated, q, loadSelectedLibraryItem);
    connect(delLibBtn, &QPushButton::clicked, q, [this] {
        if (runner->active()) return;
        auto *item = libraryList->currentItem();
        if (!item) return;
        const QString filePath = item->data(Qt::UserRole).toString();
        if (!filePath.isEmpty() && QFile::remove(filePath)) {
            if (QFileInfo(path).canonicalFilePath() == QFileInfo(filePath).canonicalFilePath() || path == filePath)
                path.clear();
            refreshLibraryList();
            updateDocumentUi();
        }
    });

    // Middle Canvas
    auto *canvas = new QWidget;
    canvas->setMinimumWidth(260);
    auto *middle = new QVBoxLayout(canvas);
    middle->setContentsMargins(0, 0, 0, 0);
    middle->setSpacing(0);
    auto *canvasHeader = new QWidget;
    canvasHeader->setObjectName("workflowCanvasHeader");
    auto *canvasHeading = new QHBoxLayout(canvasHeader);
    canvasHeading->setContentsMargins(18, 8, 18, 8);
    canvasTitle = new QLabel(QStringLiteral("主流程"));
    canvasTitle->setProperty("muted", true);
    auto *canvasHint = new QLabel(QStringLiteral("拖动节点 · F9 断点 · F10 单步 · 右键试跑节点"));
    canvasHint->setProperty("muted", true);
    canvasHeading->addWidget(canvasTitle);
    canvasHeading->addStretch();
    canvasHeading->addWidget(canvasHint);
    middle->addWidget(canvasHeader);

    scene->setNodeGeometry(std::make_unique<Geometry>(*model));
    scene->setNodePainter(std::make_unique<NodePainter>(&dark, runner));
    scene->setConnectionPainter(std::make_unique<EdgePainter>(&dark, runner));
    view->setObjectName("workflowCanvas");
    middle->addWidget(view, 1);

    auto *camera = new QHBoxLayout;
    camera->setContentsMargins(12, 5, 12, 5);
    auto *note = new QLabel(QStringLiteral("编辑不会连接设备或发送数据"));
    note->setFont(design::font(10));
    camera->addWidget(note, 1);
    auto *minus = button("−", "workflowZoomOut");
    zoom = button("100%", "workflowZoomReset");
    auto *plus = button("+", "workflowZoomIn");
    auto *fit = button(QStringLiteral("概览"), "workflowFit");
    minimapBtn = button(QStringLiteral("小地图"), "workflowMinimapToggle");
    minimapBtn->setCheckable(true);
    minimapBtn->setChecked(QSettings().value("workflow/minimap", true).toBool());
    view->showMinimap = minimapBtn->isChecked();
    for (auto *b : {minus, zoom, plus, fit, minimapBtn}) {
        b->setMinimumWidth(0);
        camera->addWidget(b);
    }
    connect(minimapBtn, &QPushButton::toggled, q, [this](bool on) {
        view->showMinimap = on;
        QSettings().setValue("workflow/minimap", on);
        view->viewport()->update();
    });
    middle->addLayout(camera);
    editor->addWidget(canvas);

    // Right Inspector
    inspector = new QWidget;
    inspector->setObjectName("workflowInspector");
    inspector->setMinimumWidth(245);
    auto *right = new QVBoxLayout(inspector);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    auto *inspectorCaption = new QWidget;
    auto *captionRow = new QHBoxLayout(inspectorCaption);
    captionRow->setContentsMargins(18, 12, 12, 8);
    auto *inspectorLabel = new QLabel(QStringLiteral("节点详情"));
    inspectorLabel->setObjectName("workflowInspectorLabel");
    auto *inspectorClose = button(QStringLiteral("×"), "workflowInspectorClose");
    inspectorClose->setProperty("quiet", true);
    inspectorClose->setFixedWidth(28);
    inspectorClose->setAccessibleName(QStringLiteral("收起节点详情"));
    captionRow->addWidget(inspectorLabel);
    captionRow->addStretch();
    captionRow->addWidget(inspectorClose);
    right->addWidget(inspectorCaption);

    auto *identity = new QWidget;
    identity->setObjectName("workflowNodeIdentity");
    auto *identityRow = new QHBoxLayout(identity);
    identityRow->setContentsMargins(18, 12, 18, 12);
    inspectorIcon = new QLabel;
    inspectorIcon->setFixedSize(34, 34);
    inspectorIcon->setObjectName("workflowInspectorIcon");
    auto *identityWords = new QVBoxLayout;
    identityWords->setSpacing(5);
    inspectorHead = new QLabel(QStringLiteral("节点详情"));
    inspectorHead->setObjectName("workflowInspectorHeading");
    inspectorHead->setWordWrap(true);
    inspectorHead->setTextFormat(Qt::PlainText);
    inspectorMeta = new QLabel;
    inspectorMeta->setObjectName("workflowInspectorMeta");
    inspectorMeta->setProperty("muted", true);
    identityWords->addWidget(inspectorHead);
    identityWords->addWidget(inspectorMeta);
    identityRow->addWidget(inspectorIcon);
    identityRow->addLayout(identityWords, 1);
    right->addWidget(identity);
    connect(inspectorClose, &QPushButton::clicked, q, [this] { inspector->hide(); });

    tabs = new QTabWidget;
    tabs->setObjectName("workflowInspectorTabs");
    parameters = new QScrollArea;
    parameters->setWidgetResizable(true);
    parameters->setFrameShape(QFrame::NoFrame);
    result = new QPlainTextEdit;
    result->setObjectName("workflowResult");
    result->setReadOnly(true);
    result->setFont(design::font(11, true));
    result->setAccessibleName(QStringLiteral("上次节点结果，敏感值已遮蔽"));

    auto *resultPage = new QWidget;
    auto *responseLayout = new QVBoxLayout(resultPage);
    responseLayout->setContentsMargins(14, 12, 14, 12);
    responseLayout->setSpacing(10);
    resultStatus = new QLabel(QStringLiteral("尚未执行"));
    resultStatus->setObjectName("workflowResultStatus");
    resultDetail = new QLabel;
    resultDetail->setObjectName("workflowResultDetail");
    resultDetail->setWordWrap(true);
    resultDetail->setTextFormat(Qt::PlainText);
    resultDetail->setProperty("muted", true);
    responseTabs = new QTabWidget;
    responseTabs->setObjectName("workflowResponseTabs");
    responseBody = new QPlainTextEdit;
    responseBody->setObjectName("workflowResponseBody");
    responseBody->setReadOnly(true);
    responseHeaders = new QPlainTextEdit;
    responseHeaders->setObjectName("workflowResponseHeaders");
    responseHeaders->setReadOnly(true);
    for (auto *ed : {result, responseBody, responseHeaders})
        ed->setFont(design::font(12, true));
    responseTabs->addTab(responseBody, QStringLiteral("Body"));
    responseTabs->addTab(responseHeaders, QStringLiteral("Headers"));
    responseTabs->addTab(result, QStringLiteral("完整结果"));
    responseLayout->addWidget(resultStatus);
    responseLayout->addWidget(resultDetail);
    responseLayout->addWidget(responseTabs, 1);
    auto *resultExport = button(QStringLiteral("导出已遮蔽结果…"), "workflowResultExport");
    resultExport->setProperty("quiet", true);
    responseLayout->addWidget(resultExport);

    tabs->addTab(parameters, QStringLiteral("参数"));
    tabs->addTab(resultPage, QStringLiteral("上次结果"));
    right->addWidget(tabs, 1);
    auto *inspectorFooter = new QLabel(QStringLiteral("更改仅影响下一次运行"));
    inspectorFooter->setObjectName("workflowInspectorFooter");
    inspectorFooter->setContentsMargins(18, 10, 12, 10);
    right->addWidget(inspectorFooter);
    editor->addWidget(inspector);
    editor->setStretchFactor(1, 1);
    vertical->addWidget(editor);

    // Bottom Execution, Debugger & Variables Panel
    logPanel = new QWidget;
    logPanel->setObjectName("workflowExecution");
    logPanel->setMinimumHeight(44);
    auto *bottom = new QVBoxLayout(logPanel);
    bottom->setContentsMargins(12, 4, 12, 6);
    bottom->setSpacing(2);
    auto *controls = new QHBoxLayout;
    controls->setSpacing(4);
    recordTab = button(QStringLiteral("运行记录 0"), "workflowRecordsTab");
    variableTab = button(QStringLiteral("运行变量 0"), "workflowVariablesTab");
    initVarsTab = button(QStringLiteral("初始变量 0"), "workflowInitVarsTab");
    for (auto *b : {recordTab, variableTab, initVarsTab}) {
        b->setCheckable(true);
        b->setProperty("viewTab", true);
        controls->addWidget(b);
    }
    recordTab->setChecked(true);

    status = new QLabel(QStringLiteral("尚未运行"));
    status->setObjectName("workflowRunStatus");
    status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    status->setMinimumWidth(60);
    controls->addWidget(status, 1, Qt::AlignRight | Qt::AlignVCenter);

    stepBtn = button(QStringLiteral("单步"), "workflowStepOver");
    stepBtn->setToolTip(QStringLiteral("单步执行下一节点 (F10)"));
    testNodeBtn = button(QStringLiteral("试跑节点"), "workflowTestNode");
    testNodeBtn->setToolTip(QStringLiteral("仅试跑当前选中节点（复用上次变量）"));
    pause = button(QStringLiteral("暂停后续步骤"), "workflowPause");
    stop = button(QStringLiteral("停止"), "workflowStop");
    reportBtn = button(QStringLiteral("报告"), "workflowExportReport");
    reportBtn->setToolTip(QStringLiteral("导出联调测试报告 (HTML / Markdown)"));
    collapse = button(QStringLiteral("折叠"), "workflowLogToggle");
    for (auto *b : {stepBtn, testNodeBtn, pause, stop, reportBtn, collapse}) {
        b->setProperty("quiet", true);
        controls->addWidget(b);
    }
    bottom->addLayout(controls);

    logTabs = new QTabWidget;
    logTabs->setObjectName("workflowLogTabs");
    logTabs->tabBar()->hide();
    auto selectBottomTab = [this](int index) {
        logTabs->setCurrentIndex(index);
        recordTab->setChecked(index == 0);
        variableTab->setChecked(index == 1);
        initVarsTab->setChecked(index == 2);
    };
    connect(recordTab, &QPushButton::clicked, q, [selectBottomTab] { selectBottomTab(0); });
    connect(variableTab, &QPushButton::clicked, q, [selectBottomTab] { selectBottomTab(1); });
    connect(initVarsTab, &QPushButton::clicked, q, [selectBottomTab] { selectBottomTab(2); });
    connect(logTabs, &QTabWidget::currentChanged, q, [this](int index) {
        recordTab->setChecked(index == 0);
        variableTab->setChecked(index == 1);
        initVarsTab->setChecked(index == 2);
    });

    logs = new QStandardItemModel(0, 5, q);
    logs->setHorizontalHeaderLabels({QStringLiteral("时间"), QStringLiteral("节点"), QStringLiteral("状态"),
                                     QStringLiteral("详情"), QStringLiteral("耗时")});
    variables = new QStandardItemModel(0, 3, q);
    variables->setHorizontalHeaderLabels(
        {QStringLiteral("变量"), QStringLiteral("类型"), QStringLiteral("值（暂停时双击可热修改 · 敏感字段已遮蔽）")});
    auto setupTable = [this](QStandardItemModel *tblModel, const QString &name) {
        auto *v = new EmptyTable(&dark,
            name == "workflowLogs" ? QStringLiteral("运行后，在这里查看每一步的结果与耗时。")
                                   : QStringLiteral("运行后，在这里查看或断点热修改变量值。"),
            QStringLiteral("支持 F9 节点断点、F10 单步执行与单节点试跑。"));
        v->setObjectName(name);
        v->setModel(tblModel);
        v->setEditTriggers(QAbstractItemView::NoEditTriggers);
        v->setSelectionBehavior(QAbstractItemView::SelectRows);
        v->setSelectionMode(QAbstractItemView::SingleSelection);
        v->verticalHeader()->hide();
        v->verticalHeader()->setDefaultSectionSize(32);
        v->horizontalHeader()->setStretchLastSection(false);
        v->setAlternatingRowColors(false);
        v->setFont(design::font(11, true));
        return v;
    };
    logView = setupTable(logs, "workflowLogs");
    variableView = setupTable(variables, "workflowVariables");
    logView->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    for (auto p : QList<QPair<int, int>>{{0, 85}, {1, 140}, {2, 90}, {4, 75}})
        logView->setColumnWidth(p.first, p.second);
    variableView->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    variableView->setColumnWidth(0, 160);
    variableView->setColumnWidth(1, 85);

    // Tab 2: Structured Initial Variables Editor
    auto *initVarsPage = new QWidget;
    initVarsPage->setObjectName("workflowInitVarsPage");
    auto *ivLayout = new QVBoxLayout(initVarsPage);
    ivLayout->setContentsMargins(6, 4, 6, 4);
    ivLayout->setSpacing(6);
    auto *ivBar = new QHBoxLayout;
    auto *ivHint = new QLabel(QStringLiteral("流程全局入参（如 deviceIp、slaveId、apiBase），在节点中通过 ${变量名} 引用："));
    ivHint->setProperty("muted", true);
    auto *addInitVar = button(QStringLiteral("+ 新增入参"), "workflowAddInitVar");
    auto *delInitVar = button(QStringLiteral("删除选中"), "workflowRemoveInitVar");
    addInitVar->setMinimumHeight(26);
    delInitVar->setMinimumHeight(26);
    ivBar->addWidget(ivHint, 1);
    ivBar->addWidget(addInitVar);
    ivBar->addWidget(delInitVar);
    ivLayout->addLayout(ivBar);

    initVarsTable = new QTableWidget(0, 3);
    initVarsTable->setObjectName("workflowInitVarsTable");
    initVarsTable->setHorizontalHeaderLabels({QStringLiteral("变量名"), QStringLiteral("类型 (string/number/bool/json)"), QStringLiteral("初始值")});
    initVarsTable->verticalHeader()->hide();
    initVarsTable->verticalHeader()->setDefaultSectionSize(30);
    initVarsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    initVarsTable->setColumnWidth(0, 170);
    initVarsTable->setColumnWidth(1, 190);
    initVarsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    ivLayout->addWidget(initVarsTable, 1);

    connect(addInitVar, &QPushButton::clicked, q, [this] {
        if (runner->active()) return;
        syncingInitVars = true;
        const int r = initVarsTable->rowCount();
        initVarsTable->insertRow(r);
        initVarsTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("param%1").arg(r + 1)));
        initVarsTable->setItem(r, 1, new QTableWidgetItem(QStringLiteral("string")));
        initVarsTable->setItem(r, 2, new QTableWidgetItem(QStringLiteral("")));
        syncingInitVars = false;
        commitInitVarsTable();
    });
    connect(delInitVar, &QPushButton::clicked, q, [this] {
        if (runner->active()) return;
        const int r = initVarsTable->currentRow();
        if (r < 0) return;
        syncingInitVars = true;
        initVarsTable->removeRow(r);
        syncingInitVars = false;
        commitInitVarsTable();
    });
    connect(initVarsTable, &QTableWidget::cellChanged, q, [this](int, int) {
        if (!syncingInitVars && !runner->active())
            commitInitVarsTable();
    });

    logTabs->addTab(logView, QStringLiteral("运行记录"));
    logTabs->addTab(variableView, QStringLiteral("运行变量"));
    logTabs->addTab(initVarsPage, QStringLiteral("初始变量"));
    bottom->addWidget(logTabs, 1);
    vertical->addWidget(logPanel);
    vertical->setStretchFactor(0, 1);
    root->addWidget(vertical, 1);

    graphInfo = new QLabel;
    graphInfo->setObjectName("workflowGraphInfo");
    graphInfo->setContentsMargins(14, 5, 14, 5);
    graphInfo->setFont(design::font(10));
    root->addWidget(graphInfo);

    scene->undoStack().setUndoLimit(80);
    editor->setSizes({216, 640, 296});
    vertical->setSizes({540, 200});
    QSettings settings;
    editor->restoreState(settings.value("workflow/editorSizes").toByteArray());
    vertical->restoreState(settings.value("workflow/verticalSizes").toByteArray());
    if (settings.value("workflow/logCollapsed", false).toBool()) {
        logTabs->hide();
        logPanel->setMaximumHeight(44);
        collapse->setText(QStringLiteral("展开"));
    } else {
        logPanel->setMinimumHeight(140);
    }

    connect(paletteToggle, &QPushButton::clicked, q,
            [this] { palettePanel->setVisible(!palettePanel->isVisible()); });
    connect(inspectToggle, &QPushButton::clicked, q, [this] {
        inspector->setVisible(!inspector->isVisible());
        if (inspector->isVisible())
            reveal(selected);
    });
    connect(minus, &QPushButton::clicked, view, &GraphicsView::scaleDown);
    connect(plus, &QPushButton::clicked, view, &GraphicsView::scaleUp);
    connect(zoom, &QPushButton::clicked, q, [this] {
        view->setupScale(1);
        reveal(selected);
    });
    connect(fit, &QPushButton::clicked, q, [this] {
        view->zoomFitAll();
        zoom->setText(QString::number(qRound(view->getScale() * 100)) + "%");
    });
    connect(autoLayoutBtn, &QPushButton::clicked, q, &WorkflowPage::autoLayout);
    connect(bpBtn, &QPushButton::clicked, q, &WorkflowPage::toggleSelectedBreakpoint);
    connect(stepBtn, &QPushButton::clicked, q, &WorkflowPage::stepOverRun);
    connect(testNodeBtn, &QPushButton::clicked, q, &WorkflowPage::testSelectedNode);
    connect(validate, &QPushButton::clicked, q, &WorkflowPage::validateFlow);
    connect(reportBtn, &QPushButton::clicked, q, [this] {
        auto file = QFileDialog::getSaveFileName(
            q, QStringLiteral("导出工作流联调报告"),
            "workflow-report.html",
            QStringLiteral("HTML 测试报告 (*.html);;Markdown 报告 (*.md)"));
        if (file.isEmpty())
            return;
        QString why;
        if (q->exportReport(file, &why))
            message(QStringLiteral("已导出联调测试报告：%1").arg(QFileInfo(file).fileName()));
        else
            message(why);
    });
    connect(resultExport, &QPushButton::clicked, q, [this] {
        if (selected.isEmpty())
            return;
        auto file = QFileDialog::getSaveFileName(q, QStringLiteral("导出已遮蔽节点结果"),
                                                 "workflow-result.json", "JSON (*.json)");
        if (file.isEmpty())
            return;
        QSaveFile f(file);
        if (!f.open(QIODevice::WriteOnly) ||
            f.write(
                QJsonDocument(redact(runner->result(selected).output, {}, secrets()).toObject()).toJson()) <
                0 ||
            !f.commit())
            message(QStringLiteral("无法写入结果文件。"));
    });
}

void WorkflowPage::Impl::refreshProjectSelector() {
    if (!projectCombo) return;
    QSignalBlocker blocker(projectCombo);
    projectCombo->clear();
    const QString curId = activeWorkspaceProjectId();
    const auto projects = listWorkspaceProjects();
    int activeIdx = 0;
    for (int i = 0; i < projects.size(); ++i) {
        projectCombo->addItem(projects[i].name, projects[i].id);
        if (projects[i].id == curId)
            activeIdx = i;
    }
    projectCombo->setCurrentIndex(activeIdx);
}

void WorkflowPage::Impl::refreshLibraryList() {
    if (!libraryList) return;
    const auto entries = listSavedWorkflows();
    const auto proj = activeWorkspaceProject();
    if (projectSummaryLabel) {
        projectSummaryLabel->setText(
            QStringLiteral("本工程 %1 条流程 · %2 个公共变量")
                .arg(entries.size())
                .arg(proj.projectVariables.size()));
    }
    QSignalBlocker blocker(libraryList);
    libraryList->clear();
    const QString curCanonical = path.isEmpty() ? QString() : QFileInfo(path).canonicalFilePath();
    for (const auto &entry : entries) {
        const bool isCurrent = (!curCanonical.isEmpty() && QFileInfo(entry.path).canonicalFilePath() == curCanonical) ||
                               entry.path == path;
        const QString prefix = isCurrent ? QStringLiteral("● ") : QStringLiteral("○ ");
        const QString stamp = QDateTime::fromMSecsSinceEpoch(entry.modifiedMs).toString("MM-dd HH:mm");
        auto *item = new QListWidgetItem(
            QStringLiteral("%1%2\n   %3 节点 · %4").arg(prefix, entry.name).arg(entry.nodeCount).arg(stamp),
            libraryList);
        item->setData(Qt::UserRole, entry.path);
        if (isCurrent) {
            auto f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
        item->setToolTip(entry.description.isEmpty() ? entry.path : (entry.description + "\n" + entry.path));
        if (isCurrent)
            libraryList->setCurrentItem(item);
    }
}

void WorkflowPage::Impl::syncInitVarsTable() {
    if (!initVarsTable || syncingInitVars) return;
    syncingInitVars = true;
    const auto initObj = model->document().initialVariables;
    initVarsTable->setRowCount(0);
    for (auto it = initObj.constBegin(); it != initObj.constEnd(); ++it) {
        const int r = initVarsTable->rowCount();
        initVarsTable->insertRow(r);
        const auto v = it.value();
        QString type = v.isDouble() ? "number" : v.isBool() ? "bool" : (v.isObject() || v.isArray()) ? "json" : "string";
        QString valStr = v.isObject() ? QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact))
                       : v.isArray()  ? QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact))
                       : v.isBool()   ? (v.toBool() ? "true" : "false")
                       : v.isDouble() ? QString::number(v.toDouble(), 'g', 15)
                                      : v.toString();
        initVarsTable->setItem(r, 0, new QTableWidgetItem(it.key()));
        initVarsTable->setItem(r, 1, new QTableWidgetItem(type));
        initVarsTable->setItem(r, 2, new QTableWidgetItem(valStr));
    }
    initVarsTab->setText(QStringLiteral("初始变量 %1").arg(initObj.size()));
    logTabs->setTabText(2, initVarsTab->text());
    syncingInitVars = false;
}

void WorkflowPage::Impl::commitInitVarsTable() {
    if (!initVarsTable || runner->active()) return;
    QJsonObject nextVars;
    static const QRegularExpression ident(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    for (int r = 0; r < initVarsTable->rowCount(); ++r) {
        const QString key = initVarsTable->item(r, 0) ? initVarsTable->item(r, 0)->text().trimmed() : QString();
        const QString type = initVarsTable->item(r, 1) ? initVarsTable->item(r, 1)->text().trimmed().toLower() : QStringLiteral("string");
        const QString raw = initVarsTable->item(r, 2) ? initVarsTable->item(r, 2)->text() : QString();
        if (key.isEmpty() || !ident.match(key).hasMatch()) continue;
        if (type == "number") {
            bool ok = false;
            const double d = raw.trimmed().toDouble(&ok);
            nextVars[key] = ok ? QJsonValue(d) : QJsonValue(0.0);
        } else if (type == "bool") {
            nextVars[key] = (raw.trimmed().compare("true", Qt::CaseInsensitive) == 0 || raw.trimmed() == "1");
        } else if (type == "json") {
            QJsonParseError pe;
            const auto doc = QJsonDocument::fromJson(raw.toUtf8(), &pe);
            if (pe.error == QJsonParseError::NoError)
                nextVars[key] = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
            else
                nextVars[key] = raw;
        } else {
            nextVars[key] = raw;
        }
    }
    auto before = model->document(), after = before;
    after.initialVariables = nextVars;
    if (after.initialVariables == before.initialVariables) return;
    mutate(
        QStringLiteral("修改初始变量"),
        [this, before] { model->setDocument(before); syncInitVarsTable(); },
        [this, after] { model->setDocument(after); syncInitVarsTable(); });
}

void WorkflowPage::Impl::wire() {
    view->add = [this](QString type, QPointF pos) {
        if (runner->active())
            return;
        scene->undoStack().push(new CreateCommand(scene, type, pos));
        auto ids = model->allNodeIds();
        for (auto id : ids)
            if (auto *n = model->node(id); n && n->position == pos) {
                q->selectNode(n->id);
                break;
            }
    };
    view->nodeContextMenu = [this](const QString &nodeId, const QPoint &globalPos) {
        q->selectNode(nodeId);
        QMenu menu(q);
        const bool hasBp = runner->breakpoints().contains(nodeId);
        auto *bpAct = menu.addAction(hasBp ? QStringLiteral("移除断点 (F9)") : QStringLiteral("在此节点设断点 (F9)"));
        connect(bpAct, &QAction::triggered, q, &WorkflowPage::toggleSelectedBreakpoint);
        menu.addSeparator();
        auto *testAct = menu.addAction(QStringLiteral("仅试跑此节点"));
        testAct->setEnabled(!runner->active());
        connect(testAct, &QAction::triggered, q, &WorkflowPage::testSelectedNode);
        auto *fromHereAct = menu.addAction(QStringLiteral("从此处开始运行"));
        fromHereAct->setEnabled(!runner->active());
        connect(fromHereAct, &QAction::triggered, q, &WorkflowPage::runFromSelectedNode);
        menu.addSeparator();
        auto *dupAct = menu.addAction(QStringLiteral("复制节点 (Ctrl+D)"));
        dupAct->setEnabled(!runner->active());
        connect(dupAct, &QAction::triggered, copy, &QPushButton::click);
        auto *delAct = menu.addAction(QStringLiteral("删除节点 (Del)"));
        delAct->setEnabled(!runner->active());
        connect(delAct, &QAction::triggered, remove, &QPushButton::click);
        menu.exec(globalPos);
    };

    connect(palette, &QTreeWidget::itemActivated, q, [this](QTreeWidgetItem *i, int) {
        auto type = i->data(0, Qt::UserRole).toString();
        if (!type.isEmpty())
            view->add(type, view->mapToScene(view->viewport()->rect().center()) - QPointF(104, 66));
    });
    connect(search, &QLineEdit::textChanged, q, [this] { filter(); });
    connect(model, &WorkflowGraphModel::documentChanged, q, [this] { updateDocumentUi(); });
    connect(model, &WorkflowGraphModel::editRejected, q, [this](QString why) { message(why); });
    connect(scene, &BasicGraphicsScene::nodeClicked, q, [this](NodeId id) {
        if (auto *n = model->node(id)) {
            selected = n->id;
            form();
            runtime();
        }
    });
    connect(scene, &BasicGraphicsScene::nodeDoubleClicked, q, [this](NodeId id) {
        if (auto *n = model->node(id))
            q->selectNode(n->id);
    });
    connect(scene, &QGraphicsScene::selectionChanged, q, [this] {
        auto items = scene->selectedItems();
        remove->setEnabled(!runner->active() && !items.isEmpty());
        copy->setEnabled(!runner->active() && !items.isEmpty());
    });
    connect(undo, &QPushButton::clicked, q, [this] {
        if (!runner->active()) {
            scene->undoStack().undo();
            form();
            runtime();
        }
    });
    connect(redo, &QPushButton::clicked, q, [this] {
        if (!runner->active()) {
            scene->undoStack().redo();
            form();
            runtime();
        }
    });
    auto deleteSelection = [this] {
        if (runner->active())
            return;
        auto bytes = QJsonDocument(model->document().toJson()).toJson(QJsonDocument::Compact).size() * 2;
        if (historyEstimate + bytes > HistoryBytes) {
            scene->undoStack().clear();
            historyEstimate = 0;
        }
        historyEstimate += bytes;
        view->onDeleteSelectedObjects();
    };
    connect(remove, &QPushButton::clicked, q, deleteSelection);
    auto duplicate = [this] {
        if (runner->active())
            return;
        auto before = model->document(), after = before;
        QMap<QString, QString> ids;
        for (auto *item : scene->selectedItems())
            if (auto *object = qgraphicsitem_cast<NodeGraphicsObject *>(item)) {
                if (auto *n = model->node(object->nodeId())) {
                    auto c = *n;
                    c.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                    ids[n->id] = c.id;
                    c.position += QPointF(36, 38);
                    c.title += QStringLiteral(" 副本");
                    after.nodes.append(c);
                }
            }
        for (const auto &edge : before.edges)
            if (ids.contains(edge.from) && ids.contains(edge.to))
                after.edges.append({QUuid::createUuid().toString(QUuid::WithoutBraces), ids[edge.from],
                                    ids[edge.to], edge.port});
        if (after.nodes.size() > 256 || after.edges.size() > 512) {
            message(QStringLiteral("复制超过图容量（256 节点 / 512 连线）。"));
            return;
        }
        if (ids.isEmpty())
            return;
        mutate(
            QStringLiteral("复制节点"),
            [this, before] {
                model->setDocument(before);
                form();
            },
            [this, after] {
                model->setDocument(after);
                form();
            });
    };
    connect(copy, &QPushButton::clicked, q, duplicate);
    for (auto *action : view->actions()) {
        action->setShortcutContext(Qt::WidgetShortcut);
        if (action->shortcuts().contains(QKeySequence::Delete)) {
            disconnect(action, nullptr, view, nullptr);
            connect(action, &QAction::triggered, q, deleteSelection);
        }
        if (action->shortcuts().contains(QKeySequence(Qt::CTRL | Qt::Key_D))) {
            disconnect(action, nullptr, view, nullptr);
            connect(action, &QAction::triggered, q, duplicate);
        }
    }
    auto *connectAction = new QAction(QStringLiteral("连接节点端口"), view);
    connectAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    connectAction->setShortcutContext(Qt::WidgetShortcut);
    view->addAction(connectAction);
    connect(connectAction, &QAction::triggered, q, [this] {
        if (runner->active())
            return;
        QDialog dialog(q);
        dialog.setObjectName("workflowConnectDialog");
        dialog.setWindowTitle(QStringLiteral("连接节点端口"));
        auto *layout = new QFormLayout(&dialog);
        auto *from = new QComboBox;
        auto *port = new QComboBox;
        auto *to = new QComboBox;
        from->setAccessibleName(QStringLiteral("起点节点"));
        port->setAccessibleName(QStringLiteral("执行出口"));
        to->setAccessibleName(QStringLiteral("目标入口"));
        for (const auto &n : model->document().nodes) {
            auto id = model->graphId(n.id);
            if (!model->outputs(id).isEmpty())
                from->addItem(n.title, id);
            if (n.type != "start")
                to->addItem(n.title, id);
        }
        auto refresh = [this, from, port] {
            port->clear();
            for (const auto &name : model->outputs(from->currentData().toUInt()))
                port->addItem(portLabel(name), name);
        };
        connect(from, &QComboBox::currentIndexChanged, &dialog, refresh);
        from->setCurrentIndex(std::max(0, from->findData(model->graphId(selected))));
        refresh();
        layout->addRow(QStringLiteral("起点节点"), from);
        layout->addRow(QStringLiteral("执行出口"), port);
        layout->addRow(QStringLiteral("目标入口"), to);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [this, &dialog, from, port, to] {
            ConnectionId c{from->currentData().toUInt(), PortIndex(port->currentIndex()),
                           to->currentData().toUInt(), 0};
            if (!model->connectionPossible(c)) {
                message(QStringLiteral("连接无效：请选择可用出口与其他节点入口。"));
                return;
            }
            scene->undoStack().push(new ConnectCommand(scene, c));
            dialog.accept();
        });
        dialog.exec();
        view->setFocus(Qt::OtherFocusReason);
    });

    // Keyboard shortcuts for Save, Breakpoint (F9), Step Over (F10), Continue/Run (F5)
    auto *saveAction = new QAction(q);
    saveAction->setShortcut(QKeySequence::Save);
    q->addAction(saveAction);
    connect(saveAction, &QAction::triggered, save, &QPushButton::click);

    auto *bpShortcut = new QAction(q);
    bpShortcut->setShortcut(QKeySequence(Qt::Key_F9));
    q->addAction(bpShortcut);
    connect(bpShortcut, &QAction::triggered, q, &WorkflowPage::toggleSelectedBreakpoint);

    auto *stepShortcut = new QAction(q);
    stepShortcut->setShortcut(QKeySequence(Qt::Key_F10));
    q->addAction(stepShortcut);
    connect(stepShortcut, &QAction::triggered, q, &WorkflowPage::stepOverRun);

    auto *f5Shortcut = new QAction(q);
    f5Shortcut->setShortcut(QKeySequence(Qt::Key_F5));
    q->addAction(f5Shortcut);
    connect(f5Shortcut, &QAction::triggered, q, [this] {
        if (runner->state() == WorkflowRunState::Paused)
            runner->resume();
        else if (!runner->active())
            q->startRun();
    });

    connect(view, &GraphicsView::scaleChanged, q, [this](double scale) {
        zoom->setText(QString::number(qRound(scale * 100)) + "%");
        view->viewport()->update();
    });
    connect(&scene->undoStack(), &QUndoStack::indexChanged, q, [this](int index) {
        if (scene->undoStack().count() == 0)
            model->forgetHistory();
        undo->setEnabled(!runner->active() && scene->undoStack().canUndo());
        redo->setEnabled(!runner->active() && scene->undoStack().canRedo());
        if (index > historyCount) {
            historyEstimate +=
                QJsonDocument(model->document().toJson()).toJson(QJsonDocument::Compact).size() * 2;
        }
        historyCount = index;
        if (historyEstimate > HistoryBytes)
            QTimer::singleShot(0, q, [this] {
                scene->undoStack().clear();
                historyEstimate = 0;
                historyCount = 0;
                message(QStringLiteral("撤销历史已达到 16 MiB 容量，已清理；当前流程保留。"));
            });
    });
    connect(title, &QLineEdit::editingFinished, q, [this] {
        if (runner->active())
            return;
        auto before = model->document().name, after = title->text();
        if (before != after)
            mutate(
                QStringLiteral("修改流程名称"), [this, before] { model->setName(before); },
                [this, after] { model->setName(after); }, (before.size() + after.size()) * 2);
    });
    connect(templates, &QPushButton::clicked, q, &WorkflowPage::showTemplates);
    connect(run, &QPushButton::clicked, q, &WorkflowPage::startRun);
    connect(pause, &QPushButton::clicked, q, [this] {
        if (runner->state() == WorkflowRunState::Paused)
            runner->resume();
        else
            runner->pause();
    });
    connect(stop, &QPushButton::clicked, q, [this] {
        runningSuite = false;
        suiteQueue.clear();
        runner->stop();
    });
    connect(save, &QPushButton::clicked, q, [this] {
        if (runner->active())
            return;
        auto filename = path;
        if (filename.isEmpty())
            filename = QFileDialog::getSaveFileName(
                q, QStringLiteral("保存工作流"),
                workflowLibraryDirectory() + "/workflow.pbflow.json",
                QStringLiteral("工作流 (*.pbflow.json)"));
        if (filename.isEmpty())
            return;
        QString why;
        if (!q->saveFile(filename, &why))
            message(why);
        else
            refreshLibraryList();
    });
    connect(open, &QPushButton::clicked, q, [this] {
        if (runner->active() || !q->confirmLeave())
            return;
        auto filename = QFileDialog::getOpenFileName(
            q, QStringLiteral("导入工作流"), workflowLibraryDirectory(),
            QStringLiteral("工作流 (*.pbflow.json);;JSON (*.json)"));
        if (filename.isEmpty())
            return;
        QString why;
        if (!q->loadFile(filename, &why))
            message(why);
    });
    connect(exportFile, &QPushButton::clicked, q, [this] {
        if (runner->active())
            return;
        auto filename =
            QFileDialog::getSaveFileName(q, QStringLiteral("导出工作流（凭据已遮蔽）"),
                                         "workflow.pbflow.json", QStringLiteral("工作流 (*.pbflow.json)"));
        if (filename.isEmpty())
            return;
        auto previous = path;
        auto previousSaved = saved;
        QString why;
        if (!q->saveFile(filename, &why))
            message(why);
        path = previous;
        saved = previousSaved;
        updateDocumentUi();
    });
    connect(collapse, &QPushButton::clicked, q, [this] {
        bool visible = logTabs->isVisible();
        logTabs->setVisible(!visible);
        collapse->setText(visible ? QStringLiteral("展开") : QStringLiteral("折叠"));
        if (visible) {
            verticalSizes = vertical->sizes().toVector();
            logPanel->setMinimumHeight(44);
            logPanel->setMaximumHeight(44);
            vertical->setSizes({q->height() - 160, 44});
        } else {
            logPanel->setMaximumHeight(QWIDGETSIZE_MAX);
            logPanel->setMinimumHeight(140);
            vertical->setSizes(verticalSizes.toList());
        }
    });
    connect(logView, &QTableView::clicked, q, [this](QModelIndex index) {
        auto id = logs->index(index.row(), 0).data(Qt::UserRole).toString();
        q->selectNode(id, true);
    });
    // Hot-edit runtime variables while Paused at a breakpoint or step
    connect(variableView, &QTableView::doubleClicked, q, [this](QModelIndex index) {
        if (runner->state() != WorkflowRunState::Paused)
            return;
        const QString varName = variables->index(index.row(), 0).data().toString();
        if (varName.isEmpty() || sensitive(varName))
            return;
        const QJsonValue curVal = runner->variables().value(varName);
        bool ok = false;
        const QString edited = QInputDialog::getText(
            q, QStringLiteral("热修改运行变量（暂停态）"),
            QStringLiteral("变量 %1 的新值（支持数字、true/false、JSON 或文本）：").arg(varName),
            QLineEdit::Normal, jsonText(curVal), &ok);
        if (!ok)
            return;
        QJsonValue nextVal = edited;
        const QString t = edited.trimmed();
        if (t == "true") nextVal = true;
        else if (t == "false") nextVal = false;
        else {
            bool numOk = false;
            const double d = t.toDouble(&numOk);
            if (numOk && std::isfinite(d)) nextVal = d;
            else if (t.startsWith('{') || t.startsWith('[')) {
                QJsonParseError pe;
                const auto parsed = QJsonDocument::fromJson(t.toUtf8(), &pe);
                if (pe.error == QJsonParseError::NoError)
                    nextVal = parsed.isObject() ? QJsonValue(parsed.object()) : QJsonValue(parsed.array());
            }
        }
        QString why;
        if (!runner->setRuntimeVariable(varName, nextVal, &why))
            message(why);
    });

    connect(runner, &WorkflowRunner::stateChanged, q, [this] {
        runtime();
        form();
    });
    connect(runner, &WorkflowRunner::breakpointHit, q, [this](const QString &nodeId) {
        q->selectNode(nodeId);
        message(QStringLiteral("已命中断点：%1（按 F10 单步执行，或点击“继续执行”恢复运行）")
                    .arg(model->node(model->graphId(nodeId)) ? model->node(model->graphId(nodeId))->title : nodeId));
    });
    connect(runner, &WorkflowRunner::nodeChanged, q, [this](QString id) {
        scene->update();
        view->viewport()->update();
        if (runner->result(id).state == WorkflowNodeState::Failed)
            q->selectNode(id, true);
        else if (runner->result(id).state == WorkflowNodeState::Running)
            reveal(id);
        if (selected == id)
            runtime();
    });
    connect(runner, &WorkflowRunner::logsChanged, q, [this] { records(); });
    connect(runner, &WorkflowRunner::variablesChanged, q, [this] {
        lastRunVariables = runner->variables();
        variableRows();
    });
    connect(runner, &WorkflowRunner::resourceChanged, q, [this] { runtime(); });
    connect(runner, &WorkflowRunner::finished, q, [this](bool succeeded, QString why) {
        lastRunVariables = runner->variables();
        if (runningSuite) {
            if (succeeded) ++suitePassCount;
            else ++suiteFailCount;
            ++suiteCurrentIdx;
            if (suiteCurrentIdx < suiteQueue.size()) {
                QTimer::singleShot(35, q, [this] { startNextSuiteWorkflow(); });
                return;
            }
            const int total = suiteQueue.size();
            runningSuite = false;
            suiteQueue.clear();
            const QString summary = QStringLiteral("工程套件执行完毕：共 %1 条流程，通过 %2，失败 %3")
                                        .arg(total)
                                        .arg(suitePassCount)
                                        .arg(suiteFailCount);
            message(summary);
            runtime();
            status->setText(summary);
            return;
        }
        if (!succeeded && !why.isEmpty())
            message(redactText(why, secrets()));
        runtime();
    });
    runtime();
}

void WorkflowPage::Impl::filter() {
    auto term = search->text().trimmed();
    bool matched = false;
    for (int g = 0; g < palette->topLevelItemCount(); ++g) {
        auto *group = palette->topLevelItem(g);
        bool any = false;
        for (int i = 0; i < group->childCount(); ++i) {
            auto *item = group->child(i);
            bool visible = term.isEmpty() ||
                           item->data(0, Qt::UserRole + 1).toString().contains(term, Qt::CaseInsensitive);
            item->setHidden(!visible);
            any |= visible;
        }
        group->setHidden(!any);
        matched |= any;
    }
    paletteEmpty->setVisible(!matched);
}

void WorkflowPage::Impl::updateDocumentUi() {
    auto doc = model->document();
    const auto proj = activeWorkspaceProject();
    if (eyebrow)
        eyebrow->setText(QStringLiteral("工程：%1  /  WORKFLOW STUDIO 2.0").arg(proj.name));
    QSignalBlocker blocker(title);
    title->setText(doc.name);
    title->setFixedWidth(std::clamp(QFontMetrics(design::font(21, false, true)).horizontalAdvance(doc.name) + 12, 90, 350));
    title->setToolTip(doc.name + QStringLiteral("；点击编辑名称"));
    description->setText(doc.description.isEmpty()
        ? QStringLiteral("组合步骤，验证设备响应；只有显式运行才执行通信。")
        : doc.description);
    saveState->setText(q->isDirty()
                           ? (path.isEmpty() ? QStringLiteral("草稿 / 未保存") : QStringLiteral("未保存"))
                           : QStringLiteral("已保存"));
    canvasTitle->setText(QStringLiteral("主流程  /  %1 个节点").arg(doc.nodes.size()));
    graphInfo->setText(QStringLiteral("工程「%1」 · %2 个节点 · %3 条连线 · %4 个流程变量（+%5 个工程公共变量）")
                           .arg(proj.name)
                           .arg(doc.nodes.size())
                           .arg(doc.edges.size())
                           .arg(doc.initialVariables.size())
                           .arg(proj.projectVariables.size()));
    syncInitVarsTable();
    QStringList names;
    for (const auto &n : doc.nodes)
        names.append(n.title);
    view->setAccessibleDescription(QStringLiteral("流程 %1。%2。%3 条执行连线。")
                                       .arg(doc.name, names.join(QStringLiteral("，")))
                                       .arg(doc.edges.size()));
    view->viewport()->update();
}

void WorkflowPage::Impl::reveal(const QString &id) {
    auto gid = model->graphId(id);
    if (auto *object = scene->nodeGraphicsObject(gid)) {
        if (view->getScale() < .85)
            view->setupScale(.85);
        const auto rect = view->mapFromScene(object->sceneBoundingRect()).boundingRect();
        if (!view->viewport()->rect().adjusted(25, 25, -25, -25).contains(rect))
            view->ensureVisible(object, 30, 30);
    }
}

void WorkflowPage::selectNode(const QString &id, bool results) {
    auto gid = d->model->graphId(id);
    if (gid == InvalidNodeId)
        return;
    d->selected = id;
    d->scene->clearSelection();
    if (auto *item = d->scene->nodeGraphicsObject(gid))
        item->setSelected(true);
    d->inspector->show();
    d->form();
    d->runtime();
    if (results)
        d->tabs->setCurrentIndex(1);
    d->reveal(id);
}

void WorkflowPage::Impl::form() {
    auto *body = new QWidget;
    body->setObjectName("workflowParameterBody");
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(7);
    auto *n = model->node(model->graphId(selected));
    const bool locked = runner->active();
    if (!n) {
        inspectorHead->setText(QStringLiteral("流程参数"));
        inspectorMeta->setText(QStringLiteral("选择节点查看设置"));
        inspectorIcon->setPixmap(design::icon(design::Icon::Workflow, categoryColor("variable", dark), 20).pixmap(20, 20));
        auto *help = new QLabel(QStringLiteral(
            "从左侧节点库拖入步骤，从出口拖至入口建立执行顺序。\n"
            "• 支持多资源并发句柄（handle）：串口 + TCP/UDP + HTTP + WebSocket 同场联调\n"
            "• 快捷键：F9 切换节点断点 · F10 单步执行 · 右键节点单步试跑\n"
            "• 可在下方“初始变量”面板可视化管理全局入参"));
        help->setWordWrap(true);
        layout->addWidget(help);

        auto *openInitBtn = button(QStringLiteral("打开底部“初始变量”配置表格"), "workflowOpenInitVarsBtn");
        layout->addWidget(openInitBtn);
        connect(openInitBtn, &QPushButton::clicked, q, [this] {
            logPanel->setMaximumHeight(QWIDGETSIZE_MAX);
            logPanel->setMinimumHeight(140);
            logTabs->show();
            collapse->setText(QStringLiteral("折叠"));
            initVarsTab->click();
        });

        auto *jsonFold = new FoldSection(QStringLiteral("高级：初始变量 JSON 视图"), "docInitVarsJson");
        layout->addWidget(jsonFold);
        auto *jfLayout = new QVBoxLayout(jsonFold->contents());
        jfLayout->setContentsMargins(0, 4, 0, 4);
        auto *values = new QPlainTextEdit(jsonText(model->document().initialVariables));
        values->setObjectName("workflowInitialVariables");
        values->setReadOnly(locked);
        values->setMaximumHeight(160);
        jfLayout->addWidget(values);
        connect(values, &QPlainTextEdit::textChanged, q, [this, values] {
            if (runner->active())
                return;
            auto parsed = QJsonDocument::fromJson(values->toPlainText().toUtf8());
            if (!parsed.isObject()) {
                message(QStringLiteral("初始变量必须是 JSON 对象。"));
                return;
            }
            auto before = model->document(), after = before;
            after.initialVariables = parsed.object();
            if (after.initialVariables == before.initialVariables)
                return;
            mutate(
                QStringLiteral("修改初始变量"), [this, before] { model->setDocument(before); },
                [this, after] { model->setDocument(after); });
        });
        layout->addWidget(new QLabel(QStringLiteral(
            "上限：256 节点 / 512 连线\n10,000 步 · 总截止时间 10 分钟\n默认单消息 8 MiB · 日志 2,000 条")));
        layout->addStretch();
        parameters->setWidget(body);
        return;
    }

    auto node = *n;
    auto p = node.parameters;
    for (const auto &def : workflowNodeDefinitions())
        if (def.type == node.type) {
            auto merged = def.defaults;
            for (auto it = p.begin(); it != p.end(); ++it)
                merged[it.key()] = it.value();
            p = merged;
            break;
        }
    inspectorHead->setText(node.title);
    inspectorMeta->setText(protocolTag(node.type) + " · " + node.id.left(12) +
                           (runner->breakpoints().contains(node.id) ? QStringLiteral(" · ● 断点") : QString()));
    inspectorMeta->setToolTip(node.id);
    inspectorIcon->setPixmap(design::icon(nodeIcon(node.type), categoryColor(node.type, dark), 20).pixmap(20, 20));
    inspectorHead->setAccessibleName(QStringLiteral("节点详情：%1，稳定标识 %2").arg(node.title, node.id));

    auto label = [&](QString text) {
        auto *l = new QLabel(text);
        l->setWordWrap(true);
        l->setFont(design::font(11));
        layout->addWidget(l);
    };
    auto labelWithVarPicker = [&](QString text, std::function<void(const QString &)> insertFn) {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        auto *l = new QLabel(text);
        l->setWordWrap(true);
        l->setFont(design::font(11));
        row->addWidget(l, 1);
        if (!locked && insertFn) {
            auto *picker = new QToolButton;
            picker->setText(QStringLiteral("{x}"));
            picker->setToolTip(QStringLiteral("插入 ${变量} 或表达式函数"));
            picker->setFixedSize(28, 20);
            picker->setStyleSheet(QStringLiteral("QToolButton { border:1px solid palette(mid); border-radius:3px; padding:0 2px; font-size:11px; }"));
            connect(picker, &QToolButton::clicked, q, [this, picker, insertFn] {
                QMenu menu(picker);
                const auto vars = collectKnownVariableExpressions();
                if (!vars.isEmpty()) {
                    for (const auto &v : vars) {
                        auto *act = menu.addAction(v);
                        connect(act, &QAction::triggered, q, [insertFn, v] { insertFn(v); });
                    }
                    menu.addSeparator();
                }
                auto *fnMenu = menu.addMenu(QStringLiteral("表达式与内置函数"));
                for (const auto &fnItem : QList<QPair<QString, QString>>{
                         {QStringLiteral("HEX 宽度补零: ${hex(val, 2)}"), QStringLiteral("${hex(val, 2)}")},
                         {QStringLiteral("大端双字节 HEX: ${hexBytes(val, 2)}"), QStringLiteral("${hexBytes(val, 2)}")},
                         {QStringLiteral("小端双字节 HEX: ${hexBytesLe(val, 2)}"), QStringLiteral("${hexBytesLe(val, 2)}")},
                         {QStringLiteral("计算 ModbusCRC16: ${crc16(hexStr)}"), QStringLiteral("${crc16(\"01 03 00 00 00 02\")}")},
                         {QStringLiteral("当前毫秒时间戳: ${nowMs()}"), QStringLiteral("${nowMs()}")},
                         {QStringLiteral("ISO 时间字符串: ${isoTime()}"), QStringLiteral("${isoTime()}")},
                         {QStringLiteral("随机 UUID: ${uuid()}"), QStringLiteral("${uuid()}")},
                         {QStringLiteral("随机整数: ${randomInt(1, 100)}"), QStringLiteral("${randomInt(1, 100)}")}}) {
                    auto *act = fnMenu->addAction(fnItem.first);
                    connect(act, &QAction::triggered, q, [insertFn, snippet = fnItem.second] { insertFn(snippet); });
                }
                menu.exec(picker->mapToGlobal(QPoint(0, picker->height())));
            });
            row->addWidget(picker);
        }
        layout->addLayout(row);
    };

    static const QSet<QString> varCapableKeys{
        "url", "body", "headers", "payload", "expected", "text", "value", "target", "expression", "assignments"
    };

    auto line = [&](QString name, QString key, QString fallback = QString()) {
        const auto text = p.contains(key) ? jsonText(p[key]) : fallback;
        const int limit = key == "url" ? 4096 : 32768;
        const bool oversized = text.size() > limit;
        auto *e = new QLineEdit(oversized ? text.left(limit) : text);
        e->setObjectName("workflowParam_" + key);
        e->setAccessibleName(name);
        e->setMaxLength(limit);
        e->setEnabled(!locked);
        e->setReadOnly(oversized);
        if (varCapableKeys.contains(key) && !oversized) {
            labelWithVarPicker(name, [this, e, key, id = node.id](const QString &snippet) {
                e->insert(snippet);
                setParameter(key, e->text(), id);
            });
        } else {
            label(name);
        }
        if (oversized)
            e->setToolTip(QStringLiteral("内容较大，仅显示前部；原始参数保留，可通过变量或工作流文件修改。"));
        layout->addWidget(e);
        if (!oversized)
            connect(e, &QLineEdit::editingFinished, q,
                    [this, e, key, id = node.id] { setParameter(key, e->text(), id); });
        return e;
    };

    auto area = [&](QString name, QString key, QString fallback = QString()) {
        const auto text = p.contains(key) ? jsonText(p[key]) : fallback;
        const bool oversized = text.size() > 262144;
        auto *e =
            new QPlainTextEdit(oversized ? text.left(PreviewCharacters) +
                                               QStringLiteral("\n… 内容较大，编辑预览已截断；原始参数保留。")
                                         : text);
        if (varCapableKeys.contains(key) && !oversized) {
            labelWithVarPicker(name, [e](const QString &snippet) { e->insertPlainText(snippet); });
        } else {
            label(name);
        }
        e->setObjectName("workflowParam_" + key);
        e->setAccessibleName(name);
        e->setFont(design::font(11, true));
        e->setMinimumHeight(82);
        e->setMaximumHeight(170);
        e->setReadOnly(locked || oversized);
        layout->addWidget(e);
        connect(e, &QPlainTextEdit::textChanged, q, [this, e, key, id = node.id, oversized] {
            if (oversized)
                return;
            if (e->toPlainText().size() > 1024 * 1024) {
                message(QStringLiteral("编辑内容超过 1 MiB 表单限额，请通过变量或文件调整流程。"));
                return;
            }
            setParameter(key, e->toPlainText(), id);
        });
        return e;
    };

    auto combo = [&](QString name, QString key, QList<QPair<QString, QString>> options,
                     QString fallback = QString(), bool reloadFormOnChange = false) {
        label(name);
        auto *e = new QComboBox;
        e->setObjectName("workflowParam_" + key);
        e->setAccessibleName(name);
        for (const auto &pair : options)
            e->addItem(pair.first, pair.second);
        auto current = p.value(key).toString(fallback);
        auto index = e->findData(current);
        if (index < 0 && !current.isEmpty()) {
            e->addItem(current, current);
            index = e->count() - 1;
        }
        e->setCurrentIndex(std::max(0, index));
        e->setEnabled(!locked);
        layout->addWidget(e);
        connect(e, &QComboBox::currentIndexChanged, q,
                [this, e, key, id = node.id, reloadFormOnChange] {
                    setParameter(key, e->currentData().toString(), id);
                    if (reloadFormOnChange || key == "resource" || key == "match")
                        QTimer::singleShot(0, q, [this, id] { if (selected == id) form(); });
                });
        return e;
    };

    auto handleField = [&](QString caption = QStringLiteral("资源句柄 (handle，留空默认 default)")) {
        label(caption);
        auto *e = new QComboBox;
        e->setObjectName("workflowParam_handle");
        e->setEditable(true);
        e->setAccessibleName(caption);
        QStringList suggestions{QStringLiteral("default")};
        for (const auto &s : runner->availableNamedSessions())
            if (!suggestions.contains(s)) suggestions.append(s);
        for (const auto &other : model->document().nodes) {
            const QString h = other.parameters.value("handle").toString().trimmed();
            if (!h.isEmpty() && !suggestions.contains(h)) suggestions.append(h);
        }
        e->addItems(suggestions);
        const QString cur = p.value("handle").toString("default");
        e->setCurrentText(cur.isEmpty() ? QStringLiteral("default") : cur);
        e->setEnabled(!locked);
        layout->addWidget(e);
        auto applyHandle = [this, e, id = node.id] {
            const QString h = e->currentText().trimmed();
            if (h.isEmpty() || h == "default")
                setParameter("handle", QJsonValue(QJsonValue::Undefined), id);
            else
                setParameter("handle", h, id);
        };
        connect(e, &QComboBox::currentIndexChanged, q, [applyHandle](int) { applyHandle(); });
        if (e->lineEdit())
            connect(e->lineEdit(), &QLineEdit::editingFinished, q, applyHandle);
        return e;
    };

    auto check = [&](QString name, QString key, bool fallback) {
        auto *e = new QCheckBox(name);
        e->setObjectName("workflowParam_" + key);
        e->setAccessibleName(name);
        e->setChecked(p.value(key).toBool(fallback));
        e->setEnabled(!locked);
        layout->addWidget(e);
        connect(e, &QCheckBox::toggled, q, [this, e, key, id = node.id](bool v) {
            if (key == "verifyTls" && !v) {
                QSignalBlocker blocker(e);
                e->setChecked(true);
                message(QStringLiteral("TLS 连接始终验证证书链与服务器名称；可选择自定义 CA 文件。"));
                return;
            }
            setParameter(key, v, id);
        });
    };

    auto json = [&](QString name, QString key, QJsonObject fallback) {
        label(name);
        auto *e = new QPlainTextEdit(jsonText(p.value(key).isObject() ? p.value(key) : QJsonValue(fallback)));
        e->setObjectName("workflowParam_" + key);
        e->setAccessibleName(name);
        e->setMinimumHeight(90);
        e->setMaximumHeight(150);
        e->setReadOnly(locked);
        layout->addWidget(e);
        auto *apply = button(QStringLiteral("应用 ") + name, "workflowApply_" + key);
        apply->setEnabled(!locked);
        layout->addWidget(apply);
        connect(apply, &QPushButton::clicked, q, [this, e, key, id = node.id] {
            QJsonParseError error;
            auto doc = QJsonDocument::fromJson(e->toPlainText().toUtf8(), &error);
            if (!doc.isObject()) {
                message(QStringLiteral("%1 必须是 JSON 对象：%2").arg(key, error.errorString()));
                return;
            }
            setParameter(key, doc.object(), id);
            message(QStringLiteral("已应用配置；请检查流程。"));
        });
    };

    auto sourceFilterStructured = [&] {
        label(QStringLiteral("来源限定（可选，留空不限制）"));
        const auto sf = p.value("sourceFilter").toObject();
        auto *grid = new QFormLayout;
        grid->setContentsMargins(0, 0, 0, 4);
        grid->setSpacing(5);
        auto *addrEdit = new QLineEdit(sf.value("address").toString());
        addrEdit->setPlaceholderText(QStringLiteral("例如 127.0.0.1"));
        addrEdit->setEnabled(!locked);
        auto *portEdit = new QLineEdit(sf.contains("port") ? QString::number(sf.value("port").toInt()) : QString());
        portEdit->setPlaceholderText(QStringLiteral("1–65535"));
        portEdit->setEnabled(!locked);
        auto *cidEdit = new QLineEdit(sf.contains("clientId") ? jsonText(sf.value("clientId")) : QString());
        cidEdit->setPlaceholderText(QStringLiteral("TCP 服务端必填客户端 ID"));
        cidEdit->setEnabled(!locked);
        grid->addRow(QStringLiteral("来源地址"), addrEdit);
        grid->addRow(QStringLiteral("来源端口"), portEdit);
        grid->addRow(QStringLiteral("客户端 ID"), cidEdit);
        layout->addLayout(grid);

        auto commitSf = [this, addrEdit, portEdit, cidEdit, id = node.id] {
            QJsonObject nextSf;
            if (!addrEdit->text().trimmed().isEmpty())
                nextSf["address"] = addrEdit->text().trimmed();
            if (!portEdit->text().trimmed().isEmpty()) {
                bool ok = false;
                const int prt = portEdit->text().trimmed().toInt(&ok);
                if (ok && prt >= 1 && prt <= 65535) nextSf["port"] = prt;
            }
            if (!cidEdit->text().trimmed().isEmpty())
                nextSf["clientId"] = cidEdit->text().trimmed();
            if (nextSf.isEmpty())
                setParameter("sourceFilter", QJsonValue(QJsonValue::Undefined), id);
            else
                setParameter("sourceFilter", nextSf, id);
        };
        connect(addrEdit, &QLineEdit::editingFinished, q, commitSf);
        connect(portEdit, &QLineEdit::editingFinished, q, commitSf);
        connect(cidEdit, &QLineEdit::editingFinished, q, commitSf);
    };

    auto framing = [&] {
        label(QStringLiteral("TCP / 串口流式分帧模式（UDP / WS 保留完整边界）"));
        auto frame = p.value("framing").toObject();
        const QString curMode = frame.value("mode").toString("delimiter");
        auto *mode = new QComboBox;
        mode->setObjectName("workflowFramingMode");
        mode->setAccessibleName(QStringLiteral("TCP 或串口分帧模式"));
        mode->addItem(QStringLiteral("空闲超时合包 (Modbus / 裸串口推荐)"), "timeout");
        mode->addItem(QStringLiteral("分隔符断帧 (0A / 0D0A)"), "delimiter");
        mode->addItem(QStringLiteral("固定字节长度"), "fixed");
        mode->addItem(QStringLiteral("报文长度头拆包"), "lengthHeader");
        mode->setCurrentIndex(std::max(0, mode->findData(curMode)));
        mode->setEnabled(!locked);
        layout->addWidget(mode);
        connect(mode, &QComboBox::currentIndexChanged, q, [this, mode, id = node.id] {
            auto * targetNode = model->node(model->graphId(id));
            if (!targetNode) return;
            const auto chosen = mode->currentData().toString();
            QJsonObject f{{"mode", chosen}};
            if (chosen == "timeout") f["idleMs"] = 20;
            else if (chosen == "fixed") f["length"] = 8;
            else if (chosen == "delimiter") { f["delimiter"] = "0A"; f["delimiterFormat"] = "HEX"; }
            else if (chosen == "lengthHeader") { f["headerBytes"] = 2; f["offset"] = 0; f["byteOrder"] = "big"; }
            setParameter("framing", f, id);
            QTimer::singleShot(0, q, [this, id] { if (selected == id) form(); });
        });

        if (curMode == "timeout") {
            label(QStringLiteral("空闲静默合包间隔 / ms（5–5000）"));
            auto *idleSpin = new QSpinBox;
            idleSpin->setObjectName("workflowFraming_idleMs");
            idleSpin->setRange(5, 5000);
            idleSpin->setValue(frame.value("idleMs").toInt(20));
            idleSpin->setEnabled(!locked);
            layout->addWidget(idleSpin);
            connect(idleSpin, &QSpinBox::editingFinished, q, [this, idleSpin, id = node.id] {
                QJsonObject f{{"mode", "timeout"}, {"idleMs", idleSpin->value()}};
                setParameter("framing", f, id);
            });
        } else if (curMode == "delimiter") {
            label(QStringLiteral("分隔符（HEX 字节，如 0A 或 0D 0A）"));
            auto *e = new QLineEdit(frame.value("delimiter").toString("0A"));
            e->setObjectName("workflowFraming_delimiter");
            e->setEnabled(!locked);
            layout->addWidget(e);
            connect(e, &QLineEdit::editingFinished, q, [this, e, id = node.id] {
                auto *tn = model->node(model->graphId(id));
                auto f = tn ? tn->parameters.value("framing").toObject() : QJsonObject{};
                f["mode"] = "delimiter";
                f["delimiter"] = e->text();
                f["delimiterFormat"] = "HEX";
                setParameter("framing", f, id);
            });
        } else if (curMode == "fixed") {
            label(QStringLiteral("固定帧长度 / 字节"));
            auto *lenSpin = new QSpinBox;
            lenSpin->setObjectName("workflowFraming_length");
            lenSpin->setRange(1, 16 * 1024 * 1024);
            lenSpin->setValue(frame.value("length").toInt(8));
            lenSpin->setEnabled(!locked);
            layout->addWidget(lenSpin);
            connect(lenSpin, &QSpinBox::editingFinished, q, [this, lenSpin, id = node.id] {
                setParameter("framing", QJsonObject{{"mode", "fixed"}, {"length", lenSpin->value()}}, id);
            });
        } else if (curMode == "lengthHeader") {
            auto *hdrForm = new QFormLayout;
            hdrForm->setContentsMargins(0, 0, 0, 0);
            auto *hb = new QSpinBox; hb->setRange(1, 4); hb->setValue(frame.value("headerBytes").toInt(2)); hb->setEnabled(!locked);
            auto *off = new QSpinBox; off->setRange(0, 64); off->setValue(frame.value("offset").toInt(0)); off->setEnabled(!locked);
            auto *bo = new QComboBox; bo->addItem(QStringLiteral("大端 (Big-Endian)"), "big"); bo->addItem(QStringLiteral("小端 (Little-Endian)"), "little");
            bo->setCurrentIndex(std::max(0, bo->findData(frame.value("byteOrder").toString("big")))); bo->setEnabled(!locked);
            auto *inc = new QCheckBox(QStringLiteral("长度值包含头部自身")); inc->setChecked(frame.value("includesHeader").toBool(false)); inc->setEnabled(!locked);
            hdrForm->addRow(QStringLiteral("长度宽度(字节)"), hb);
            hdrForm->addRow(QStringLiteral("长度起始偏移"), off);
            hdrForm->addRow(QStringLiteral("字节序"), bo);
            layout->addLayout(hdrForm);
            layout->addWidget(inc);
            auto commitHdr = [this, hb, off, bo, inc, id = node.id] {
                QJsonObject f{{"mode", "lengthHeader"}, {"headerBytes", hb->value()}, {"offset", off->value()}, {"byteOrder", bo->currentData().toString()}, {"includesHeader", inc->isChecked()}};
                setParameter("framing", f, id);
            };
            connect(hb, &QSpinBox::editingFinished, q, commitHdr);
            connect(off, &QSpinBox::editingFinished, q, commitHdr);
            connect(bo, &QComboBox::currentIndexChanged, q, [commitHdr](int) { commitHdr(); });
            connect(inc, &QCheckBox::toggled, q, [commitHdr](bool) { commitHdr(); });
        }
    };

    label(QStringLiteral("节点名称"));
    auto *nodeTitle = new QLineEdit(node.title);
    nodeTitle->setObjectName("workflowNodeTitle");
    nodeTitle->setAccessibleName(QStringLiteral("节点名称"));
    nodeTitle->setMaxLength(256);
    nodeTitle->setEnabled(!locked);
    layout->addWidget(nodeTitle);
    connect(nodeTitle, &QLineEdit::editingFinished, q, [this, nodeTitle, id = node.id] {
        if (runner->active())
            return;
        auto *old = model->node(model->graphId(id));
        if (!old || old->title == nodeTitle->text())
            return;
        auto before = *old, after = before;
        after.title = nodeTitle->text();
        mutate(
            QStringLiteral("修改节点名称"),
            [this, before] { model->updateNode(before.id, before.title, before.parameters); },
            [this, after] { model->updateNode(after.id, after.title, after.parameters); });
    });

    const auto type = node.type;
    auto *mainForm = layout;
    auto section = [&](const QString &caption, const QString &key) {
        auto *group = new FoldSection(caption, key);
        mainForm->addWidget(group);
        layout = new QVBoxLayout(group->contents());
        layout->setContentsMargins(0, 4, 0, 4);
        layout->setSpacing(8);
        return group;
    };
    auto endSection = [&] { layout = mainForm; };

    auto addRetryAndNoteSection = [&] {
        section(QStringLiteral("失败重试策略与备注"), "retry");
        label(QStringLiteral("失败自动重试次数（0–10）"));
        auto *rc = new QSpinBox;
        rc->setObjectName("workflowParam_retryCount");
        rc->setRange(0, 10);
        rc->setValue(p.value("retryCount").toInt(0));
        rc->setEnabled(!locked);
        layout->addWidget(rc);
        connect(rc, &QSpinBox::editingFinished, q, [this, rc, id = node.id] {
            if (rc->value() == 0) setParameter("retryCount", QJsonValue(QJsonValue::Undefined), id);
            else setParameter("retryCount", rc->value(), id);
        });
        label(QStringLiteral("重试间隔 / ms"));
        auto *ri = new QSpinBox;
        ri->setObjectName("workflowParam_retryIntervalMs");
        ri->setRange(0, 60000);
        ri->setSingleStep(100);
        ri->setValue(p.value("retryIntervalMs").toInt(500));
        ri->setEnabled(!locked);
        layout->addWidget(ri);
        connect(ri, &QSpinBox::editingFinished, q, [this, ri, id = node.id] {
            setParameter("retryIntervalMs", ri->value(), id);
        });
        line(QStringLiteral("节点联调备注（可选）"), "note");
        endSection();
    };

    if (type == "http") {
        combo(QStringLiteral("请求方法"), "method",
              {{"GET", "GET"}, {"POST", "POST"}, {"PUT", "PUT"}, {"PATCH", "PATCH"},
               {"DELETE", "DELETE"}, {"HEAD", "HEAD"}, {"OPTIONS", "OPTIONS"}});
        line(QStringLiteral("请求 URL"), "url");
        combo(QStringLiteral("请求体模式"), "bodyMode",
              {{QStringLiteral("JSON / 原文"), "text"}, {QStringLiteral("JSON"), "json"}}, "text");
        area(QStringLiteral("Body / 请求体"), "body")->setMaximumHeight(88);
        section(QStringLiteral("请求头"), "headers");
        area(QStringLiteral("每行一个；支持 ${变量}"), "headers");
        endSection();
        line(QStringLiteral("期望状态：200、2xx 或 any"), "expectedStatus");
        line(QStringLiteral("响应输出变量"), "output");
        section(QStringLiteral("超时、容量与 TLS"), "advanced");
        line(QStringLiteral("连接超时 / ms"), "connectTimeout");
        line(QStringLiteral("总超时 / ms"), "timeout");
        line(QStringLiteral("最大响应 / MiB"), "limit");
        check(QStringLiteral("TLS 证书链与服务器名称验证（始终开启）"), "verifyTls", true);
        line(QStringLiteral("自定义 CA 文件 / 可选"), "caFile");
        endSection();
        addRetryAndNoteSection();
        label(QStringLiteral("HTTP 完全无状态：可在串口 / TCP / WebSocket 在线期间随时并发穿插调用。"));
    } else if (type == "ws") {
        handleField(QStringLiteral("WebSocket 资源句柄 (handle)"));
        line(QStringLiteral("WebSocket URL（ws / wss）"), "url");
        line(QStringLiteral("子协议 / 可选"), "subprotocol");
        line(QStringLiteral("连接超时 / ms"), "timeout");
        section(QStringLiteral("握手请求头"), "headers");
        area(QStringLiteral("每行一个；支持 ${变量}"), "headers");
        endSection();
        section(QStringLiteral("消息容量与 TLS"), "advanced");
        line(QStringLiteral("完整消息上限 / MiB"), "limit");
        check(QStringLiteral("TLS 证书链与服务器名称验证（始终开启）"), "verifyTls", true);
        line(QStringLiteral("自定义 CA 文件 / 可选"), "caFile");
        endSection();
        addRetryAndNoteSection();
        label(QStringLiteral("支持与串口/TCP 会话同场共存；不同 handle 可同时维持多条 WebSocket。"));
    } else if (type == "raw") {
        handleField(QStringLiteral("资源句柄 (handle，如 default / mcu / tab2)"));
        combo(QStringLiteral("资源归属"), "ownership",
              {{QStringLiteral("借用已有活动连接"), "borrow"}, {QStringLiteral("流程建立并释放"), "owned"}},
              "borrow", true);
        label(QStringLiteral("从已保存方案填充配置快照（不会立即打开连接）"));
        auto *list = new QComboBox;
        list->setObjectName("workflowRawProfile");
        list->setAccessibleName(QStringLiteral("选择连接方案配置副本"));
        list->addItem(QStringLiteral("选择一个方案…"));
        auto choices = profiles ? profiles() : QVector<ConnectionConfig>();
        for (const auto &c : choices)
            list->addItem(QString::fromStdString(c.name));
        list->setEnabled(!locked);
        layout->addWidget(list);
        connect(list, &QComboBox::currentIndexChanged, q, [this, list, choices, id = node.id](int index) {
            if (index <= 0 || index > choices.size())
                return;
            setParameter("config", workflowConnectionConfigToJson(choices[index - 1]), id);
            setParameter("profile", list->currentText(), id);
            QTimer::singleShot(0, q, [this, id] { if (selected == id) form(); });
        });

        // Structured connection config editor when owned or snapshot exists
        const bool isOwned = p.value("ownership").toString("borrow") == "owned";
        if (isOwned || p.value("config").isObject()) {
            ConnectionConfig cfg;
            if (p.value("config").isObject())
                workflowConnectionConfigFromJson(p.value("config").toObject(), &cfg, nullptr);
            auto *cfgBox = new QFormLayout;
            cfgBox->setContentsMargins(0, 4, 0, 4);
            auto *kindCombo = new QComboBox;
            kindCombo->addItem(QStringLiteral("串口 (Serial)"), "serial");
            kindCombo->addItem(QStringLiteral("TCP 客户端"), "tcpClient");
            kindCombo->addItem(QStringLiteral("TCP 服务端"), "tcpServer");
            kindCombo->addItem(QStringLiteral("UDP"), "udp");
            const QStringList kindKeys{"serial", "tcpClient", "tcpServer", "udp"};
            kindCombo->setCurrentIndex(int(cfg.kind));
            kindCombo->setEnabled(!locked);
            cfgBox->addRow(QStringLiteral("传输类型"), kindCombo);

            auto *serialEdit = new QLineEdit(QString::fromStdString(cfg.serialPort));
            auto *baudSpin = new QSpinBox; baudSpin->setRange(300, 4000000); baudSpin->setValue(cfg.baudRate);
            auto *remoteHost = new QLineEdit(QString::fromStdString(cfg.remoteAddress));
            auto *remotePrt = new QSpinBox; remotePrt->setRange(0, 65535); remotePrt->setValue(cfg.remotePort);
            auto *localPrt = new QSpinBox; localPrt->setRange(0, 65535); localPrt->setSpecialValueText(QStringLiteral("系统分配 (0)")); localPrt->setValue(cfg.localPort);
            for (auto *w : QList<QWidget *>{serialEdit, baudSpin, remoteHost, remotePrt, localPrt}) w->setEnabled(!locked);

            if (cfg.kind == TransportKind::Serial) {
                cfgBox->addRow(QStringLiteral("串口名称"), serialEdit);
                cfgBox->addRow(QStringLiteral("波特率"), baudSpin);
                remoteHost->hide(); remotePrt->hide(); localPrt->hide();
            } else {
                cfgBox->addRow(QStringLiteral("远端地址"), remoteHost);
                cfgBox->addRow(QStringLiteral("远端端口"), remotePrt);
                cfgBox->addRow(QStringLiteral("本地端口"), localPrt);
                serialEdit->hide(); baudSpin->hide();
            }
            layout->addLayout(cfgBox);
            auto commitCfg = [this, kindCombo, kindKeys, serialEdit, baudSpin, remoteHost, remotePrt, localPrt, id = node.id](bool reload) {
                auto *tn = model->node(model->graphId(id));
                ConnectionConfig nextCfg;
                if (tn && tn->parameters.value("config").isObject())
                    workflowConnectionConfigFromJson(tn->parameters.value("config").toObject(), &nextCfg, nullptr);
                const auto prevKind = nextCfg.kind;
                nextCfg.kind = TransportKind(std::max(0, kindCombo->currentIndex()));
                if (nextCfg.name.empty()) nextCfg.name = kindKeys.value(int(nextCfg.kind)).toStdString();
                if (!serialEdit->text().trimmed().isEmpty()) nextCfg.serialPort = serialEdit->text().trimmed().toStdString();
                nextCfg.baudRate = baudSpin->value();
                if (!remoteHost->text().trimmed().isEmpty()) nextCfg.remoteAddress = remoteHost->text().trimmed().toStdString();
                nextCfg.remotePort = std::uint16_t(remotePrt->value());
                nextCfg.localPort = std::uint16_t(localPrt->value());
                if (reload && nextCfg.kind == TransportKind::TcpClient && prevKind != TransportKind::TcpClient) {
                    nextCfg.localAddress = "0.0.0.0";
                    nextCfg.localPort = 0;
                }
                setParameter("config", workflowConnectionConfigToJson(nextCfg), id);
                if (reload) QTimer::singleShot(0, q, [this, id] { if (selected == id) form(); });
            };
            connect(kindCombo, &QComboBox::currentIndexChanged, q, [commitCfg](int) { commitCfg(true); });
            connect(serialEdit, &QLineEdit::editingFinished, q, [commitCfg] { commitCfg(false); });
            connect(baudSpin, &QSpinBox::editingFinished, q, [commitCfg] { commitCfg(false); });
            connect(remoteHost, &QLineEdit::editingFinished, q, [commitCfg] { commitCfg(false); });
            connect(remotePrt, &QSpinBox::editingFinished, q, [commitCfg] { commitCfg(false); });
            connect(localPrt, &QSpinBox::editingFinished, q, [commitCfg] { commitCfg(false); });
        }

        line(QStringLiteral("连接等待超时 / ms"), "timeout", "5000");
        section(QStringLiteral("高级连接快照 JSON"), "rawConfigJson");
        json(QStringLiteral("连接配置快照"), "config", workflowConnectionConfigToJson(ConnectionConfig{}));
        endSection();
        addRetryAndNoteSection();
        label(QStringLiteral("提示：handle 设为 tab1..tab8 可直接借用工作台对应会话标签；设为自定义名称可在后台并行建立多个独立连接。"));
    } else if (type == "serialLines") {
        handleField(QStringLiteral("目标串口资源句柄 (handle)"));
        combo(QStringLiteral("DTR 引脚电平"), "dtr",
              {{QStringLiteral("低电平 (Low / 0)"), "low"},
               {QStringLiteral("高电平 (High / 1)"), "high"},
               {QStringLiteral("保持不变 (Keep)"), "keep"}}, "low");
        combo(QStringLiteral("RTS 引脚电平"), "rts",
              {{QStringLiteral("高电平 (High / 1)"), "high"},
               {QStringLiteral("低电平 (Low / 0)"), "low"},
               {QStringLiteral("保持不变 (Keep)"), "keep"}}, "high");
        line(QStringLiteral("脉冲保持时长 / ms（0 = 常驻电平，>0 脉冲后自动翻转恢复）"), "pulseMs", "100");
        label(QStringLiteral("常用于 STM32 / ESP32 自动化测试前一键硬件复位或进入 Bootloader。"));
    } else if (type == "send" || type == "sendWait" || type == "wait") {
        combo(QStringLiteral("绑定资源类型"), "resource",
              {{QStringLiteral("串口 / TCP / UDP"), "raw"}, {QStringLiteral("WebSocket"), "ws"}}, "raw");
        handleField(QStringLiteral("目标资源句柄 (handle)"));
        const bool webSocket = p.value("resource").toString("raw") == "ws";
        if (webSocket)
            combo(QStringLiteral("完整消息类型"), "messageType",
                  {{QStringLiteral("文本"), "text"}, {QStringLiteral("二进制"), "binary"}}, "text");
        if (type != "wait") {
            combo(QStringLiteral("发送格式"), "format",
                  {{"HEX", "HEX"},
                   {QStringLiteral("文本 / UTF-8"), QStringLiteral("文本 / UTF-8")},
                   {QStringLiteral("文本 / GBK (CP936)"), QStringLiteral("文本 / GBK")},
                   {QStringLiteral("文本 / ASCII"), QStringLiteral("文本 / ASCII")},
                   {QStringLiteral("文本 / Latin-1"), QStringLiteral("文本 / Latin-1")},
                   {QStringLiteral("二进制变量"), QStringLiteral("二进制变量")}},
                  "HEX");
            area(QStringLiteral("发送内容 / 动态模板 ${hex(addr,2)}"), "payload");
            combo(QStringLiteral("附加行尾 (EOL)"), "eol",
                  {{QStringLiteral("无 (none)"), "none"},
                   {"CRLF (\\r\\n)", "CRLF"},
                   {"LF (\\n)", "LF"},
                   {"CR (\\r)", "CR"}}, "none");
            combo(QStringLiteral("自动追加校验码"), "checksum",
                  {{QStringLiteral("不追加校验 (none)"), "none"},
                   {QStringLiteral("Modbus CRC16 (低字节在前)"), "ModbusCRC16"},
                   {QStringLiteral("CRC16-CCITT (高字节在前)"), "CRC16CCITT"},
                   {QStringLiteral("CRC32 (小端)"), "CRC32"},
                   {QStringLiteral("XOR 异或校验 (1B)"), "XOR"},
                   {QStringLiteral("Sum8 累加和 (1B)"), "Sum8"}}, "none");
            if (!webSocket) {
                section(QStringLiteral("发送目标"), "target");
                line(QStringLiteral("UDP 目标 host:port / 可选"), "target");
                line(QStringLiteral("TCP 服务端客户端标识 / 可选"), "clientId");
                check(QStringLiteral("TCP 服务端广播（显式选择）"), "broadcast", false);
                endSection();
            }
        }
        if (type != "send") {
            combo(QStringLiteral("响应匹配方式"), "match",
                  {{QStringLiteral("JSON 字段"), QStringLiteral("JSON 字段")},
                   {QStringLiteral("正则表达式 (Regex)"), QStringLiteral("正则表达式")},
                   {QStringLiteral("校验码通过 (CRC / Sum)"), QStringLiteral("校验码通过")},
                   {QStringLiteral("字节相等"), QStringLiteral("字节相等")},
                   {QStringLiteral("字节前缀"), QStringLiteral("字节前缀")},
                   {QStringLiteral("字节包含"), QStringLiteral("字节包含")},
                   {QStringLiteral("任意完整消息"), "any"}},
                  "any");
            const auto match = p.value("match").toString("any");
            if (match == "JSON 字段" || match == "json")
                line(QStringLiteral("JSON 字段路径"), "path", "$.type");
            if (match == "校验码通过" || match == "checksum") {
                combo(QStringLiteral("期望校验算法"), "expected",
                      {{QStringLiteral("Modbus CRC16"), "ModbusCRC16"},
                       {QStringLiteral("CRC16-CCITT"), "CRC16CCITT"},
                       {QStringLiteral("CRC32"), "CRC32"},
                       {QStringLiteral("XOR 异或"), "XOR"},
                       {QStringLiteral("Sum8 累加和"), "Sum8"}}, "ModbusCRC16");
            } else if (match != "any" && match != "任意完整消息") {
                line(match == "正则表达式" || match == "regex" ? QStringLiteral("正则表达式（如 \\+CSQ:\\s*(\\d+)）") : QStringLiteral("预期值"), "expected");
                if (match != "JSON 字段" && match != "json")
                    combo(QStringLiteral("预期文本/字节编码"), "expectedFormat",
                          {{QStringLiteral("UTF-8"), "UTF-8"}, {QStringLiteral("GBK"), "GBK"}, {"HEX", "HEX"}}, "UTF-8");
            }
            line(QStringLiteral("等待超时 / ms"), "timeout", "5000");
            line(QStringLiteral("响应输出变量（含 .hex / .text / .textGbk / .length）"), "output", "message");
            if (!webSocket) {
                section(QStringLiteral("来源限定与流分帧"), "framing");
                auto *framingSectionLayout = layout;
                sourceFilterStructured();
                framing();
                auto *rawJsonGroup = new FoldSection(QStringLiteral("高级 JSON 预览"), "framingRawJson");
                framingSectionLayout->addWidget(rawJsonGroup);
                layout = new QVBoxLayout(rawJsonGroup->contents());
                layout->setContentsMargins(0, 4, 0, 4);
                layout->setSpacing(6);
                json(QStringLiteral("来源限定：address / port / clientId"), "sourceFilter", {});
                json(QStringLiteral("TCP / 串口分帧（高级 JSON）"), "framing",
                     {{"mode", "delimiter"},
                      {"delimiter", "0A"},
                      {"delimiterFormat", "HEX"},
                      {"includeDelimiter", false}});
                endSection();
            }
            addRetryAndNoteSection();
        } else {
            addRetryAndNoteSection();
        }
    } else if (type == "binaryUnpack") {
        line(QStringLiteral("输入报文源（如 message 或 HEX 变量）"), "source", "message");
        combo(QStringLiteral("解包前校验帧完整性"), "checksum",
              {{QStringLiteral("不校验 (none)"), "none"},
               {QStringLiteral("Modbus CRC16"), "ModbusCRC16"},
               {QStringLiteral("CRC16-CCITT"), "CRC16CCITT"},
               {QStringLiteral("CRC32"), "CRC32"},
               {QStringLiteral("XOR 异或"), "XOR"},
               {QStringLiteral("Sum8 累加和"), "Sum8"}}, "none");

        label(QStringLiteral("字节字段解包映射规则"));
        QJsonArray fieldsArr = p.value("fields").toArray();
        const QList<QPair<QString, QString>> unpackTypes{
            {"uint8", "uint8"}, {"int8", "int8"},
            {"uint16_be (大端)", "uint16_be"}, {"uint16_le (小端)", "uint16_le"},
            {"int16_be (大端)", "int16_be"}, {"int16_le (小端)", "int16_le"},
            {"uint32_be", "uint32_be"}, {"uint32_le", "uint32_le"},
            {"int32_be", "int32_be"}, {"int32_le", "int32_le"},
            {"float_be", "float_be"}, {"float_le", "float_le"},
            {"bool_bit", "bool_bit"}, {"hex (切片)", "hex"},
            {"utf8 (文本)", "utf8"}, {"gbk (中文)", "gbk"}
        };
        for (int idx = 0; idx < fieldsArr.size(); ++idx) {
            const auto fo = fieldsArr[idx].toObject();
            auto *card = new QFrame;
            card->setStyleSheet(QStringLiteral("QFrame { border:1px solid palette(mid); border-radius:5px; padding:4px; }"));
            auto *cl = new QVBoxLayout(card);
            cl->setContentsMargins(6, 6, 6, 6);
            cl->setSpacing(4);
            auto *r1 = new QHBoxLayout;
            auto *fName = new QLineEdit(fo.value("name").toString());
            fName->setPlaceholderText(QStringLiteral("变量名"));
            fName->setEnabled(!locked);
            auto *fType = new QComboBox;
            for (const auto &tp : unpackTypes) fType->addItem(tp.first, tp.second);
            fType->setCurrentIndex(std::max(0, fType->findData(fo.value("type").toString("uint16_be"))));
            fType->setEnabled(!locked);
            auto *delBtn = button(QStringLiteral("×"), QStringLiteral("workflowUnpackDel_%1").arg(idx));
            delBtn->setFixedWidth(26);
            delBtn->setProperty("quiet", true);
            delBtn->setEnabled(!locked && fieldsArr.size() > 1);
            r1->addWidget(fName, 1);
            r1->addWidget(fType, 1);
            r1->addWidget(delBtn);
            cl->addLayout(r1);

            auto *r2 = new QHBoxLayout;
            auto *offSpin = new QSpinBox; offSpin->setRange(0, 65535); offSpin->setPrefix(QStringLiteral("偏移:")); offSpin->setValue(fo.value("offset").toInt(0)); offSpin->setEnabled(!locked);
            auto *scaleEdit = new QLineEdit(QString::number(fo.value("scale").toDouble(1.0), 'g', 8)); scaleEdit->setPlaceholderText(QStringLiteral("×缩放")); scaleEdit->setEnabled(!locked);
            auto *biasEdit = new QLineEdit(QString::number(fo.value("bias").toDouble(0.0), 'g', 8)); biasEdit->setPlaceholderText(QStringLiteral("+偏置")); biasEdit->setEnabled(!locked);
            r2->addWidget(offSpin);
            const QString curT = fo.value("type").toString("uint16_be");
            if (curT == "hex" || curT == "utf8" || curT == "gbk" || curT == "ascii") {
                auto *lenSpin = new QSpinBox; lenSpin->setRange(1, 4096); lenSpin->setPrefix(QStringLiteral("长度:")); lenSpin->setValue(fo.value("length").toInt(4)); lenSpin->setEnabled(!locked);
                r2->addWidget(lenSpin);
                scaleEdit->hide(); biasEdit->hide();
                connect(lenSpin, &QSpinBox::editingFinished, q, [this, idx, lenSpin, id = node.id] {
                    auto *tn = model->node(model->graphId(id)); if (!tn) return;
                    auto arr = tn->parameters.value("fields").toArray();
                    if (idx < arr.size()) { auto o = arr[idx].toObject(); o["length"] = lenSpin->value(); arr[idx] = o; setParameter("fields", arr, id); }
                });
            } else if (curT == "bool_bit") {
                auto *bitSpin = new QSpinBox; bitSpin->setRange(0, 7); bitSpin->setPrefix(QStringLiteral("位:")); bitSpin->setValue(fo.value("bit").toInt(0)); bitSpin->setEnabled(!locked);
                r2->addWidget(bitSpin);
                scaleEdit->hide(); biasEdit->hide();
                connect(bitSpin, &QSpinBox::editingFinished, q, [this, idx, bitSpin, id = node.id] {
                    auto *tn = model->node(model->graphId(id)); if (!tn) return;
                    auto arr = tn->parameters.value("fields").toArray();
                    if (idx < arr.size()) { auto o = arr[idx].toObject(); o["bit"] = bitSpin->value(); arr[idx] = o; setParameter("fields", arr, id); }
                });
            } else {
                r2->addWidget(new QLabel(QStringLiteral("×")));
                r2->addWidget(scaleEdit, 1);
                r2->addWidget(new QLabel(QStringLiteral("+")));
                r2->addWidget(biasEdit, 1);
            }
            cl->addLayout(r2);
            layout->addWidget(card);

            auto updateRow = [this, idx, fName, fType, offSpin, scaleEdit, biasEdit, id = node.id](bool reload) {
                auto *tn = model->node(model->graphId(id)); if (!tn) return;
                auto arr = tn->parameters.value("fields").toArray();
                if (idx >= arr.size()) return;
                auto o = arr[idx].toObject();
                o["name"] = fName->text().trimmed();
                const QString nt = fType->currentData().toString();
                o["type"] = nt;
                o["offset"] = offSpin->value();
                if (nt == "hex" || nt == "utf8" || nt == "gbk" || nt == "ascii") {
                    if (!o.contains("length")) o["length"] = 4;
                    o.remove("scale"); o.remove("bias"); o.remove("bit");
                } else if (nt == "bool_bit") {
                    if (!o.contains("bit")) o["bit"] = 0;
                    o.remove("scale"); o.remove("bias"); o.remove("length");
                } else {
                    bool okS = false, okB = false;
                    const double sc = scaleEdit->text().toDouble(&okS);
                    const double bi = biasEdit->text().toDouble(&okB);
                    if (okS) o["scale"] = sc;
                    if (okB) o["bias"] = bi;
                    o.remove("length"); o.remove("bit");
                }
                arr[idx] = o;
                setParameter("fields", arr, id);
                if (reload) QTimer::singleShot(0, q, [this, id] { if (selected == id) form(); });
            };
            connect(fName, &QLineEdit::editingFinished, q, [updateRow] { updateRow(false); });
            connect(offSpin, &QSpinBox::editingFinished, q, [updateRow] { updateRow(false); });
            connect(scaleEdit, &QLineEdit::editingFinished, q, [updateRow] { updateRow(false); });
            connect(biasEdit, &QLineEdit::editingFinished, q, [updateRow] { updateRow(false); });
            connect(fType, &QComboBox::currentIndexChanged, q, [updateRow](int) { updateRow(true); });
            connect(delBtn, &QPushButton::clicked, q, [this, idx, id = node.id] {
                auto *tn = model->node(model->graphId(id)); if (!tn) return;
                auto arr = tn->parameters.value("fields").toArray();
                if (arr.size() > 1 && idx < arr.size()) {
                    arr.removeAt(idx);
                    setParameter("fields", arr, id);
                    QTimer::singleShot(0, q, [this, id] { if (selected == id) form(); });
                }
            });
        }
        auto *addFieldBtn = button(QStringLiteral("+ 添加解包字段"), "workflowUnpackAddField");
        addFieldBtn->setEnabled(!locked);
        layout->addWidget(addFieldBtn);
        connect(addFieldBtn, &QPushButton::clicked, q, [this, id = node.id] {
            auto *tn = model->node(model->graphId(id)); if (!tn) return;
            auto arr = tn->parameters.value("fields").toArray();
            if (arr.isEmpty()) arr = QJsonArray{QJsonObject{{"name", "tempC"}, {"offset", 3}, {"type", "uint16_be"}, {"scale", 0.1}, {"bias", 0.0}}};
            arr.append(QJsonObject{{"name", QStringLiteral("field%1").arg(arr.size() + 1)}, {"offset", 0}, {"type", "uint16_be"}, {"scale", 1.0}, {"bias", 0.0}});
            setParameter("fields", arr, id);
            QTimer::singleShot(0, q, [this, id] { if (selected == id) form(); });
        });
        label(QStringLiteral("解包后的每个字段将直接写入同名运行变量（如 ${tempC}）。"));
    } else if (type == "regexExtract") {
        line(QStringLiteral("输入文本字段（如 message.text 或 message.textGbk）"), "source", "message.text");
        line(QStringLiteral("正则表达式（带圆括号捕获组）"), "pattern", "Temp=([0-9.]+)C");
        line(QStringLiteral("输出变量名（多个捕获组用英文逗号分隔，如 rssi,ber）"), "variables", "tempC");
        combo(QStringLiteral("捕获值类型转换"), "valueType",
              {{QStringLiteral("智能识别数字/布尔 (auto)"), "auto"},
               {QStringLiteral("强制转为数值 (number)"), "number"},
               {QStringLiteral("保留原始字符串 (string)"), "string"}}, "auto");
        label(QStringLiteral("示例：AT+CSQ 可填 \\+CSQ:\\s*(\\d+),(\\d+) 并输出至 rssi,ber。"));
    } else if (type == "transform") {
        area(QStringLiteral("批量赋值表达式（每行一条：变量名 = 表达式）"), "assignments");
        label(QStringLiteral("支持 + - * / % & | ^ << >> ?: 及 hex(v,2)、hexBytes(v,2)、crc16(hex)、len(x)、round(x,2)、nowMs()、uuid()。"));
    } else if (type == "switch") {
        line(QStringLiteral("判断输入或表达式（如 status 或 cmdCode）"), "source", "status");
        line(QStringLiteral("分支 1 (case1) 匹配值"), "case1", "ok");
        line(QStringLiteral("分支 2 (case2) 匹配值"), "case2", "busy");
        line(QStringLiteral("分支 3 (case3) 匹配值"), "case3", "alarm");
        label(QStringLiteral("按顺序匹配分支 1–3；均不命中或未连线的分支自动流向“默认 (default)”出口。"));
    } else if (type == "forEach") {
        line(QStringLiteral("数组变量路径或列表（如 slaves 或 [1, 2, 3, 4]）"), "source", "items");
        line(QStringLiteral("当前元素变量名"), "itemVariable", "item");
        line(QStringLiteral("当前下标变量名（从 0 开始）"), "indexVariable", "index");
        label(QStringLiteral("循环体末尾需连回此节点；全部元素遍历完毕后从“退出”端口继续。"));
    } else if (type == "assert" || type == "branch") {
        const auto curOp = p.value("operator").toString(p.value("relation").toString("equals"));
        combo(QStringLiteral("比较模式"), "operator",
              {{QStringLiteral("相等 (=)"), "equals"},
               {QStringLiteral("不等 (≠)"), "notEquals"},
               {QStringLiteral("包含子串"), "contains"},
               {QStringLiteral("大于 (>)"), "greater"},
               {QStringLiteral("大于等于 (≥)"), "greaterOrEqual"},
               {QStringLiteral("小于 (<)"), "less"},
               {QStringLiteral("小于等于 (≤)"), "lessOrEqual"},
               {QStringLiteral("正则匹配 (~)"), "regex"},
               {QStringLiteral("字段存在"), "exists"},
               {QStringLiteral("复合布尔表达式 (&& / ||)"), "expression"}},
              "equals", true);
        if (curOp == "expression") {
            area(QStringLiteral("布尔表达式（例如 tempC >= 20 && tempC <= 35 && status == \"ok\"）"), "expression",
                 p.value("expression").toString("tempC >= 20 && tempC <= 35"));
        } else {
            line(type == "assert" ? QStringLiteral("输入字段") : QStringLiteral("运行变量"),
                 type == "assert" ? "source" : "variable");
            if (curOp != "exists")
                line(QStringLiteral("期望值"), "expected");
        }
        if (type == "assert") addRetryAndNoteSection();
        label(type == "branch"
                  ? QStringLiteral("通过 / 不通过是正常分支；错误出口用于参数或执行错误。")
                  : QStringLiteral("显示实际值与期望值；不通过沿错误出口处理，未连接则失败结束。"));
    } else if (type == "extract") {
        line(QStringLiteral("输入变量"), "source");
        line(QStringLiteral("JSON 字段路径"), "path");
        line(QStringLiteral("输出变量"), "variable");
        label(QStringLiteral("字段缺失时明确失败；凭据在结果、日志、变量和导出中遮蔽。"));
    } else if (type == "loop") {
        line(QStringLiteral("最大循环次数"), "count");
        label(QStringLiteral("循环内可通过 ${loop.iteration} (1..N) 或 ${loop.index} (0..N-1) 读取轮次。"));
    } else if (type == "delay") {
        line(QStringLiteral("等待时间 / ms"), "duration");
    } else if (type == "variable") {
        line(QStringLiteral("变量名称"), "variable");
        combo(QStringLiteral("变量类型"), "valueType",
              {{QStringLiteral("字符串"), "string"},
               {QStringLiteral("数字"), "number"},
               {QStringLiteral("布尔"), "bool"},
               {QStringLiteral("JSON 对象/数组"), "json"},
               {QStringLiteral("表达式求值"), "expression"}},
              "string");
        line(QStringLiteral("变量值 / 表达式"), "value");
    } else if (type == "log") {
        area(QStringLiteral("步骤日志内容（支持 ${变量} 与 ${表达式}）"), "text");
    } else if (type == "close") {
        combo(QStringLiteral("关闭资源类型（留空自动识别）"), "resource",
              {{QStringLiteral("自动识别句柄资源"), ""},
               {QStringLiteral("串口 / TCP / UDP"), "raw"},
               {QStringLiteral("WebSocket"), "ws"}}, "");
        handleField(QStringLiteral("目标资源句柄 (handle)"));
        line(QStringLiteral("WebSocket 关闭码"), "code");
        line(QStringLiteral("关闭原因"), "reason");
        label(QStringLiteral("释放借用租约时保留原始连接；流程拥有的连接关闭并释放。"));
    } else {
        label(type == "start" ? QStringLiteral("显式运行后，从此处启动不可变执行快照。")
                              : QStringLiteral("流程结束，自动释放所有流程拥有的资源，保留借用连接。"));
    }
    layout->addStretch();
    parameters->setWidget(body);
}

void WorkflowPage::Impl::runtime() {
    const bool active = runner->active() || runningSuite;
    const bool paused = runner->state() == WorkflowRunState::Paused;
    model->setLocked(active);
    for (auto *b : {run, save, templates, open, exportFile, autoLayoutBtn,
                    newProjectBtn, editProjectMetaBtn, addFlowBtn, saveLibBtn, runSuiteBtn, delLibBtn}) {
        if (b) b->setEnabled(!active);
    }
    if (projectCombo) projectCombo->setEnabled(!active);
    if (libraryList) libraryList->setEnabled(!active);
    stepBtn->setEnabled(!active || paused);
    testNodeBtn->setEnabled(!active && !selected.isEmpty());
    reportBtn->setEnabled(!active && !runner->logs().isEmpty());
    title->setEnabled(!active);
    palette->setEnabled(!active);
    if (initVarsTable) initVarsTable->setEnabled(!active);
    undo->setEnabled(!active && scene->undoStack().canUndo());
    redo->setEnabled(!active && scene->undoStack().canRedo());
    copy->setEnabled(!active && !scene->selectedItems().isEmpty());
    remove->setEnabled(!active && !scene->selectedItems().isEmpty());
    pause->setEnabled(active);
    stop->setEnabled(active);
    pause->setText(paused ? QStringLiteral("继续执行") : QStringLiteral("暂停后续步骤"));
    for (auto *action : view->actions()) {
        bool mutation = false;
        for (const auto &key : action->shortcuts())
            if (key == QKeySequence::Undo || key == QKeySequence::Redo || key == QKeySequence::Delete ||
                key == QKeySequence::Paste || key == QKeySequence(Qt::CTRL | Qt::Key_D))
                mutation = true;
        if (mutation)
            action->setEnabled(!active);
    }
    QString state;
    switch (runner->state()) {
    case WorkflowRunState::Idle:
        state = QStringLiteral("尚未运行");
        break;
    case WorkflowRunState::Running:
        state = QStringLiteral("执行中 · 当前步骤仍按截止时间运行");
        break;
    case WorkflowRunState::Paused:
        state = runner->nextNodeId().isEmpty()
                    ? QStringLiteral("已暂停后续步骤 · 当前操作继续")
                    : QStringLiteral("断点/单步已暂停 · 下一节点：%1")
                          .arg(model->node(model->graphId(runner->nextNodeId()))
                                   ? model->node(model->graphId(runner->nextNodeId()))->title
                                   : runner->nextNodeId());
        break;
    case WorkflowRunState::Completed:
        state = QStringLiteral("已完成");
        break;
    case WorkflowRunState::Failed:
        state = QStringLiteral("执行失败 · 查看节点结果");
        break;
    case WorkflowRunState::Stopped:
        state = QStringLiteral("已停止 · 后续步骤已取消");
        break;
    }
    status->setText(state);
    status->setToolTip(state);
    resource->setText(redactText(runner->resourceSummary(), secrets()));
    resource->setToolTip(resource->text());
    auto r = runner->result(selected);
    auto values = secrets();
    QString content;
    if (selected.isEmpty())
        content = QStringLiteral("选择节点查看上次结果。");
    else if (r.state == WorkflowNodeState::Pending)
        content = QStringLiteral("这个节点尚未执行。运行后可查看响应、状态与错误详情。");
    else
        content =
            QStringLiteral("%1 · %2 ms\n运行 %3\n节点 %4\n\n%5\n\n%6")
                .arg(nodeState(r.state))
                .arg(r.elapsedMs)
                .arg(runner->runId(), selected, redactText(r.detail, values), preview(r.output, values));
    result->setPlainText(content);
    resultStatus->setText(r.state == WorkflowNodeState::Pending ? QStringLiteral("尚未执行") :
        nodeState(r.state) + QStringLiteral(" · %1 ms").arg(r.elapsedMs) +
        (r.output.contains("status") ? QStringLiteral(" · HTTP %1").arg(r.output.value("status").toInt()) : QString()));
    resultStatus->setStyleSheet(r.state == WorkflowNodeState::Failed
        ? QStringLiteral("color:%1").arg(dark ? "#ef7e7e" : "#a93731") : QString());
    resultStatus->setToolTip(QStringLiteral("运行 %1\n节点 %2").arg(runner->runId(), selected));
    resultDetail->setText(redactText(r.detail.left(2048), values));
    const bool http = r.output.contains("status") && r.output.contains("headers");
    const bool message = r.output.contains("bytesBase64");
    responseTabs->setTabVisible(0, http || message);
    responseTabs->setTabVisible(1, http);
    if (http) {
        responseTabs->setTabText(0, QStringLiteral("Body"));
        responseBody->setPlainText(preview(r.output.value("body"), values));
        responseHeaders->setPlainText(preview(r.output.value("headers"), values));
    } else if (message) {
        const bool binary = r.output.value("binary").toBool();
        responseTabs->setTabText(0, binary ? QStringLiteral("HEX") : QStringLiteral("消息"));
        if (binary) {
            const auto encoded = r.output.value("bytesBase64").toString();
            const auto bytes = redact(encoded.left(21844), "bytesBase64", values).toString();
            responseBody->setPlainText(bytes.startsWith('[') ? bytes :
                QStringLiteral("总长度 %1 字节 · 最多显示前 4095 字节\n\n%2")
                    .arg(r.output.value("length").toInt())
                    .arg(QString::fromLatin1(QByteArray::fromBase64(bytes.left(5460).toLatin1()).toHex(' '))));
        } else {
            responseBody->setPlainText(preview(r.output.value("text"), values));
        }
        responseHeaders->clear();
    } else {
        responseBody->clear();
        responseHeaders->clear();
    }
    scene->update();
    view->viewport()->update();
}

void WorkflowPage::Impl::records() {
    auto entries = runner->logs();
    const int max = std::min(model->document().limits.maxLogEntries, 2000);
    int begin = std::max(0, int(entries.size()) - max);
    auto values = secrets();
    if (displayedRun != runner->runId()) {
        displayedRun = runner->runId();
        logs->removeRows(0, logs->rowCount());
        hasLastLog = false;
    }
    if (hasLastLog) {
        bool found = false;
        for (int i = int(entries.size()) - 1; i >= begin; --i) {
            const auto &e = entries[i];
            if (e.timestampMs == lastLog.timestampMs && e.nodeId == lastLog.nodeId &&
                e.status == lastLog.status && e.detail == lastLog.detail) {
                begin = i + 1;
                found = true;
                break;
            }
        }
        if (!found)
            logs->removeRows(0, logs->rowCount());
    }
    for (int i = begin; i < entries.size(); ++i) {
        const auto &entry = entries[i];
        QList<QStandardItem *> row;
        for (const auto &text :
             QStringList{QDateTime::fromMSecsSinceEpoch(entry.timestampMs).toString("HH:mm:ss.zzz"),
                         entry.nodeTitle, entry.status, redactText(entry.detail.left(2048), values),
                         QString::number(entry.elapsedMs) + " ms"}) {
            auto *item = new QStandardItem(text);
            item->setToolTip(text);
            row.append(item);
        }
        row[0]->setData(entry.nodeId, Qt::UserRole);
        logs->appendRow(row);
    }
    if (logs->rowCount() > max)
        logs->removeRows(0, logs->rowCount() - max);
    if (!entries.isEmpty()) {
        lastLog = entries.last();
        hasLastLog = true;
    }
    logTabs->setTabText(0, QStringLiteral("运行记录 %1").arg(logs->rowCount()));
    recordTab->setText(logTabs->tabText(0));
    if (logs->rowCount())
        logView->scrollToBottom();
    runtime();
}

void WorkflowPage::Impl::variableRows() {
    auto object = runner->variables();
    auto values = secrets();
    variables->removeRows(0, variables->rowCount());
    int count = 0;
    for (auto it = object.constBegin(); it != object.constEnd() && count < 1024; ++it, ++count) {
        const auto v = it.value();
        QString type = v.isObject()   ? "object"
                       : v.isArray()  ? "array"
                       : v.isBool()   ? "bool"
                       : v.isDouble() ? "number"
                       : v.isString() ? "string"
                                      : "null";
        variables->appendRow({new QStandardItem(it.key()), new QStandardItem(type),
                              new QStandardItem(preview(v, values, it.key()).left(4096))});
    }
    logTabs->setTabText(1, QStringLiteral("运行变量 %1").arg(variables->rowCount()));
    variableTab->setText(logTabs->tabText(1));
    runtime();
}

void WorkflowPage::autoLayout() {
    if (d->runner->active())
        return;
    auto before = document(), after = before;
    if (after.nodes.isEmpty())
        return;
    autoLayoutWorkflow(&after, true);
    d->mutate(
        QStringLiteral("自动整理布局"),
        [this, before] { d->model->setDocument(before); d->view->viewport()->update(); },
        [this, after] { d->model->setDocument(after); d->view->zoomFitAll(); d->view->viewport()->update(); });
    d->message(QStringLiteral("已按执行拓扑自动排列节点，可 Ctrl+Z 撤销恢复。"));
}

void WorkflowPage::toggleSelectedBreakpoint() {
    if (d->selected.isEmpty())
        return;
    d->runner->toggleBreakpoint(d->selected);
    d->form();
    d->scene->update();
    d->view->viewport()->update();
}

void WorkflowPage::validateFlow() {
    if (auto *focused = QApplication::focusWidget())
        focused->clearFocus();
    auto issues = document().validate();
    if (issues.isEmpty()) {
        d->message(QStringLiteral("检查通过：顺序、连线与基础参数有效。"));
        return;
    }
    auto first = issues.first();
    for (const auto &i : issues)
        if (!i.nodeId.isEmpty()) {
            first = i;
            break;
        }
    d->message(QStringLiteral("%1（%2 项问题）").arg(first.message).arg(issues.size()));
    if (!first.nodeId.isEmpty()) {
        selectNode(first.nodeId);
        if (auto *field = d->parameters->findChild<QWidget *>("workflowParam_" + first.field)) {
            for (auto *parent = field->parentWidget(); parent; parent = parent->parentWidget())
                if (auto *section = dynamic_cast<FoldSection *>(parent)) section->expand();
            d->parameters->ensureWidgetVisible(field);
            field->setFocus();
        }
    }
}

void WorkflowPage::Impl::startNextSuiteWorkflow() {
    if (!runningSuite || suiteCurrentIdx < 0 || suiteCurrentIdx >= suiteQueue.size()) {
        runningSuite = false;
        runtime();
        return;
    }
    const QString flowFile = suiteQueue[suiteCurrentIdx];
    QString why;
    if (!q->loadFile(flowFile, &why)) {
        ++suiteFailCount;
        ++suiteCurrentIdx;
        if (suiteCurrentIdx < suiteQueue.size())
            QTimer::singleShot(25, q, [this] { startNextSuiteWorkflow(); });
        else {
            runningSuite = false;
            message(QStringLiteral("工程套件执行完毕：通过 %1，失败 %2（加载失败：%3）")
                        .arg(suitePassCount).arg(suiteFailCount).arg(why));
            runtime();
        }
        return;
    }
    refreshLibraryList();
    const auto snapshot = q->document();
    if (!snapshot.validate().isEmpty() || (prepare && !prepare(snapshot, &why)) || !runner->start(snapshot, &why)) {
        ++suiteFailCount;
        ++suiteCurrentIdx;
        if (suiteCurrentIdx < suiteQueue.size())
            QTimer::singleShot(25, q, [this] { startNextSuiteWorkflow(); });
        else {
            const int total = suiteQueue.size();
            runningSuite = false;
            suiteQueue.clear();
            message(QStringLiteral("工程套件执行完毕：共 %1 条流程，通过 %2，失败 %3")
                        .arg(total).arg(suitePassCount).arg(suiteFailCount));
            runtime();
        }
        return;
    }
    message(QStringLiteral("正在执行工程套件 (%1/%2)：%3")
                .arg(suiteCurrentIdx + 1)
                .arg(suiteQueue.size())
                .arg(snapshot.name));
    logPanel->setMaximumHeight(QWIDGETSIZE_MAX);
    logPanel->setMinimumHeight(140);
    logTabs->show();
    collapse->setText(QStringLiteral("折叠"));
    runtime();
}

void WorkflowPage::runProjectSuite() {
    if (d->runner->active() || d->runningSuite)
        return;
    if (auto *focus = QApplication::focusWidget())
        focus->clearFocus();
    if (!d->path.isEmpty() && isDirty()) {
        QString ignore;
        saveFile(d->path, &ignore);
    }
    auto entries = listSavedWorkflows();
    std::sort(entries.begin(), entries.end(), [](const SavedWorkflowInfo &a, const SavedWorkflowInfo &b) {
        return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
    });
    if (entries.isEmpty()) {
        d->message(QStringLiteral("当前工程还没有已保存的工作流，请先点击“存入”或“+流程”添加测试脚本。"));
        return;
    }
    d->suiteQueue.clear();
    for (const auto &e : entries)
        d->suiteQueue.append(e.path);
    d->suiteCurrentIdx = 0;
    d->suitePassCount = 0;
    d->suiteFailCount = 0;
    d->runningSuite = true;
    d->startNextSuiteWorkflow();
}

void WorkflowPage::startRun() {
    if (d->runner->active())
        return;
    if (auto *focus = QApplication::focusWidget())
        focus->clearFocus();
    const auto snapshot = document();
    auto issues = snapshot.validate();
    if (!issues.isEmpty()) {
        validateFlow();
        return;
    }
    QString why;
    if (d->prepare && !d->prepare(snapshot, &why)) {
        d->message(why.isEmpty() ? QStringLiteral("运行资源准备被拒绝；当前流程未启动。") : why);
        return;
    }
    if (!d->runner->start(snapshot, &why)) {
        d->message(why);
        return;
    }
    d->message({});
    d->logPanel->setMaximumHeight(QWIDGETSIZE_MAX);
    d->logPanel->setMinimumHeight(140);
    d->logTabs->show();
    d->collapse->setText(QStringLiteral("折叠"));
    d->runtime();
}

void WorkflowPage::stepOverRun() {
    if (auto *focus = QApplication::focusWidget())
        focus->clearFocus();
    if (d->runner->active()) {
        QString why;
        if (!d->runner->stepOver({}, &why) && !why.isEmpty())
            d->message(why);
        return;
    }
    const auto snapshot = document();
    if (!snapshot.validate().isEmpty()) {
        validateFlow();
        return;
    }
    QString why;
    if (d->prepare && !d->prepare(snapshot, &why)) {
        d->message(why.isEmpty() ? QStringLiteral("运行资源准备被拒绝；当前流程未启动。") : why);
        return;
    }
    if (!d->runner->stepOver(snapshot, &why)) {
        d->message(why);
        return;
    }
    d->message({});
    d->logPanel->setMaximumHeight(QWIDGETSIZE_MAX);
    d->logPanel->setMinimumHeight(140);
    d->logTabs->show();
    d->collapse->setText(QStringLiteral("折叠"));
    d->runtime();
}

void WorkflowPage::testSelectedNode() {
    if (d->runner->active() || d->selected.isEmpty())
        return;
    if (auto *focus = QApplication::focusWidget())
        focus->clearFocus();
    const auto snapshot = document();
    QString why;
    if (!d->runner->startFromNode(snapshot, d->selected, d->lastRunVariables, true, &why)) {
        d->message(why);
        return;
    }
    d->message(QStringLiteral("正在单独试跑节点：%1").arg(d->selected));
    d->logPanel->setMaximumHeight(QWIDGETSIZE_MAX);
    d->logPanel->setMinimumHeight(140);
    d->logTabs->show();
    d->collapse->setText(QStringLiteral("折叠"));
    d->runtime();
}

void WorkflowPage::runFromSelectedNode() {
    if (d->runner->active() || d->selected.isEmpty())
        return;
    if (auto *focus = QApplication::focusWidget())
        focus->clearFocus();
    const auto snapshot = document();
    if (!snapshot.validate().isEmpty()) {
        validateFlow();
        return;
    }
    QString why;
    if (d->prepare && !d->prepare(snapshot, &why)) {
        d->message(why.isEmpty() ? QStringLiteral("运行资源准备被拒绝；当前流程未启动。") : why);
        return;
    }
    if (!d->runner->startFromNode(snapshot, d->selected, d->lastRunVariables, false, &why)) {
        d->message(why);
        return;
    }
    d->message({});
    d->logPanel->setMaximumHeight(QWIDGETSIZE_MAX);
    d->logPanel->setMinimumHeight(140);
    d->logTabs->show();
    d->collapse->setText(QStringLiteral("折叠"));
    d->runtime();
}

bool WorkflowPage::saveToLibrary(QString *savedPath, QString *error) {
    if (d->runner->active()) {
        if (error) *error = QStringLiteral("运行中不能保存流程。");
        return false;
    }
    QString baseName = document().name.trimmed();
    static const QRegularExpression unsafeChars(QStringLiteral("[\\\\/:*?\"<>|]+"));
    baseName.replace(unsafeChars, QStringLiteral("_"));
    if (baseName.isEmpty()) baseName = QStringLiteral("workflow");
    const QString target = workflowLibraryDirectory() + "/" + baseName + ".pbflow.json";
    if (!saveFile(target, error))
        return false;
    if (savedPath) *savedPath = target;
    return true;
}

bool WorkflowPage::exportReport(const QString &reportPath, QString *error) const {
    if (error) error->clear();
    const auto doc = document();
    const auto entries = d->runner->logs();
    const auto sec = d->secrets();
    const QString outcome = d->runner->state() == WorkflowRunState::Completed ? QStringLiteral("通过 (PASSED)")
                          : d->runner->state() == WorkflowRunState::Failed    ? QStringLiteral("失败 (FAILED)")
                          : d->runner->state() == WorkflowRunState::Stopped   ? QStringLiteral("手动停止 (STOPPED)")
                                                                              : QStringLiteral("未完成");
    qint64 totalMs = 0;
    for (const auto &e : entries) totalMs += e.elapsedMs;
    const QString generatedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
    const QJsonObject safeVars = redact(d->runner->variables(), {}, sec).toObject();

    QByteArray outBytes;
    if (reportPath.endsWith(".md", Qt::CaseInsensitive)) {
        QString md;
        md += QStringLiteral("# PortBridge 自动化联调报告：%1\n\n").arg(redactText(doc.name, sec));
        md += QStringLiteral("- **运行状态**：%1\n").arg(outcome);
        md += QStringLiteral("- **运行标识**：`%1`\n").arg(d->runner->runId());
        md += QStringLiteral("- **生成时间**：%1\n").arg(generatedAt);
        md += QStringLiteral("- **步骤总数 / 累计节点耗时**：%1 步 / %2 ms\n\n").arg(entries.size()).arg(totalMs);
        if (!doc.description.isEmpty())
            md += QStringLiteral("> %1\n\n").arg(redactText(doc.description, sec));
        md += QStringLiteral("## 一、步骤执行明细\n\n");
        md += QStringLiteral("| 序号 | 时间 | 节点名称 | 状态 | 耗时 | 结果详情（敏感信息已脱敏） |\n");
        md += QStringLiteral("| :---: | :--- | :--- | :---: | :---: | :--- |\n");
        for (int i = 0; i < entries.size(); ++i) {
            const auto &e = entries[i];
            QString det = redactText(e.detail.left(512), sec).replace('\n', ' ').replace('|', '/');
            md += QStringLiteral("| %1 | %2 | %3 | %4 | %5 ms | %6 |\n")
                      .arg(i + 1)
                      .arg(QDateTime::fromMSecsSinceEpoch(e.timestampMs).toString("HH:mm:ss.zzz"),
                           redactText(e.nodeTitle, sec), e.status)
                      .arg(e.elapsedMs)
                      .arg(det);
        }
        md += QStringLiteral("\n## 二、最终运行变量快照（脱敏）\n\n```json\n%1\n```\n")
                  .arg(QString::fromUtf8(QJsonDocument(safeVars).toJson(QJsonDocument::Indented)));
        outBytes = md.toUtf8();
    } else {
        const bool pass = d->runner->state() == WorkflowRunState::Completed;
        QString html = QStringLiteral(
            "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">"
            "<title>PortBridge 联调报告 - %1</title>"
            "<style>"
            "body{font-family:'Segoe UI',system-ui,sans-serif;background:#f5f7f9;color:#1d272b;margin:0;padding:32px;}"
            ".card{max-width:1040px;margin:0 auto;background:#fff;border:1px solid #d8e1e6;border-radius:10px;padding:28px;box-shadow:0 4px 16px rgba(0,0,0,.04);}"
            "h1{margin:0 0 8px;font-size:22px;} .meta{color:#5e7178;font-size:13px;margin-bottom:20px;}"
            ".badge{display:inline-block;padding:4px 10px;border-radius:5px;font-weight:600;font-size:12px;background:%2;color:%3;}"
            "table{width:100%;border-collapse:collapse;margin:16px 0 24px;font-size:13px;}"
            "th,td{text-align:left;padding:9px 10px;border-bottom:1px solid #e6edf0;vertical-align:top;}"
            "th{background:#f0f4f7;color:#4a5d64;font-weight:600;}"
            "pre{background:#192226;color:#e3ecef;padding:14px;border-radius:7px;overflow-x:auto;font-size:12px;}"
            "</style></head><body><div class=\"card\">"
            "<h1>%1 <span class=\"badge\">%4</span></h1>"
            "<div class=\"meta\">运行 ID：%5 &nbsp;|&nbsp; 生成时间：%6 &nbsp;|&nbsp; 执行步骤：%7 &nbsp;|&nbsp; 累计节点耗时：%8 ms</div>")
            .arg(htmlEscape(redactText(doc.name, sec)),
                 pass ? "#e3f7ec" : "#fdeaea",
                 pass ? "#0e6b3a" : "#a61d24",
                 htmlEscape(outcome),
                 htmlEscape(d->runner->runId()),
                 htmlEscape(generatedAt))
            .arg(entries.size())
            .arg(totalMs);
        if (!doc.description.isEmpty())
            html += QStringLiteral("<p>%1</p>").arg(htmlEscape(redactText(doc.description, sec)));
        html += QStringLiteral("<h2>步骤执行记录</h2><table><thead><tr><th>#</th><th>时间</th><th>节点</th><th>状态</th><th>耗时</th><th>详情（已遮蔽敏感凭据）</th></tr></thead><tbody>");
        for (int i = 0; i < entries.size(); ++i) {
            const auto &e = entries[i];
            html += QStringLiteral("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5 ms</td><td>%6</td></tr>")
                        .arg(i + 1)
                        .arg(htmlEscape(QDateTime::fromMSecsSinceEpoch(e.timestampMs).toString("HH:mm:ss.zzz")),
                             htmlEscape(redactText(e.nodeTitle, sec)),
                             htmlEscape(e.status))
                        .arg(e.elapsedMs)
                        .arg(htmlEscape(redactText(e.detail.left(1024), sec)));
        }
        html += QStringLiteral("</tbody></table><h2>运行变量快照（已脱敏）</h2><pre>%1</pre></div></body></html>")
                    .arg(htmlEscape(QString::fromUtf8(QJsonDocument(safeVars).toJson(QJsonDocument::Indented))));
        outBytes = html.toUtf8();
    }

    QSaveFile f(reportPath);
    if (!f.open(QIODevice::WriteOnly) || f.write(outBytes) != outBytes.size() || !f.commit()) {
        if (error) *error = QStringLiteral("无法写入测试报告：%1").arg(f.errorString());
        return false;
    }
    return true;
}

void WorkflowPage::setDarkTheme(bool dark) {
    d->dark = dark;
    setProperty("darkTheme", dark);
    const auto theme = design::soft::colors(dark);
    const QString panel = theme.surface.name(), side = theme.side.name(), ink = theme.ink.name(),
                  muted = theme.muted.name(), line = theme.border.name(), accent = theme.accent.name();
    design::soft::enable(this, dark);
    setStyleSheet(design::soft::restyle(
        QStringLiteral(
            "QWidget#workflowPage { background:%1; color:%2; } QWidget { color:%2; font-size:13px; } "
            "QLabel { font-size:13px; } QWidget#workflowHeading { background:%1; border-bottom:1px solid %4; } "
            "QWidget#workflowExecution { background:%1; border-top:1px solid %4; } "
            "QWidget#workflowPalettePanel, QWidget#workflowInspector, QWidget#workflowToolbar, "
            "QWidget#workflowParameterBody { background:%3; } QWidget#workflowToolbar { border-bottom:1px solid %4; } "
            "QLabel[muted=\"true\"], QLabel#workflowResource, QLabel#workflowRunStatus { color:%6; font-size:12px; } "
            "QLabel#workflowEyebrow { color:%6; font-size:11px; letter-spacing:1px; } "
            "QLabel#workflowSaveState { color:%6; border:1px solid %4; border-radius:3px; padding:2px 6px; font-size:12px; } "
            "QFrame[divider=\"true\"] { background:%4; border:0; } "
            "QLabel#workflowInspectorHeading, QLabel#workflowLibraryTitle, QLabel#workflowProjectTitle, QLabel#workflowInspectorLabel { font-size:14px; font-weight:600; } "
            "QLabel#workflowInspectorMeta { font-size:12px; color:%6; } QLabel#workflowInspectorIcon { background:%1; border-radius:5px; padding:7px; } "
            "QLabel#workflowInspectorFooter { font-size:12px; color:%5; border-top:1px solid %4; } "
            "QLabel#workflowResultStatus { color:%5; font-size:14px; font-weight:600; } "
            "QLineEdit,QPlainTextEdit,QComboBox,QSpinBox,QListWidget { background:%1; color:%2; border:1px solid %4; border-radius:4px; padding:4px 6px; min-height:20px; font-size:13px; placeholder-text-color:%6; selection-background-color:%5; selection-color:%3; } "
            "QLineEdit#workflowTitle { border:0; background:transparent; padding:0; font-size:18px; font-weight:600; } "
            "QLineEdit#workflowTitle:focus { border-bottom:1px solid %5; } "
            "QTreeWidget#workflowPalette { background:transparent; border:0; padding:0; outline:0; } "
            "QTableView, QTableWidget { background:%1; color:%2; border:0; gridline-color:%4; selection-background-color:%4; selection-color:%2; } "
            "QPushButton { background:transparent; border:1px solid %4; border-radius:5px; padding:4px 10px; color:%2; font-size:13px; } "
            "QPushButton:hover { background:%4; border-color:%5; } QPushButton:focus, QLineEdit:focus, QComboBox:focus { border:1px solid %5; } "
            "QPushButton[quiet=\"true\"] { border:0; padding:4px 6px; color:%6; } QPushButton[quiet=\"true\"]:hover { color:%2; background:%4; } "
            "QPushButton[section=\"true\"] { border:0; border-top:1px solid %4; border-radius:0; text-align:left; padding:10px 0; color:%6; } "
            "QPushButton[viewTab=\"true\"] { border:0; border-bottom:2px solid transparent; border-radius:0; color:%6; padding:7px 4px; } "
            "QPushButton[viewTab=\"true\"]:checked { color:%2; border-bottom-color:%5; } "
            "QPushButton[primary=\"true\"] { background:%5; color:%8; font-weight:600; padding:6px 22px; } QPushButton:disabled { color:%6; } "
            "QLabel#workflowIssue { background:%3; color:%7; border-bottom:1px solid %4; } "
            "QHeaderView::section { background:%1; color:%6; border:0; border-bottom:1px solid %4; padding:7px; font-size:13px; } "
            "QTabWidget::pane { border:0; } QTabBar::tab { background:transparent; color:%6; padding:9px 12px; border-bottom:2px solid transparent; font-size:14px; } "
            "QTabBar::tab:selected { color:%2; border-bottom:2px solid %5; } QSplitter::handle { background:%4; } QSplitter::handle:hover { background:%5; } "
            "QScrollArea { border:0; } QCheckBox { spacing:7px; } "
            "QScrollBar:vertical { background:transparent; width:6px; margin:0; } QScrollBar::handle:vertical { background:%4; min-height:32px; border-radius:3px; } "
            "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical { height:0; } QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical { background:transparent; }")
            .arg(panel, ink, side, line, accent, muted, theme.error.name(), theme.accentInk.name()), dark) + design::soft::chrome(dark));

    for (const auto &entry : QList<QPair<const char *, design::Icon>>{
        {"workflowRun", design::Icon::Send}, {"workflowPaletteToggle", design::Icon::Plus},
        {"workflowInspectorToggle", design::Icon::Menu}, {"workflowUndo", design::Icon::Reset},
        {"workflowRedo", design::Icon::Right}, {"workflowDuplicate", design::Icon::Copy},
        {"workflowDelete", design::Icon::Trash}, {"workflowValidate", design::Icon::Check},
        {"workflowImport", design::Icon::Import}, {"workflowExport", design::Icon::Export},
        {"workflowPause", design::Icon::Pause}, {"workflowStop", design::Icon::Stop},
        {"workflowAutoLayout", design::Icon::Workflow}, {"workflowToggleBreakpoint", design::Icon::Record},
        {"workflowStepOver", design::Icon::Right}}) {
        if (auto *btn = findChild<QPushButton *>(entry.first)) {
            btn->setIcon(design::icon(entry.second, QColor(entry.first == QStringLiteral("workflowRun") ? theme.accentInk : theme.muted), 14));
            btn->setIconSize({14, 14});
        }
    }
    d->palette->viewport()->update();
    d->updateDocumentUi();
    d->form();
    d->runtime();
    d->view->resetCachedContent();
    for (auto id : d->model->allNodeIds()) {
        if (auto *object = d->scene->nodeGraphicsObject(id)) {
            object->setCacheMode(QGraphicsItem::NoCache);
            object->update();
        }
    }
    d->scene->update();
}

void WorkflowPage::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    bool compact = width() < 1120;
    if (compact != d->compact) {
        d->compact = compact;
        if (compact)
            d->palettePanel->hide();
        else
            d->palettePanel->show();
    }
    if (width() < 850) {
        d->palettePanel->hide();
        d->inspector->hide();
    }
    if (d->logTabs->isHidden())
        d->vertical->setSizes({std::max(200, d->vertical->height() - 44), 44});
    if (height() < 800 && d->logTabs->isVisible() && d->logPanel->height() > 164)
        d->vertical->setSizes({std::max(200, d->editor->height() + d->logPanel->height() - 164), 164});
}

bool WorkflowPage::setDocument(const WorkflowDocument &doc, QString *error) {
    if (d->runner->active()) {
        if (error)
            *error = QStringLiteral("运行中不能替换流程；请先停止。");
        return false;
    }
    if (doc.nodes.size() > 256 || doc.edges.size() > 512) {
        if (error)
            *error = QStringLiteral("流程超过 256 节点或 512 连线上限。");
        return false;
    }
    for (const auto &issue : doc.validate())
        if (issue.field == "type" || issue.field == "parameters" || issue.field == "limits" ||
            issue.field == "id" || issue.field == "title") {
            if (error)
                *error = issue.message;
            return false;
        }
    d->scene->undoStack().clear();
    d->model->forgetHistory();
    d->historyEstimate = 0;
    d->historyCount = 0;
    d->selected = {};
    d->model->setDocument(doc);
    d->syncInitVarsTable();
    d->form();
    d->runtime();
    QString focus;
    for (const auto &n : doc.nodes)
        if (n.type == "http" || n.type == "sendWait" || n.type == "forEach") {
            focus = n.id;
            break;
        }
    if (focus.isEmpty() && !doc.nodes.isEmpty())
        focus = doc.nodes.first().id;
    QTimer::singleShot(0, this, [this, focus] {
        d->view->setupScale(.85);
        if (!focus.isEmpty())
            selectNode(focus);
    });
    return true;
}

bool WorkflowPage::loadFile(const QString &filename, QString *error) {
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法打开工作流：%1").arg(file.errorString());
        return false;
    }
    if (file.size() > 16 * 1024 * 1024) {
        if (error)
            *error = QStringLiteral("文件超过 16 MiB 导入上限。");
        return false;
    }
    QJsonParseError parse;
    auto json = QJsonDocument::fromJson(file.readAll(), &parse);
    if (!json.isObject()) {
        if (error)
            *error = QStringLiteral("工作流 JSON 无效：%1").arg(parse.errorString());
        return false;
    }
    if (json.object().value("prototypeOnly").toBool()) {
        if (error)
            *error = QStringLiteral(
                "这是设计原型文件，不能执行。请选择正式模板重新创建流程并保存为 .pbflow.json。");
        return false;
    }
    WorkflowDocument doc;
    if (!WorkflowDocument::fromJson(json.object(), &doc, error))
        return false;
    if (!setDocument(doc, error))
        return false;
    d->path = filename;
    d->saved = doc.toJson();
    d->message(QStringLiteral("已导入流程，未执行通信；请检查参数和资源。"));
    d->updateDocumentUi();
    return true;
}

bool WorkflowPage::saveFile(const QString &filename, QString *error) {
    if (d->runner->active()) {
        if (error)
            *error = QStringLiteral("运行中不能保存或导出可编辑流程。");
        return false;
    }
    if (auto *focused = QApplication::focusWidget())
        focused->clearFocus();
    QString targetPath = filename;
    if (!targetPath.endsWith(".pbflow.json", Qt::CaseInsensitive))
        targetPath += ".pbflow.json";
    auto object = document().toJson();
    auto safe = redact(object, {}, d->secrets()).toObject();
    auto bytes = QJsonDocument(safe).toJson(QJsonDocument::Indented);
    if (bytes.size() > 16 * 1024 * 1024) {
        if (error)
            *error = QStringLiteral("流程超过 16 MiB 保存上限。");
        return false;
    }
    QDir().mkpath(QFileInfo(targetPath).absolutePath());
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("无法保存工作流：%1").arg(file.errorString());
        return false;
    }
    d->path = targetPath;
    d->saved = object;
    d->updateDocumentUi();
    d->message(
        object == safe
            ? QStringLiteral("已保存工作流。")
            : QStringLiteral("已保存工作流，字面凭据已遮蔽。重新打开后请使用 ${变量} 或重新输入凭据。"));
    return true;
}

bool WorkflowPage::applyTemplate(const QString &key) {
    if (d->runner->active())
        return false;
    auto before = document(), after = WorkflowDocument::templateDocument(key);
    if (key == "blank") {
        after.nodes.clear();
        after.edges.clear();
    }
    if (key == "login") {
        after.description = QStringLiteral("获取凭据，建立消息订阅，验证设备响应。");
        for (int i = 0; i < after.nodes.size(); ++i) {
            auto &n = after.nodes[i];
            n.position = i < 4 ? QPointF(i ? 210 + (i - 1) * 280 : 36, i ? 96 : 124)
                               : QPointF(i == 7 ? 36 : 210 + (6 - i) * 280, i == 7 ? 364 : 336);
        }
    }
    if (key == "udp")
        after.description = QStringLiteral("使用明确连接资源，发送指令并校验响应。");
    d->mutate(
        QStringLiteral("应用模板"),
        [this, before] {
            d->model->setDocument(before);
            d->selected = {};
            d->syncInitVarsTable();
            d->form();
        },
        [this, after] {
            d->model->setDocument(after);
            d->selected = {};
            d->syncInitVarsTable();
            d->form();
        });
    d->path = {};
    d->saved = {};
    d->message(QStringLiteral("模板已应用，未执行通信；可撤销恢复。"));
    QString focus;
    for (const auto &n : after.nodes)
        if (n.type == "http" || n.type == "sendWait" || n.type == "serialLines" || n.type == "forEach") {
            focus = n.id;
            break;
        }
    d->view->setupScale(.85);
    if (!focus.isEmpty())
        selectNode(focus);
    return true;
}

void WorkflowPage::showTemplates() {
    if (d->runner->active())
        return;
    const auto proj = activeWorkspaceProject();
    const auto allTemplates = workflowTemplates();

    QDialog dialog(this);
    dialog.setObjectName("workflowTemplatesDialog");
    dialog.setWindowTitle(QStringLiteral("工程实战流程模板中心 — 当前工程：%1").arg(proj.name));
    dialog.resize(900, 600);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);

    auto *intro = new QLabel(QStringLiteral(
        "当前所属工程：「%1」 · 选择工业实战模板，可预览完整节点拓扑与预设变量，一键加入当前工程目录或直接替换画布。").arg(proj.name));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    // Filter bar: Category pills + Search input
    auto *filterRow = new QHBoxLayout;
    filterRow->setSpacing(6);
    QStringList categories{QStringLiteral("全部")};
    for (const auto &tpl : allTemplates) {
        if (!tpl.category.isEmpty() && !categories.contains(tpl.category))
            categories.append(tpl.category);
    }
    QVector<QPushButton *> catButtons;
    QString activeCat = QStringLiteral("全部");
    for (const auto &cat : categories) {
        auto *pill = button(cat, "workflowTemplateCat_" + cat, &dialog);
        pill->setCheckable(true);
        pill->setChecked(cat == activeCat);
        pill->setMinimumHeight(26);
        pill->setMinimumWidth(0);
        filterRow->addWidget(pill);
        catButtons.append(pill);
    }
    filterRow->addStretch();
    auto *tplSearch = new QLineEdit(&dialog);
    tplSearch->setObjectName("workflowTemplateSearch");
    tplSearch->setPlaceholderText(QStringLiteral("搜索协议 / 场景（如 Modbus、GBK、AT、回环）"));
    tplSearch->setMinimumWidth(210);
    filterRow->addWidget(tplSearch);
    layout->addLayout(filterRow);

    // Two-column body: Left scrollable cards + Right topology/variables preview
    auto *bodyRow = new QHBoxLayout;
    bodyRow->setSpacing(14);

    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMinimumWidth(420);
    auto *listContainer = new QWidget;
    auto *listLayout = new QVBoxLayout(listContainer);
    listLayout->setContentsMargins(0, 2, 6, 2);
    listLayout->setSpacing(6);

    // Right preview pane
    auto *previewBox = new QWidget(&dialog);
    previewBox->setObjectName("workflowTemplatePreviewBox");
    previewBox->setMinimumWidth(380);
    auto *pvLayout = new QVBoxLayout(previewBox);
    pvLayout->setContentsMargins(12, 10, 12, 10);
    pvLayout->setSpacing(8);

    auto *pvTitle = new QLabel;
    pvTitle->setObjectName("workflowTemplatePreviewTitle");
    pvTitle->setFont(design::font(15, false, true));
    pvTitle->setWordWrap(true);
    auto *pvSummary = new QLabel;
    pvSummary->setWordWrap(true);
    pvSummary->setProperty("muted", true);
    pvLayout->addWidget(pvTitle);
    pvLayout->addWidget(pvSummary);

    pvLayout->addWidget(new QLabel(QStringLiteral("执行拓扑与预设变量预览：")));
    auto *pvDetail = new QPlainTextEdit;
    pvDetail->setObjectName("workflowTemplatePreviewDetail");
    pvDetail->setReadOnly(true);
    pvDetail->setFont(design::font(11, true));
    pvLayout->addWidget(pvDetail, 1);

    auto *nameRow = new QHBoxLayout;
    nameRow->addWidget(new QLabel(QStringLiteral("存入工程名称：")));
    auto *customNameEdit = new QLineEdit;
    customNameEdit->setObjectName("workflowTemplateCustomName");
    nameRow->addWidget(customNameEdit, 1);
    pvLayout->addLayout(nameRow);

    auto *pvActions = new QHBoxLayout;
    auto *addToProjBtn = button(QStringLiteral("+ 作为新流程加入当前工程"), "workflowTemplateAddToProject", previewBox);
    addToProjBtn->setProperty("primary", true);
    auto *replaceBtn = button(QStringLiteral("替换当前画布"), "workflowTemplateReplaceCurrent", previewBox);
    pvActions->addWidget(addToProjBtn, 1);
    pvActions->addWidget(replaceBtn);
    pvLayout->addLayout(pvActions);

    QString previewKey = allTemplates.isEmpty() ? QStringLiteral("blank") : allTemplates.first().key;
    auto updatePreview = [&](const QString &key) {
        previewKey = key;
        WorkflowTemplateInfo meta;
        for (const auto &t : allTemplates) {
            if (t.key == key) {
                meta = t;
                break;
            }
        }
        const auto doc = WorkflowDocument::templateDocument(key);
        pvTitle->setText(QStringLiteral("[%1] %2").arg(meta.category, meta.title));
        pvSummary->setText(doc.description.isEmpty() ? meta.summary : doc.description);
        customNameEdit->setText(doc.name);

        QString text;
        text += QStringLiteral("【步骤节点链】共 %1 个节点 · %2 条执行连线\n")
                    .arg(doc.nodes.size())
                    .arg(doc.edges.size());
        for (int i = 0; i < doc.nodes.size(); ++i) {
            const auto &n = doc.nodes[i];
            QString extra;
            if (n.parameters.contains("handle") && !n.parameters.value("handle").toString().isEmpty())
                extra = QStringLiteral(" (句柄: %1)").arg(n.parameters.value("handle").toString());
            else if (n.parameters.contains("checksum") && n.parameters.value("checksum").toString() != "none")
                extra = QStringLiteral(" (校验: %1)").arg(n.parameters.value("checksum").toString().toUpper());
            text += QStringLiteral("  %1. [%2] %3%4\n")
                        .arg(i + 1, 2, 10, QChar('0'))
                        .arg(n.type, n.title, extra);
        }
        text += QStringLiteral("\n【流程初始变量】\n");
        if (doc.initialVariables.isEmpty()) {
            text += QStringLiteral("  （无独立初始变量，可直接引用工程公共变量）\n");
        } else {
            for (auto it = doc.initialVariables.constBegin(); it != doc.initialVariables.constEnd(); ++it)
                text += QStringLiteral("  • %1 = %2\n").arg(it.key(), jsonText(it.value()));
        }
        if (!proj.projectVariables.isEmpty()) {
            text += QStringLiteral("\n【当前工程可继承公共变量】\n");
            for (auto it = proj.projectVariables.constBegin(); it != proj.projectVariables.constEnd(); ++it)
                text += QStringLiteral("  • ${%1} = %2\n").arg(it.key(), jsonText(it.value()));
        }
        pvDetail->setPlainText(text);
    };

    struct CardRow {
        QWidget *rowWidget = nullptr;
        WorkflowTemplateInfo info;
    };
    QVector<CardRow> cardRows;

    for (const auto &tpl : allTemplates) {
        auto *cardRowWidget = new QWidget(listContainer);
        auto *cardRowLayout = new QHBoxLayout(cardRowWidget);
        cardRowLayout->setContentsMargins(0, 0, 0, 0);
        cardRowLayout->setSpacing(4);

        const QString caption = QStringLiteral("[%1]  %2\n%3").arg(tpl.category, tpl.title, tpl.summary);
        auto *b = button(caption, "workflowTemplate_" + tpl.key, cardRowWidget);
        b->setMinimumHeight(62);
        b->setStyleSheet(QStringLiteral("QPushButton { text-align:left; padding:7px 12px; }"));
        auto *pvBtn = button(QStringLiteral("预览"), "workflowTemplatePreview_" + tpl.key, cardRowWidget);
        pvBtn->setMinimumHeight(62);
        pvBtn->setFixedWidth(52);
        pvBtn->setToolTip(QStringLiteral("在右侧查看节点拓扑与预设变量，并选择加入工程或替换画布"));

        cardRowLayout->addWidget(b, 1);
        cardRowLayout->addWidget(pvBtn);
        listLayout->addWidget(cardRowWidget);
        cardRows.append({cardRowWidget, tpl});

        connect(pvBtn, &QPushButton::clicked, &dialog, [updatePreview, key = tpl.key] {
            updatePreview(key);
        });
        connect(b, &QPushButton::clicked, &dialog, [this, &dialog, key = tpl.key] {
            applyTemplate(key);
            dialog.accept();
        });
    }
    listLayout->addStretch();
    scroll->setWidget(listContainer);

    bodyRow->addWidget(scroll, 5);
    bodyRow->addWidget(previewBox, 4);
    layout->addLayout(bodyRow, 1);

    auto applyFilters = [&] {
        const QString qText = tplSearch->text().trimmed();
        QString firstVisibleKey;
        for (const auto &cr : cardRows) {
            const bool catOk = (activeCat == QStringLiteral("全部") || cr.info.category == activeCat);
            const bool textOk = qText.isEmpty() ||
                                cr.info.title.contains(qText, Qt::CaseInsensitive) ||
                                cr.info.summary.contains(qText, Qt::CaseInsensitive) ||
                                cr.info.category.contains(qText, Qt::CaseInsensitive) ||
                                cr.info.key.contains(qText, Qt::CaseInsensitive);
            const bool vis = catOk && textOk;
            cr.rowWidget->setVisible(vis);
            if (vis && firstVisibleKey.isEmpty())
                firstVisibleKey = cr.info.key;
        }
        if (!firstVisibleKey.isEmpty())
            updatePreview(firstVisibleKey);
    };

    for (auto *pill : catButtons) {
        connect(pill, &QPushButton::clicked, &dialog, [&, pill] {
            activeCat = pill->text();
            for (auto *other : catButtons)
                other->setChecked(other == pill);
            applyFilters();
        });
    }
    connect(tplSearch, &QLineEdit::textChanged, &dialog, [applyFilters](const QString &) { applyFilters(); });

    connect(addToProjBtn, &QPushButton::clicked, &dialog, [&] {
        QString why;
        if (addWorkflowFromTemplateToProject(previewKey, customNameEdit->text(), nullptr, &why))
            dialog.accept();
        else if (!why.isEmpty())
            d->message(why);
    });
    connect(replaceBtn, &QPushButton::clicked, &dialog, [&] {
        applyTemplate(previewKey);
        dialog.accept();
    });

    if (!allTemplates.isEmpty())
        updatePreview(allTemplates.first().key);

    auto *footerRow = new QHBoxLayout;
    footerRow->addWidget(new QLabel(QStringLiteral("点击左侧卡片直接替换画布（可 Ctrl+Z 撤销）；点击“预览”可在右侧加入当前工程。")), 1);
    auto *close = new QDialogButtonBox(QDialogButtonBox::Cancel);
    close->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("关闭"));
    connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    footerRow->addWidget(close);
    layout->addLayout(footerRow);
    dialog.exec();
}

bool WorkflowPage::confirmLeave() {
    if (!isDirty())
        return true;
    const bool active = d->runner->active();
    QMessageBox prompt(
        QMessageBox::Question, QStringLiteral("流程有未保存的修改"),
        active ? QStringLiteral("当前流程仍在运行。保存并离开会停止当前操作及后续步骤；取消将继续保留运行。")
               : QStringLiteral("离开前保存工作流？"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    prompt.setDefaultButton(QMessageBox::Save);
    if (active)
        prompt.button(QMessageBox::Save)->setText(QStringLiteral("停止并保存"));
    auto answer = prompt.exec();
    if (answer == QMessageBox::Cancel)
        return false;
    if (answer == QMessageBox::Discard)
        return true;
    auto targetPath = d->path;
    if (targetPath.isEmpty())
        targetPath = QFileDialog::getSaveFileName(
            this, QStringLiteral("保存工作流"),
            workflowLibraryDirectory() + "/workflow.pbflow.json",
            QStringLiteral("工作流 (*.pbflow.json)"));
    if (targetPath.isEmpty())
        return false;
    if (active)
        d->runner->stop();
    QString why;
    if (!saveFile(targetPath, &why)) {
        d->message(why);
        return false;
    }
    return true;
}

void WorkflowPage::closeEvent(QCloseEvent *event) {
    if (!confirmLeave()) {
        event->ignore();
        return;
    }
    QWidget::closeEvent(event);
}

} // namespace portbridge
