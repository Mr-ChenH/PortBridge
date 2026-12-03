#pragma once
#include "portbridge/workflow.hpp"
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace portbridge {

struct ProjectBlueprintInfo {
    QString key;
    QString title;
    QString category;
    QString summary;
    QString defaultSerialPort = QStringLiteral("COM3");
    int defaultBaudRate = 115200;
    QString defaultRemoteHost = QStringLiteral("127.0.0.1");
    int defaultRemotePort = 502;
    int defaultSlaveId = 1;
    bool usesSerial = true;
    bool usesNetwork = true;
    bool usesSlaveId = false;
    QStringList assetHighlights;
};

struct ProjectBlueprintParams {
    QString serialPort = QStringLiteral("COM3");
    int baudRate = 115200;
    QString remoteHost = QStringLiteral("127.0.0.1");
    int remotePort = 502;
    int slaveId = 1;
    bool includeSampleCommands = true;
    bool includeAutoReplyRules = true;
    bool includeSampleWorkflows = true;
};

struct CustomChannelSpec {
    QString name;
    TransportKind kind = TransportKind::Serial;
    QString serialPort = QStringLiteral("COM3");
    int baudRate = 115200;
    QString framingMode = QStringLiteral("timeout");
    int framingTimeoutMs = 20;
    QString framingDelimiter = QStringLiteral("0D 0A");
    QString localAddress = QStringLiteral("127.0.0.1");
    int localPort = 9000;
    QString remoteHost = QStringLiteral("127.0.0.1");
    int remotePort = 8080;
    bool sendHex = false;
    QString encoding = QStringLiteral("UTF-8");
    QString eol = QStringLiteral("CRLF");
    QString checksum = QStringLiteral("none");
    QString initialPayload;
    bool openAsTab = true;
};

struct CustomProjectSpec {
    QString name;
    QString description;
    QString receiveEncoding = QStringLiteral("UTF-8");
    bool defaultTextDisplay = false;
    bool pureStream = false;
    QVector<CustomChannelSpec> channels;
    QStringList workflowTemplateKeys;
    QJsonObject extraVariables;
};

struct WorkbenchTabSnapshot {
    int profileIndex = 0;
    int textFormatIdx = 0;
    bool hex = true;
    QString encoding = QStringLiteral("UTF-8");
    QString eol = QStringLiteral("none");
    QString checksum = QStringLiteral("none");
    QString input;
    bool periodic = false;
    int intervalMs = 1000;
    int count = 10;
    QString recordDir;
    int recRot = 1024;
    int recDur = 0;
    int recQueue = 128;
};

struct WorkbenchStateSnapshot {
    bool valid = false;
    int activeProfileIndex = 0;
    int activeTabIndex = 0;
    QString receiveEncoding = QStringLiteral("UTF-8");
    int displayFormat = 0;
    bool pureStream = false;
    bool autoScroll = true;
    bool highSpeed = false;
    bool autoReplyEnabled = false;
    QString activeWorkflowFile;
    QVector<WorkbenchTabSnapshot> tabs;

    QJsonObject toJson() const;
    static WorkbenchStateSnapshot fromJson(const QJsonObject& obj);
};

struct LiveWorkspaceStateInput {
    QVector<ConnectionConfig> profiles;
    QVector<Command> commands;
    QVector<AutoReplyRule> autoReplyRules;
    QVector<ProtocolParserRule> parserRules;
    WorkbenchStateSnapshot workbench;
    QVector<WorkflowDocument> workflows;
    QJsonObject projectVariables;
};

struct WorkspaceProjectAssetSpec {
    QString fileName;
    QString bundleKey;
    bool portable = true;
    bool optional = true;
};

const QVector<WorkspaceProjectAssetSpec>& workspaceProjectAssets();

struct WorkspaceProjectStats {
    int profileCount = 0;
    int tabCount = 1;
    int commandCount = 0;
    int autoReplyCount = 0;
    int parserRuleCount = 0;
    int workflowCount = 0;
    QString primarySummary;
};

struct WorkspaceProjectInfo {
    QString id = QStringLiteral("default");
    QString name = QStringLiteral("默认工作区");
    QString description;
    QString blueprintKey = QStringLiteral("default");
    QJsonObject projectVariables;
    QString activeWorkflowFile;
    qint64 updatedMs = 0;
};

QVector<ProjectBlueprintInfo> workspaceProjectBlueprints();

// Workspace Project Registry & Lifecycle API
QString activeWorkspaceProjectId();
QString workspaceProjectDirectory(const QString& projectId);
WorkspaceProjectInfo activeWorkspaceProject();
QVector<WorkspaceProjectInfo> listWorkspaceProjects();

bool setActiveWorkspaceProject(const QString& projectId, QString* error = nullptr);
bool createWorkspaceProject(const QString& name, const QString& description,
                            const QString& blueprintKey, const ProjectBlueprintParams& params,
                            WorkspaceProjectInfo* createdOut = nullptr, QString* error = nullptr);
bool createCustomWorkspaceProject(const CustomProjectSpec& spec,
                                  WorkspaceProjectInfo* createdOut = nullptr, QString* error = nullptr);
bool createWorkspaceProjectFromLiveState(const QString& name, const QString& description,
                                         const LiveWorkspaceStateInput& liveState,
                                         WorkspaceProjectInfo* createdOut = nullptr, QString* error = nullptr);
WorkspaceProjectStats inspectWorkspaceProjectStats(const QString& projectId);
bool validateWorkspaceProjectAssets(const QString& projectId, QString* error = nullptr);
bool updateWorkspaceProjectMeta(const WorkspaceProjectInfo& info, QString* error = nullptr);
bool cloneWorkspaceProject(const QString& sourceProjectId, const QString& newName,
                           WorkspaceProjectInfo* clonedOut = nullptr, QString* error = nullptr);
bool deleteWorkspaceProject(const QString& projectId, QString* error = nullptr);

// Per-Project Workbench State Persistence (`workbench.json`)
WorkbenchStateSnapshot loadProjectWorkbenchState(const QString& projectId = {});
bool saveProjectWorkbenchState(const WorkbenchStateSnapshot& state, const QString& projectId = {}, QString* error = nullptr);

// Portable Single-File Project Bundle (`.pbproj.json`) Import & Export
bool exportWorkspaceProjectBundle(const QString& projectId, const QString& filePath, QString* error = nullptr);
bool importWorkspaceProjectBundle(const QString& filePath, WorkspaceProjectInfo* importedOut = nullptr, QString* error = nullptr);

} // namespace portbridge
