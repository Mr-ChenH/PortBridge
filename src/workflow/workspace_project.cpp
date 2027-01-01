#include "portbridge/workspace_project.hpp"
#include "workflow_private.hpp"
#include "../session/session_private.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>
#include <algorithm>

namespace portbridge {

namespace {
QString registryFilePath() {
    return QDir(detail::rootStorageDirectory()).filePath(QStringLiteral("workspace_projects.json"));
}

bool validProjectId(const QString& id) {
    if (id == QStringLiteral("default")) return true;
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_\\-]{1,80}$"));
    return re.match(id).hasMatch();
}

QJsonObject projectMetaToJson(const WorkspaceProjectInfo& p) {
    return QJsonObject{
        {QStringLiteral("id"), p.id},
        {QStringLiteral("name"), p.name},
        {QStringLiteral("description"), p.description},
        {QStringLiteral("blueprintKey"), p.blueprintKey},
        {QStringLiteral("projectVariables"), p.projectVariables},
        {QStringLiteral("activeWorkflowFile"), p.activeWorkflowFile},
        {QStringLiteral("updatedMs"), double(p.updatedMs)}
    };
}

WorkspaceProjectInfo projectMetaFromJson(const QJsonObject& o) {
    WorkspaceProjectInfo p;
    p.id = o.value(QStringLiteral("id")).toString(QStringLiteral("default"));
    p.name = o.value(QStringLiteral("name")).toString(QStringLiteral("未命名工程"));
    p.description = o.value(QStringLiteral("description")).toString();
    p.blueprintKey = o.value(QStringLiteral("blueprintKey")).toString(QStringLiteral("blank"));
    p.projectVariables = o.value(QStringLiteral("projectVariables")).toObject();
    p.activeWorkflowFile = o.value(QStringLiteral("activeWorkflowFile")).toString();
    p.updatedMs = qint64(o.value(QStringLiteral("updatedMs")).toDouble(0));
    return p;
}

bool writeJsonAtomically(const QString& path, const QJsonObject& obj, QString* error = nullptr) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    if (bytes.size() > 32 * 1024 * 1024) {
        if (error) *error = QStringLiteral("工程数据超过 32 MiB 容量限制。");
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (error) *error = QStringLiteral("无法写入工程文件：%1").arg(f.errorString());
        return false;
    }
    return true;
}

QVector<WorkspaceProjectInfo> readRegistryEntries() {
    QVector<WorkspaceProjectInfo> out;
    QFile f(registryFilePath());
    if (!f.open(QIODevice::ReadOnly)) return out;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return out;
    for (const auto& item : doc.object().value(QStringLiteral("projects")).toArray()) {
        if (!item.isObject()) continue;
        const auto info = projectMetaFromJson(item.toObject());
        if (info.id != QStringLiteral("default") && validProjectId(info.id))
            out.push_back(info);
    }
    return out;
}

bool writeRegistryEntries(const QVector<WorkspaceProjectInfo>& entries, QString* error = nullptr) {
    QJsonArray arr;
    for (const auto& e : entries)
        if (e.id != QStringLiteral("default"))
            arr.append(projectMetaToJson(e));
    return writeJsonAtomically(registryFilePath(), QJsonObject{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("projects"), arr}
    }, error);
}

bool saveWorkflowDocToFile(const QString& dirPath, const QString& fileName, const WorkflowDocument& doc) {
    QDir().mkpath(dirPath);
    const QString fullPath = QDir(dirPath).filePath(fileName);
    return writeJsonAtomically(fullPath, doc.toJson(), nullptr);
}

// Open-Closed Asset Descriptor Registry (OCP + DIP):
// Extending Workspace Project with a new portable JSON asset requires registering
// ONE entry here — Live Create, Validation, Stats, Clone, Export, and Import all iterate this table.
struct AssetDescriptor {
    WorkspaceProjectAssetSpec spec;
    std::function<bool(const QString& projDir, const QJsonObject& parsedRoot, QString* error)> validateTyped;
    std::function<bool(const QString& projDir, const LiveWorkspaceStateInput& live,
                       const WorkbenchStateSnapshot& wb, QString* error)> saveLiveToDir;
    std::function<void(const QString& projDir, WorkspaceProjectStats* stats)> populateStats;
};

const QVector<AssetDescriptor>& assetDescriptors() {
    static const QVector<AssetDescriptor> table = {
        {
            {QStringLiteral("profiles.json"), QStringLiteral("profilesDoc"), true, true},
            [](const QString& projDir, const QJsonObject&, QString* error) {
                QString err;
                loadProfilesFromDir(projDir, &err);
                if (!err.isEmpty()) { if (error) *error = err; return false; }
                return true;
            },
            [](const QString& projDir, const LiveWorkspaceStateInput& live, const WorkbenchStateSnapshot&, QString* error) {
                return saveProfilesToDir(projDir, live.profiles, error);
            },
            [](const QString& projDir, WorkspaceProjectStats* st) {
                const QString profFile = QDir(projDir).filePath(QStringLiteral("profiles.json"));
                QVector<ConnectionConfig> profs;
                QString ignore;
                if (QFile::exists(profFile) && importProfiles(profFile, &profs, &ignore)) {
                    st->profileCount = profs.size();
                    QStringList endpoints;
                    for (int i = 0; i < std::min<int>(profs.size(), 2); ++i) {
                        const auto& p = profs[i];
                        if (p.kind == TransportKind::Serial)
                            endpoints << QStringLiteral("%1 (%2)").arg(detail::text(p.serialPort)).arg(p.baudRate);
                        else if (p.kind == TransportKind::TcpClient)
                            endpoints << QStringLiteral("TCP %1:%2").arg(detail::text(p.remoteAddress)).arg(p.remotePort);
                        else if (p.kind == TransportKind::TcpServer)
                            endpoints << QStringLiteral("Server :%1").arg(p.localPort);
                        else
                            endpoints << QStringLiteral("UDP :%1").arg(p.localPort);
                    }
                    st->primarySummary = endpoints.join(QStringLiteral(" · "));
                }
            }
        },
        {
            {QStringLiteral("commands.json"), QStringLiteral("commandsDoc"), true, true},
            [](const QString& projDir, const QJsonObject&, QString* error) {
                QString err;
                loadCommandsFromDir(projDir, &err);
                if (!err.isEmpty()) { if (error) *error = err; return false; }
                return true;
            },
            [](const QString& projDir, const LiveWorkspaceStateInput& live, const WorkbenchStateSnapshot&, QString* error) {
                return live.commands.isEmpty() || saveCommandsToDir(projDir, live.commands, error);
            },
            [](const QString& projDir, WorkspaceProjectStats* st) {
                QString ignore;
                st->commandCount = loadCommandsFromDir(projDir, &ignore).size();
            }
        },
        {
            {QStringLiteral("autoreply.json"), QStringLiteral("autoreplyDoc"), true, true},
            [](const QString& projDir, const QJsonObject&, QString* error) {
                QString err;
                loadAutoReplyRulesFromDir(projDir, &err);
                if (!err.isEmpty()) { if (error) *error = err; return false; }
                return true;
            },
            [](const QString& projDir, const LiveWorkspaceStateInput& live, const WorkbenchStateSnapshot&, QString* error) {
                return live.autoReplyRules.isEmpty() || saveAutoReplyRulesToDir(projDir, live.autoReplyRules, error);
            },
            [](const QString& projDir, WorkspaceProjectStats* st) {
                QString ignore;
                st->autoReplyCount = loadAutoReplyRulesFromDir(projDir, &ignore).size();
            }
        },
        {
            {QStringLiteral("parser-rules.json"), QStringLiteral("parserRulesDoc"), true, true},
            [](const QString& projDir, const QJsonObject&, QString* error) {
                QString err;
                loadProtocolParserRulesFromDir(projDir, &err);
                if (!err.isEmpty()) { if (error) *error = err; return false; }
                return true;
            },
            [](const QString& projDir, const LiveWorkspaceStateInput& live, const WorkbenchStateSnapshot&, QString* error) {
                return live.parserRules.isEmpty() || saveProtocolParserRulesToDir(projDir, live.parserRules, error);
            },
            [](const QString& projDir, WorkspaceProjectStats* st) {
                QString ignore;
                st->parserRuleCount = loadProtocolParserRulesFromDir(projDir, &ignore).size();
            }
        },
        {
            {QStringLiteral("workbench.json"), QStringLiteral("workbench"), true, true},
            [](const QString&, const QJsonObject& parsedRoot, QString* error) {
                if (!WorkbenchStateSnapshot::fromJson(parsedRoot).valid) {
                    if (error) *error = QStringLiteral("workbench.json 结构无效");
                    return false;
                }
                return true;
            },
            [](const QString& projDir, const LiveWorkspaceStateInput&, const WorkbenchStateSnapshot& wb, QString* error) {
                return writeJsonAtomically(QDir(projDir).filePath(QStringLiteral("workbench.json")), wb.toJson(), error);
            },
            [](const QString& projDir, WorkspaceProjectStats* st) {
                QFile f(QDir(projDir).filePath(QStringLiteral("workbench.json")));
                if (f.open(QIODevice::ReadOnly) && f.size() <= 8 * 1024 * 1024) {
                    const auto wb = WorkbenchStateSnapshot::fromJson(QJsonDocument::fromJson(f.readAll()).object());
                    if (wb.valid && !wb.tabs.isEmpty()) st->tabCount = wb.tabs.size();
                }
            }
        }
    };
    return table;
}
} // namespace

QJsonObject WorkbenchStateSnapshot::toJson() const {
    QJsonArray tabArr;
    for (const auto& t : tabs) {
        tabArr.append(QJsonObject{
            {QStringLiteral("profileIndex"), t.profileIndex},
            {QStringLiteral("textFormatIdx"), t.textFormatIdx},
            {QStringLiteral("hex"), t.hex},
            {QStringLiteral("encoding"), t.encoding},
            {QStringLiteral("eol"), t.eol},
            {QStringLiteral("checksum"), t.checksum},
            {QStringLiteral("input"), t.input.left(65536)},
            {QStringLiteral("periodic"), t.periodic},
            {QStringLiteral("intervalMs"), t.intervalMs},
            {QStringLiteral("count"), t.count},
            {QStringLiteral("recordDir"), t.recordDir},
            {QStringLiteral("recRot"), t.recRot},
            {QStringLiteral("recDur"), t.recDur},
            {QStringLiteral("recQueue"), t.recQueue}
        });
    }
    return QJsonObject{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("activeProfileIndex"), activeProfileIndex},
        {QStringLiteral("activeTabIndex"), activeTabIndex},
        {QStringLiteral("receiveEncoding"), receiveEncoding},
        {QStringLiteral("displayFormat"), displayFormat},
        {QStringLiteral("pureStream"), pureStream},
        {QStringLiteral("autoScroll"), autoScroll},
        {QStringLiteral("highSpeed"), highSpeed},
        {QStringLiteral("autoReplyEnabled"), autoReplyEnabled},
        {QStringLiteral("activeWorkflowFile"), activeWorkflowFile},
        {QStringLiteral("tabs"), tabArr}
    };
}

WorkbenchStateSnapshot WorkbenchStateSnapshot::fromJson(const QJsonObject& obj) {
    WorkbenchStateSnapshot s;
    if (obj.isEmpty() || obj.value(QStringLiteral("schemaVersion")).toInt() != 1)
        return s;
    s.valid = true;
    s.activeProfileIndex = std::max(0, obj.value(QStringLiteral("activeProfileIndex")).toInt(0));
    s.activeTabIndex = std::max(0, obj.value(QStringLiteral("activeTabIndex")).toInt(0));
    s.receiveEncoding = obj.value(QStringLiteral("receiveEncoding")).toString(QStringLiteral("UTF-8"));
    s.displayFormat = obj.value(QStringLiteral("displayFormat")).toInt(0);
    s.pureStream = obj.value(QStringLiteral("pureStream")).toBool(false);
    s.autoScroll = obj.value(QStringLiteral("autoScroll")).toBool(true);
    s.highSpeed = obj.value(QStringLiteral("highSpeed")).toBool(false);
    s.autoReplyEnabled = obj.value(QStringLiteral("autoReplyEnabled")).toBool(false);
    s.activeWorkflowFile = obj.value(QStringLiteral("activeWorkflowFile")).toString();
    for (const auto& item : obj.value(QStringLiteral("tabs")).toArray()) {
        if (!item.isObject()) continue;
        const auto o = item.toObject();
        WorkbenchTabSnapshot t;
        t.profileIndex = std::max(0, o.value(QStringLiteral("profileIndex")).toInt(0));
        t.textFormatIdx = std::clamp(o.value(QStringLiteral("textFormatIdx")).toInt(0), 0, 2);
        t.hex = o.value(QStringLiteral("hex")).toBool(true);
        t.encoding = o.value(QStringLiteral("encoding")).toString(QStringLiteral("UTF-8"));
        t.eol = o.value(QStringLiteral("eol")).toString(QStringLiteral("none"));
        t.checksum = o.value(QStringLiteral("checksum")).toString(QStringLiteral("none"));
        t.input = o.value(QStringLiteral("input")).toString();
        t.periodic = o.value(QStringLiteral("periodic")).toBool(false);
        t.intervalMs = std::clamp(o.value(QStringLiteral("intervalMs")).toInt(1000), 1, 86400000);
        t.count = std::clamp(o.value(QStringLiteral("count")).toInt(10), 0, 1000000);
        t.recordDir = o.value(QStringLiteral("recordDir")).toString();
        t.recRot = std::clamp(o.value(QStringLiteral("recRot")).toInt(1024), 1, 1048576);
        t.recDur = std::clamp(o.value(QStringLiteral("recDur")).toInt(0), 0, 864000);
        t.recQueue = std::clamp(o.value(QStringLiteral("recQueue")).toInt(128), 1, 1024);
        if (s.tabs.size() < 8) s.tabs.push_back(std::move(t));
    }
    return s;
}

QVector<ProjectBlueprintInfo> workspaceProjectBlueprints() {
    return {
        {
            QStringLiteral("modbus_rtu_suite"),
            QStringLiteral("工业 Modbus RTU 传感器 / PLC 联调"),
            QStringLiteral("工控与现场总线"),
            QStringLiteral("面向 RS485 传感器、变送器与 PLC 寄存器联调，自动配置超时合包、Modbus CRC16 与闭环测试流程。"),
            QStringLiteral("COM3"), 9600, QStringLiteral("127.0.0.1"), 502, 1,
            true, true, true,
            {
                QStringLiteral("连接通道：RS485 主站 (9600 · 20ms 超时合包) + Modbus TCP 网关 + 本地回环 UDP"),
                QStringLiteral("快捷指令：03H 读温湿度 / 03H 读状态字 / 06H 写告警上限 / 1s 周期轮询（自动附带 CRC16）"),
                QStringLiteral("从站模拟：内置 03H 温湿度自动应答规则（无真实硬件亦可自测）"),
                QStringLiteral("配套流程：01_温湿度轮询断言 · 02_写寄存器与回读闭环 · 03_多从站批量巡检")
            }
        },
        {
            QStringLiteral("mcu_hil_suite"),
            QStringLiteral("MCU 嵌入式串口 & 硬件在环 (HIL) 自检"),
            QStringLiteral("嵌入式固件开发"),
            QStringLiteral("面向 STM32 / ESP32 / 国产 MCU 串口 Shell 交互、GBK 中文日志解码与 DTR/RTS 硬件复位自检。"),
            QStringLiteral("COM4"), 115200, QStringLiteral("127.0.0.1"), 9000, 1,
            true, false, false,
            {
                QStringLiteral("连接通道：MCU 主调试串口 (115200 · LF 断帧) + 高速遥测串口 (921600 · 10ms 合包)"),
                QStringLiteral("工作台预设：默认开启「文本视图 + 纯净终端」模式，收发 CRLF 自动换行"),
                QStringLiteral("快捷指令：查询固件版本 (ver) / 硬件状态 (status) / GBK 中文状态查询 / 软重启"),
                QStringLiteral("配套流程：01_DTR_RTS 硬件复位与 Boot 自检 · 02_中文 GBK 指令多路分发 · 03_双串口透传产测")
            }
        },
        {
            QStringLiteral("at_modem_suite"),
            QStringLiteral("4G / Cat.1 / Wi-Fi 模组 AT 指令联调"),
            QStringLiteral("无线通信模组"),
            QStringLiteral("面向移远 / 合宙 / ESP-AT 等无线通信模组的 SIM 卡检测、信号质量评估与云端拨号联调。"),
            QStringLiteral("COM5"), 115200, QStringLiteral("127.0.0.1"), 8080, 1,
            true, true, false,
            {
                QStringLiteral("连接通道：无线模组 AT 串口 (115200 · 30ms 合包) + 远端测试服务器 TCP"),
                QStringLiteral("快捷指令：AT 握手 / ATI 版本 / AT+CPIN? / AT+CSQ 信号 / AT+CGATT? / AT+CGPADDR"),
                QStringLiteral("配套流程：01_AT 握手与信号强度正则提取 · 02_串口上报与 HTTP 云端交叉核验")
            }
        },
        {
            QStringLiteral("iot_gateway_suite"),
            QStringLiteral("物联网边缘网关多协议联调 (TCP/UDP/HTTP/WS)"),
            QStringLiteral("端云网关与网络"),
            QStringLiteral("面向纯网口设备、边缘计算网关、二进制私有协议拆包及 HTTP 鉴权 + WebSocket 实时订阅。"),
            QStringLiteral("COM3"), 115200, QStringLiteral("127.0.0.1"), 8080, 1,
            false, true, false,
            {
                QStringLiteral("连接通道：网关二进制协议 TCP 客户端 (KeepAlive+自动重连) + 设备发现 UDP + 本地模拟 Server"),
                QStringLiteral("快捷指令：网关长度头二进制请求帧 / UDP 局域网广播发现帧 (XOR 校验)"),
                QStringLiteral("配套流程：01_HTTP 登录鉴权与 WS 订阅 · 02_TCP 长度头拆包解包 · 03_端云上报交叉核验")
            }
        },
        {
            QStringLiteral("dual_serial_bridge"),
            QStringLiteral("双串口透传回环与协议桥接工程"),
            QStringLiteral("多通道与桥接"),
            QStringLiteral("自动开启两个并发会话标签页 (Tab 1 + Tab 2)，适合双串口对发产测、串口转网口透明桥接与抓包旁路监听。"),
            QStringLiteral("COM3"), 115200, QStringLiteral("127.0.0.1"), 9000, 1,
            true, false, false,
            {
                QStringLiteral("双通道并发：工作台启动即自动展开 Tab 1 (A口串口) 与 Tab 2 (B口串口/回环口)"),
                QStringLiteral("快捷指令：HEX 帧完整度探针 (自动附带 CRC32) / 吞吐压测文本帧"),
                QStringLiteral("配套流程：01_双端口透传回环与 CRC32 完整性产测 (tab1 发送 -> tab2 接收比对)")
            }
        },
        {
            QStringLiteral("blank"),
            QStringLiteral("极简空白联调工程"),
            QStringLiteral("通用精简"),
            QStringLiteral("仅创建干净隔离的基础连接方案与空白主流程，不预塞示例指令或应答规则。"),
            QStringLiteral("COM3"), 115200, QStringLiteral("127.0.0.1"), 9000, 1,
            true, true, false,
            {
                QStringLiteral("连接通道：基础串口 + TCP 客户端 + UDP 调试方案"),
                QStringLiteral("零干扰起手：空白指令库、空白自动应答、1 条空白起手工作流")
            }
        }
    };
}

QString activeWorkspaceProjectId() {
    QSettings settings;
    const QString id = settings.value(QStringLiteral("project/activeId"), QStringLiteral("default")).toString().trimmed();
    return (id.isEmpty() || !validProjectId(id)) ? QStringLiteral("default") : id;
}

QString workspaceProjectDirectory(const QString& projectId) {
    const QString root = detail::rootStorageDirectory();
    if (projectId.isEmpty() || projectId == QStringLiteral("default") || !validProjectId(projectId))
        return root;
    const QString dir = QDir(root).filePath(QStringLiteral("projects/") + projectId);
    QDir().mkpath(dir);
    return dir;
}

QVector<WorkspaceProjectInfo> listWorkspaceProjects() {
    QVector<WorkspaceProjectInfo> list;
    WorkspaceProjectInfo defProj;
    defProj.id = QStringLiteral("default");
    defProj.name = QStringLiteral("默认工作区");
    defProj.description = QStringLiteral("默认全局调试配置与工作流目录");
    defProj.blueprintKey = QStringLiteral("default");
    const QString defMetaPath = QDir(detail::rootStorageDirectory()).filePath(QStringLiteral("project.json"));
    if (QFile::exists(defMetaPath)) {
        QFile f(defMetaPath);
        if (f.open(QIODevice::ReadOnly)) {
            const auto doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject()) {
                auto loaded = projectMetaFromJson(doc.object());
                loaded.id = QStringLiteral("default");
                if (loaded.name.isEmpty()) loaded.name = QStringLiteral("默认工作区");
                defProj = loaded;
            }
        }
    }
    list.push_back(defProj);

    for (auto entry : readRegistryEntries()) {
        const QString metaFile = QDir(workspaceProjectDirectory(entry.id)).filePath(QStringLiteral("project.json"));
        if (QFile::exists(metaFile)) {
            QFile f(metaFile);
            if (f.open(QIODevice::ReadOnly)) {
                const auto doc = QJsonDocument::fromJson(f.readAll());
                if (doc.isObject()) {
                    const auto diskMeta = projectMetaFromJson(doc.object());
                    entry.name = diskMeta.name;
                    entry.description = diskMeta.description;
                    entry.projectVariables = diskMeta.projectVariables;
                    entry.activeWorkflowFile = diskMeta.activeWorkflowFile;
                    entry.updatedMs = diskMeta.updatedMs;
                }
            }
        }
        list.push_back(entry);
    }
    return list;
}

WorkspaceProjectInfo activeWorkspaceProject() {
    const QString curId = activeWorkspaceProjectId();
    for (const auto& p : listWorkspaceProjects())
        if (p.id == curId) return p;
    return listWorkspaceProjects().first();
}

bool setActiveWorkspaceProject(const QString& projectId, QString* error) {
    if (error) error->clear();
    const QString target = projectId.trimmed().isEmpty() ? QStringLiteral("default") : projectId.trimmed();
    if (!validProjectId(target)) {
        if (error) *error = QStringLiteral("无效的工程标识。");
        return false;
    }
    if (target != QStringLiteral("default")) {
        bool exists = false;
        for (const auto& p : readRegistryEntries())
            if (p.id == target) { exists = true; break; }
        if (!exists) {
            if (error) *error = QStringLiteral("目标调试工程不存在。");
            return false;
        }
    }
    QSettings settings;
    if (target == QStringLiteral("default"))
        settings.remove(QStringLiteral("project/activeId"));
    else
        settings.setValue(QStringLiteral("project/activeId"), target);
    return true;
}

bool updateWorkspaceProjectMeta(const WorkspaceProjectInfo& info, QString* error) {
    if (error) error->clear();
    if (!validProjectId(info.id) || info.name.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("工程名称不能为空。");
        return false;
    }
    WorkspaceProjectInfo updated = info;
    updated.name = info.name.trimmed().left(128);
    updated.description = info.description.trimmed().left(1024);
    updated.updatedMs = QDateTime::currentMSecsSinceEpoch();

    const QString dir = workspaceProjectDirectory(updated.id);
    if (!writeJsonAtomically(QDir(dir).filePath(QStringLiteral("project.json")), projectMetaToJson(updated), error))
        return false;

    if (updated.id != QStringLiteral("default")) {
        auto entries = readRegistryEntries();
        bool found = false;
        for (auto& e : entries) {
            if (e.id == updated.id) { e = updated; found = true; break; }
        }
        if (!found) entries.push_back(updated);
        if (!writeRegistryEntries(entries, error)) return false;
    }
    return true;
}

bool createWorkspaceProject(const QString& name, const QString& description,
                            const QString& blueprintKey, const ProjectBlueprintParams& params,
                            WorkspaceProjectInfo* createdOut, QString* error) {
    if (error) error->clear();
    const QString cleanName = name.trimmed();
    if (cleanName.isEmpty() || cleanName.size() > 128) {
        if (error) *error = QStringLiteral("请输入 1–128 字符的工程名称。");
        return false;
    }

    WorkspaceProjectInfo meta;
    meta.id = QStringLiteral("proj-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    meta.name = cleanName;
    meta.description = description.trimmed();
    meta.blueprintKey = blueprintKey.isEmpty() ? QStringLiteral("blank") : blueprintKey;
    meta.updatedMs = QDateTime::currentMSecsSinceEpoch();
    meta.projectVariables = QJsonObject{
        {QStringLiteral("serialPort"), params.serialPort.trimmed().isEmpty() ? QStringLiteral("COM3") : params.serialPort.trimmed()},
        {QStringLiteral("baudRate"), params.baudRate > 0 ? params.baudRate : 115200},
        {QStringLiteral("deviceIp"), params.remoteHost.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : params.remoteHost.trimmed()},
        {QStringLiteral("remotePort"), params.remotePort > 0 ? params.remotePort : 502},
        {QStringLiteral("slaveId"), std::clamp(params.slaveId, 1, 247)},
        {QStringLiteral("apiHost"), QStringLiteral("%1:%2").arg(params.remoteHost.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : params.remoteHost.trimmed()).arg(params.remotePort > 0 ? params.remotePort : 8080)}
    };

    const QString projDir = workspaceProjectDirectory(meta.id);
    const QString wfDir = QDir(projDir).filePath(QStringLiteral("workflows"));
    QDir().mkpath(wfDir);

    QVector<ConnectionConfig> profiles;
    QVector<Command> commands;
    QVector<AutoReplyRule> rules;
    WorkbenchStateSnapshot wb;
    wb.valid = true;

    const std::string portStd = detail::utf8(meta.projectVariables[QStringLiteral("serialPort")].toString());
    const std::string hostStd = detail::utf8(meta.projectVariables[QStringLiteral("deviceIp")].toString());
    const std::uint16_t portNum = std::uint16_t(std::clamp(params.remotePort, 1, 65535));
    const int baud = std::clamp(params.baudRate, 300, 4000000);

    if (meta.blueprintKey == QStringLiteral("modbus_rtu_suite")) {
        if (meta.description.isEmpty())
            meta.description = QStringLiteral("工业 Modbus RTU 传感器与寄存器读写闭环联调工程");

        ConnectionConfig rtuSerial;
        rtuSerial.kind = TransportKind::Serial;
        rtuSerial.name = "RS485 Modbus主站 (" + portStd + ")";
        rtuSerial.serialPort = portStd;
        rtuSerial.baudRate = baud > 0 ? baud : 9600;
        rtuSerial.framingMode = "timeout";
        rtuSerial.framingTimeoutMs = 20;
        profiles.push_back(rtuSerial);

        ConnectionConfig mbTcp;
        mbTcp.kind = TransportKind::TcpClient;
        mbTcp.name = "Modbus TCP 网关";
        mbTcp.localAddress = "0.0.0.0";
        mbTcp.localPort = 0;
        mbTcp.remoteAddress = hostStd;
        mbTcp.remotePort = portNum;
        mbTcp.tcpKeepAlive = true;
        mbTcp.autoReconnect = true;
        profiles.push_back(mbTcp);

        ConnectionConfig simUdp;
        simUdp.kind = TransportKind::Udp;
        simUdp.name = "本地从站回环模拟 UDP";
        simUdp.localAddress = "127.0.0.1";
        simUdp.remoteAddress = "127.0.0.1";
        simUdp.remotePort = 15502;
        profiles.push_back(simUdp);

        const QString sidHex = QString::number(std::clamp(params.slaveId, 1, 247), 16).toUpper().rightJustified(2, QLatin1Char('0'));
        commands.push_back({QStringLiteral("03H 读温湿度寄存器 (2字)"), sidHex + " 03 00 00 00 02", true, "UTF-8", "none", false, 1000, 10, "ModbusCRC16"});
        commands.push_back({QStringLiteral("03H 读设备状态字 (1字)"), sidHex + " 03 00 10 00 01", true, "UTF-8", "none", false, 1000, 10, "ModbusCRC16"});
        commands.push_back({QStringLiteral("06H 写温度告警上限 (35.0°C)"), sidHex + " 06 00 10 01 5E", true, "UTF-8", "none", false, 1000, 10, "ModbusCRC16"});
        commands.push_back({QStringLiteral("周期轮询温湿度 (1s)"), sidHex + " 03 00 00 00 02", true, "UTF-8", "none", true, 1000, 0, "ModbusCRC16"});

        AutoReplyRule simRule;
        simRule.name = QStringLiteral("模拟温湿度从站应答 (25.0°C / 50.0%RH)");
        simRule.enabled = true;
        simRule.matchMode = QStringLiteral("hex_contains");
        simRule.pattern = sidHex + " 03 00 00 00 02";
        simRule.delayMs = 15;
        simRule.response = {simRule.name, sidHex + " 03 04 00 FA 01 F4", true, "UTF-8", "none", false, 1000, 1, "ModbusCRC16"};
        rules.push_back(simRule);

        auto wf1 = WorkflowDocument::templateDocument("modbus_rtu");
        wf1.name = QStringLiteral("01_温湿度轮询与阈值断言");
        wf1.initialVariables["slaveId"] = std::clamp(params.slaveId, 1, 247);
        auto wf2 = WorkflowDocument::templateDocument("modbus_write_verify");
        wf2.name = QStringLiteral("02_写寄存器与回读闭环校验");
        wf2.initialVariables["slaveId"] = std::clamp(params.slaveId, 1, 247);
        auto wf3 = WorkflowDocument::templateDocument("foreach_patrol");
        wf3.name = QStringLiteral("03_多从站轮询批量巡检");

        saveWorkflowDocToFile(wfDir, QStringLiteral("01_modbus_poll.pbflow.json"), wf1);
        saveWorkflowDocToFile(wfDir, QStringLiteral("02_modbus_write_verify.pbflow.json"), wf2);
        saveWorkflowDocToFile(wfDir, QStringLiteral("03_modbus_foreach_patrol.pbflow.json"), wf3);
        meta.activeWorkflowFile = QStringLiteral("01_modbus_poll.pbflow.json");

        WorkbenchTabSnapshot tab0;
        tab0.profileIndex = 0;
        tab0.hex = true;
        tab0.checksum = QStringLiteral("ModbusCRC16");
        tab0.input = sidHex + QStringLiteral(" 03 00 00 00 02");
        wb.tabs.push_back(tab0);
        wb.activeWorkflowFile = meta.activeWorkflowFile;
    } else if (meta.blueprintKey == QStringLiteral("mcu_hil_suite")) {
        if (meta.description.isEmpty())
            meta.description = QStringLiteral("MCU 嵌入式串口 CLI 交互、硬件脉冲复位与稳定性联调工程");

        ConnectionConfig mcuUart;
        mcuUart.kind = TransportKind::Serial;
        mcuUart.name = "MCU 主调试串口 (" + portStd + ")";
        mcuUart.serialPort = portStd;
        mcuUart.baudRate = baud > 0 ? baud : 115200;
        mcuUart.framingMode = "delimiter";
        mcuUart.framingDelimiter = "0A";
        profiles.push_back(mcuUart);

        ConnectionConfig fastUart = mcuUart;
        fastUart.name = "MCU 高速遥测串口 (921600)";
        fastUart.baudRate = 921600;
        fastUart.framingMode = "timeout";
        fastUart.framingTimeoutMs = 10;
        profiles.push_back(fastUart);

        commands.push_back({QStringLiteral("查询固件版本 (ver)"), "ver", false, "UTF-8", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("查询硬件状态 (status)"), "status", false, "UTF-8", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("读取中文工控状态 (GBK)"), "查询状态", false, "GBK", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("软重启设备 (reboot)"), "reboot", false, "UTF-8", "CRLF", false, 1000, 10, "none"});

        AutoReplyRule verReply;
        verReply.name = QStringLiteral("模拟 MCU 版本号应答");
        verReply.matchMode = QStringLiteral("text_contains");
        verReply.pattern = QStringLiteral("ver");
        verReply.delayMs = 10;
        verReply.response = {verReply.name, "FW:v2.4.1\r\n", false, "UTF-8", "none", false, 1000, 1, "none"};
        rules.push_back(verReply);

        auto wf1 = WorkflowDocument::templateDocument("mcu_hil");
        wf1.name = QStringLiteral("01_DTR_RTS硬件复位与Boot自检");
        auto wf2 = WorkflowDocument::templateDocument("uart_gbk_cli");
        wf2.name = QStringLiteral("02_中文GBK指令与多路状态分发");
        auto wf3 = WorkflowDocument::templateDocument("dual_port_loopback");
        wf3.name = QStringLiteral("03_双串口对发透传产测");

        saveWorkflowDocToFile(wfDir, QStringLiteral("01_mcu_reset_hil.pbflow.json"), wf1);
        saveWorkflowDocToFile(wfDir, QStringLiteral("02_uart_gbk_cli.pbflow.json"), wf2);
        saveWorkflowDocToFile(wfDir, QStringLiteral("03_dual_port_loopback.pbflow.json"), wf3);
        meta.activeWorkflowFile = QStringLiteral("01_mcu_reset_hil.pbflow.json");

        wb.displayFormat = 1; // Text view by default for MCU CLI
        wb.pureStream = true;
        WorkbenchTabSnapshot tab0;
        tab0.profileIndex = 0;
        tab0.hex = false;
        tab0.encoding = QStringLiteral("UTF-8");
        tab0.eol = QStringLiteral("CRLF");
        tab0.input = QStringLiteral("ver");
        wb.tabs.push_back(tab0);
        wb.activeWorkflowFile = meta.activeWorkflowFile;
    } else if (meta.blueprintKey == QStringLiteral("at_modem_suite")) {
        if (meta.description.isEmpty())
            meta.description = QStringLiteral("4G / Cat.1 / Wi-Fi 无线模组 AT 指令集与云端连接验证工程");

        ConnectionConfig modemUart;
        modemUart.kind = TransportKind::Serial;
        modemUart.name = "无线模组 AT 串口 (" + portStd + ")";
        modemUart.serialPort = portStd;
        modemUart.baudRate = baud > 0 ? baud : 115200;
        modemUart.framingMode = "timeout";
        modemUart.framingTimeoutMs = 30;
        profiles.push_back(modemUart);

        ConnectionConfig cloudTcp;
        cloudTcp.kind = TransportKind::TcpClient;
        cloudTcp.name = "远端测试服务器 TCP";
        cloudTcp.localAddress = "0.0.0.0";
        cloudTcp.localPort = 0;
        cloudTcp.remoteAddress = hostStd;
        cloudTcp.remotePort = portNum;
        profiles.push_back(cloudTcp);

        commands.push_back({QStringLiteral("AT 联机握手"), "AT", false, "ASCII", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("查询模组版本 ATI"), "ATI", false, "ASCII", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("检查 SIM 卡状态 AT+CPIN?"), "AT+CPIN?", false, "ASCII", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("查询信号质量 AT+CSQ"), "AT+CSQ", false, "ASCII", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("查询网络附着 AT+CGATT?"), "AT+CGATT?", false, "ASCII", "CRLF", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("查询 PDP 地址 AT+CGPADDR"), "AT+CGPADDR", false, "ASCII", "CRLF", false, 1000, 10, "none"});

        auto wf1 = WorkflowDocument::templateDocument("at_init");
        wf1.name = QStringLiteral("01_AT握手与信号强度体检");
        auto wf2 = WorkflowDocument::templateDocument("serial_http_hil");
        wf2.name = QStringLiteral("02_模组上报与HTTP云端核验");

        saveWorkflowDocToFile(wfDir, QStringLiteral("01_at_modem_init.pbflow.json"), wf1);
        saveWorkflowDocToFile(wfDir, QStringLiteral("02_modem_cloud_verify.pbflow.json"), wf2);
        meta.activeWorkflowFile = QStringLiteral("01_at_modem_init.pbflow.json");

        wb.displayFormat = 1;
        wb.pureStream = true;
        WorkbenchTabSnapshot tab0;
        tab0.profileIndex = 0;
        tab0.hex = false;
        tab0.encoding = QStringLiteral("ASCII");
        tab0.eol = QStringLiteral("CRLF");
        tab0.input = QStringLiteral("AT+CSQ");
        wb.tabs.push_back(tab0);
        wb.activeWorkflowFile = meta.activeWorkflowFile;
    } else if (meta.blueprintKey == QStringLiteral("iot_gateway_suite")) {
        if (meta.description.isEmpty())
            meta.description = QStringLiteral("TCP / UDP / HTTP / WebSocket 边缘网关与端云闭环联调工程");

        ConnectionConfig tcpCli;
        tcpCli.kind = TransportKind::TcpClient;
        tcpCli.name = "网关二进制协议 TCP";
        tcpCli.localAddress = "0.0.0.0";
        tcpCli.localPort = 0;
        tcpCli.remoteAddress = hostStd;
        tcpCli.remotePort = portNum;
        tcpCli.tcpKeepAlive = true;
        tcpCli.autoReconnect = true;
        profiles.push_back(tcpCli);

        ConnectionConfig udpDisc;
        udpDisc.kind = TransportKind::Udp;
        udpDisc.name = "设备发现 UDP 通道";
        udpDisc.localAddress = "0.0.0.0";
        udpDisc.remoteAddress = hostStd;
        udpDisc.remotePort = portNum;
        udpDisc.udpBroadcast = true;
        profiles.push_back(udpDisc);

        ConnectionConfig tcpSrv;
        tcpSrv.kind = TransportKind::TcpServer;
        tcpSrv.name = "本地云端接入模拟 TCP Server";
        tcpSrv.localAddress = "127.0.0.1";
        tcpSrv.localPort = portNum;
        profiles.push_back(tcpSrv);

        commands.push_back({QStringLiteral("网关长度头请求帧"), "00 04 10 01 00 00", true, "UTF-8", "none", false, 1000, 10, "none"});
        commands.push_back({QStringLiteral("UDP 设备搜索广播帧"), "AA 55 01 00", true, "UTF-8", "none", false, 1000, 10, "XOR"});

        auto wf1 = WorkflowDocument::templateDocument("login");
        wf1.name = QStringLiteral("01_HTTP登录鉴权与WS实时订阅");
        auto wf2 = WorkflowDocument::templateDocument("tcp_header_unpack");
        wf2.name = QStringLiteral("02_TCP长度头拆包与遥测解包");
        auto wf3 = WorkflowDocument::templateDocument("serial_http_hil");
        wf3.name = QStringLiteral("03_端云上报交叉验证");

        saveWorkflowDocToFile(wfDir, QStringLiteral("01_http_ws_login.pbflow.json"), wf1);
        saveWorkflowDocToFile(wfDir, QStringLiteral("02_tcp_header_unpack.pbflow.json"), wf2);
        saveWorkflowDocToFile(wfDir, QStringLiteral("03_edge_cloud_hil.pbflow.json"), wf3);
        meta.activeWorkflowFile = QStringLiteral("01_http_ws_login.pbflow.json");

        WorkbenchTabSnapshot tab0;
        tab0.profileIndex = 0;
        tab0.hex = true;
        tab0.input = QStringLiteral("00 04 10 01 00 00");
        wb.tabs.push_back(tab0);
        wb.activeWorkflowFile = meta.activeWorkflowFile;
    } else if (meta.blueprintKey == QStringLiteral("dual_serial_bridge")) {
        if (meta.description.isEmpty())
            meta.description = QStringLiteral("双通道并发收发监控、串口对发回环产测与透明协议桥接工程");

        ConnectionConfig sideA;
        sideA.kind = TransportKind::Serial;
        sideA.name = "通道 A 主串口 (" + portStd + ")";
        sideA.serialPort = portStd;
        sideA.baudRate = baud > 0 ? baud : 115200;
        sideA.framingMode = "timeout";
        sideA.framingTimeoutMs = 20;
        profiles.push_back(sideA);

        ConnectionConfig sideB = sideA;
        sideB.name = "通道 B 对端串口 (COM4)";
        sideB.serialPort = (portStd == "COM4") ? "COM5" : "COM4";
        profiles.push_back(sideB);

        commands.push_back({QStringLiteral("透传回环探针帧 (CRC32)"), "AA 55 01 02 03 04", true, "UTF-8", "none", false, 1000, 10, "CRC32"});
        commands.push_back({QStringLiteral("桥接吞吐测试文本"), "BRIDGE_PING_2026", false, "UTF-8", "CRLF", false, 500, 20, "none"});

        auto wf1 = WorkflowDocument::templateDocument("dual_port_loopback");
        wf1.name = QStringLiteral("01_双端口透传回环与CRC32产测");
        saveWorkflowDocToFile(wfDir, QStringLiteral("01_dual_port_loopback.pbflow.json"), wf1);
        meta.activeWorkflowFile = QStringLiteral("01_dual_port_loopback.pbflow.json");

        WorkbenchTabSnapshot tab0;
        tab0.profileIndex = 0;
        tab0.hex = true;
        tab0.checksum = QStringLiteral("CRC32");
        tab0.input = QStringLiteral("AA 55 01 02 03 04");
        wb.tabs.push_back(tab0);

        WorkbenchTabSnapshot tab1;
        tab1.profileIndex = 1;
        tab1.hex = true;
        wb.tabs.push_back(tab1);
        wb.activeWorkflowFile = meta.activeWorkflowFile;
    } else {
        ConnectionConfig sCfg;
        sCfg.kind = TransportKind::Serial;
        sCfg.name = "串口连接 (" + portStd + ")";
        sCfg.serialPort = portStd;
        sCfg.baudRate = baud;
        profiles.push_back(sCfg);

        ConnectionConfig tCfg;
        tCfg.kind = TransportKind::TcpClient;
        tCfg.name = "TCP 客户端";
        tCfg.localAddress = "0.0.0.0";
        tCfg.localPort = 0;
        tCfg.remoteAddress = hostStd;
        tCfg.remotePort = portNum;
        profiles.push_back(tCfg);

        ConnectionConfig uCfg;
        uCfg.kind = TransportKind::Udp;
        uCfg.name = "UDP 调试";
        uCfg.localAddress = "127.0.0.1";
        uCfg.remoteAddress = hostStd;
        uCfg.remotePort = portNum;
        profiles.push_back(uCfg);

        auto wf1 = WorkflowDocument::templateDocument("blank");
        wf1.name = cleanName + QStringLiteral(" - 主流程");
        saveWorkflowDocToFile(wfDir, QStringLiteral("01_main.pbflow.json"), wf1);
        meta.activeWorkflowFile = QStringLiteral("01_main.pbflow.json");

        WorkbenchTabSnapshot tab0;
        tab0.profileIndex = 0;
        wb.tabs.push_back(tab0);
        wb.activeWorkflowFile = meta.activeWorkflowFile;
    }

    if (!params.includeSampleCommands)
        commands.clear();
    if (!params.includeAutoReplyRules)
        rules.clear();
    if (!params.includeSampleWorkflows) {
        QDir(wfDir).removeRecursively();
        QDir().mkpath(wfDir);
        meta.activeWorkflowFile.clear();
        wb.activeWorkflowFile.clear();
    }

    {
        QString saveErr;
        if (!saveProfilesToDir(projDir, profiles, &saveErr)) {
            if (error) *error = saveErr;
            return false;
        }
        if (!commands.isEmpty() && !saveCommandsToDir(projDir, commands, &saveErr)) {
            if (error) *error = saveErr;
            return false;
        }
        if (!rules.isEmpty() && !saveAutoReplyRulesToDir(projDir, rules, &saveErr)) {
            if (error) *error = saveErr;
            return false;
        }
    }
    if (!saveProjectWorkbenchState(wb, meta.id, error))
        return false;
    if (!updateWorkspaceProjectMeta(meta, error))
        return false;

    if (createdOut) *createdOut = meta;
    return true;
}

bool createCustomWorkspaceProject(const CustomProjectSpec& spec, WorkspaceProjectInfo* createdOut, QString* error) {
    if (error) error->clear();
    const QString cleanName = spec.name.trimmed();
    if (cleanName.isEmpty() || cleanName.size() > 128) {
        if (error) *error = QStringLiteral("请输入 1–128 字符的工程名称。");
        return false;
    }
    if (spec.channels.isEmpty()) {
        if (error) *error = QStringLiteral("请至少为工程保留 1 个通信通道（如串口、TCP 或 UDP）。");
        return false;
    }

    WorkspaceProjectInfo meta;
    meta.id = QStringLiteral("proj-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    meta.name = cleanName;
    meta.description = spec.description.trimmed();
    meta.blueprintKey = QStringLiteral("custom");
    meta.updatedMs = QDateTime::currentMSecsSinceEpoch();

    QJsonObject vars = spec.extraVariables;
    QVector<ConnectionConfig> profiles;
    WorkbenchStateSnapshot wb;
    wb.valid = true;
    wb.receiveEncoding = spec.receiveEncoding.isEmpty() ? QStringLiteral("UTF-8") : spec.receiveEncoding;
    wb.displayFormat = spec.defaultTextDisplay ? 1 : 0;
    wb.pureStream = spec.pureStream;

    int serialCount = 0;
    int netCount = 0;
    for (int i = 0; i < spec.channels.size(); ++i) {
        const auto& ch = spec.channels[i];
        ConnectionConfig cfg;
        cfg.kind = ch.kind;
        QString chName = ch.name.trimmed();
        if (chName.isEmpty()) {
            chName = ch.kind == TransportKind::Serial ? QStringLiteral("串口通道 %1").arg(i + 1)
                   : ch.kind == TransportKind::TcpClient ? QStringLiteral("TCP 客户端 %1").arg(i + 1)
                   : ch.kind == TransportKind::TcpServer ? QStringLiteral("TCP 服务端 %1").arg(i + 1)
                                                         : QStringLiteral("UDP 通道 %1").arg(i + 1);
        }
        cfg.name = detail::utf8(chName);

        if (ch.kind == TransportKind::Serial) {
            const QString port = ch.serialPort.trimmed().isEmpty() ? QStringLiteral("COM3") : ch.serialPort.trimmed();
            const int baud = std::clamp(ch.baudRate > 0 ? ch.baudRate : 115200, 300, 4000000);
            cfg.serialPort = detail::utf8(port);
            cfg.baudRate = baud;
            cfg.localAddress = "127.0.0.1";
            cfg.remoteAddress = "127.0.0.1";
            cfg.remotePort = 9000;
            const QString fm = ch.framingMode.trimmed();
            if (fm == QStringLiteral("timeout") || fm == QStringLiteral("delimiter")) {
                cfg.framingMode = detail::utf8(fm);
                cfg.framingTimeoutMs = std::clamp(ch.framingTimeoutMs, 5, 5000);
                cfg.framingDelimiter = ch.framingDelimiter.trimmed().isEmpty() ? "0D 0A" : detail::utf8(ch.framingDelimiter.trimmed());
            } else {
                cfg.framingMode = "none";
            }
            ++serialCount;
            if (serialCount == 1) {
                vars[QStringLiteral("serialPort")] = port;
                vars[QStringLiteral("baudRate")] = baud;
            } else {
                vars[QStringLiteral("serialPort%1").arg(serialCount)] = port;
                vars[QStringLiteral("baudRate%1").arg(serialCount)] = baud;
            }
        } else {
            const QString lAddr = ch.localAddress.trimmed().isEmpty()
                ? (ch.kind == TransportKind::TcpClient ? QStringLiteral("0.0.0.0") : QStringLiteral("127.0.0.1"))
                : ch.localAddress.trimmed();
            const QString rHost = ch.remoteHost.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : ch.remoteHost.trimmed();
            const int rPort = std::clamp(ch.remotePort > 0 ? ch.remotePort : 8080, 1, 65535);
            const int lPort = ch.kind == TransportKind::TcpClient ? 0 : std::clamp(ch.localPort, 0, 65535);
            cfg.localAddress = detail::utf8(lAddr);
            cfg.localPort = std::uint16_t(lPort);
            cfg.remoteAddress = detail::utf8(rHost);
            cfg.remotePort = std::uint16_t(rPort);
            if (ch.kind == TransportKind::TcpClient) {
                cfg.tcpKeepAlive = true;
            }
            if (ch.kind != TransportKind::Udp) {
                const QString fm = ch.framingMode.trimmed();
                if (fm == QStringLiteral("timeout") || fm == QStringLiteral("delimiter")) {
                    cfg.framingMode = detail::utf8(fm);
                    cfg.framingTimeoutMs = std::clamp(ch.framingTimeoutMs, 5, 5000);
                    cfg.framingDelimiter = ch.framingDelimiter.trimmed().isEmpty() ? "0D 0A" : detail::utf8(ch.framingDelimiter.trimmed());
                }
            }
            ++netCount;
            if (netCount == 1) {
                vars[QStringLiteral("deviceIp")] = rHost;
                vars[QStringLiteral("remotePort")] = rPort;
                vars[QStringLiteral("apiHost")] = QStringLiteral("%1:%2").arg(rHost).arg(rPort);
            }
        }

        const QString vErr = detail::validateConfig(cfg);
        if (!vErr.isEmpty()) {
            if (error) *error = QStringLiteral("通道「%1」参数有误：%2").arg(chName, vErr);
            return false;
        }
        const int profIdx = profiles.size();
        profiles.push_back(cfg);

        if (ch.openAsTab && wb.tabs.size() < 8) {
            WorkbenchTabSnapshot tab;
            tab.profileIndex = profIdx;
            tab.hex = ch.sendHex;
            tab.encoding = ch.encoding.isEmpty() ? QStringLiteral("UTF-8") : ch.encoding;
            tab.eol = ch.eol.isEmpty() ? QStringLiteral("none") : ch.eol;
            tab.checksum = ch.checksum.isEmpty() ? QStringLiteral("none") : ch.checksum;
            tab.input = ch.initialPayload;
            wb.tabs.push_back(tab);
        }
    }

    if (wb.tabs.isEmpty()) {
        WorkbenchTabSnapshot fallbackTab;
        fallbackTab.profileIndex = 0;
        fallbackTab.hex = spec.channels.first().sendHex;
        fallbackTab.encoding = spec.channels.first().encoding;
        fallbackTab.eol = spec.channels.first().eol;
        fallbackTab.checksum = spec.channels.first().checksum;
        wb.tabs.push_back(fallbackTab);
    }

    meta.projectVariables = vars;
    const QString projDir = workspaceProjectDirectory(meta.id);
    const QString wfDir = QDir(projDir).filePath(QStringLiteral("workflows"));
    QDir().mkpath(wfDir);

    int wfIndex = 0;
    for (const auto& rawKey : spec.workflowTemplateKeys) {
        const QString tplKey = rawKey.trimmed();
        if (tplKey.isEmpty()) continue;
        auto doc = WorkflowDocument::templateDocument(tplKey);
        if (tplKey == QStringLiteral("blank") && spec.workflowTemplateKeys.size() == 1) {
            doc.name = cleanName + QStringLiteral(" - 主流程");
        }
        const QString fileName = QStringLiteral("%1_%2.pbflow.json")
                                     .arg(++wfIndex, 2, 10, QLatin1Char('0'))
                                     .arg(tplKey);
        saveWorkflowDocToFile(wfDir, fileName, doc);
        if (meta.activeWorkflowFile.isEmpty())
            meta.activeWorkflowFile = fileName;
    }
    wb.activeWorkflowFile = meta.activeWorkflowFile;

    {
        QString saveErr;
        if (!saveProfilesToDir(projDir, profiles, &saveErr)) {
            if (error) *error = saveErr;
            return false;
        }
    }
    if (!saveProjectWorkbenchState(wb, meta.id, error))
        return false;
    if (!updateWorkspaceProjectMeta(meta, error))
        return false;

    if (createdOut) *createdOut = meta;
    return true;
}

const QVector<WorkspaceProjectAssetSpec>& workspaceProjectAssets() {
    static const QVector<WorkspaceProjectAssetSpec> specs = [] {
        QVector<WorkspaceProjectAssetSpec> out;
        for (const auto& d : assetDescriptors()) out.push_back(d.spec);
        return out;
    }();
    return specs;
}

bool createWorkspaceProjectFromLiveState(const QString& name, const QString& description,
                                         const LiveWorkspaceStateInput& liveState,
                                         WorkspaceProjectInfo* createdOut, QString* error) {
    if (error) error->clear();
    const QString cleanName = name.trimmed();
    if (cleanName.isEmpty() || cleanName.size() > 128) {
        if (error) *error = QStringLiteral("请输入 1–128 字符的工程名称。");
        return false;
    }
    if (liveState.profiles.isEmpty()) {
        if (error) *error = QStringLiteral("当前没有可保存的连接方案。");
        return false;
    }

    WorkspaceProjectInfo meta;
    meta.id = QStringLiteral("proj-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    meta.name = cleanName;
    meta.description = description.trimmed().isEmpty() ? QStringLiteral("基于当前调试工作台现场沉淀创建") : description.trimmed();
    meta.blueprintKey = QStringLiteral("live_snapshot");
    meta.projectVariables = liveState.projectVariables;
    meta.updatedMs = QDateTime::currentMSecsSinceEpoch();

    const QString projDir = workspaceProjectDirectory(meta.id);
    const QString wfDir = QDir(projDir).filePath(QStringLiteral("workflows"));
    auto cleanupOnFail = [&]() { QDir(projDir).removeRecursively(); };
    if (!QDir().mkpath(wfDir)) {
        if (error) *error = QStringLiteral("无法创建工程目录：%1").arg(projDir);
        return false;
    }

    static const QRegularExpression unsafeChars(QStringLiteral("[\\\\/:*?\"<>|]+"));
    for (int i = 0; i < liveState.workflows.size(); ++i) {
        const auto& wf = liveState.workflows[i];
        QString base = wf.name.trimmed();
        base.replace(unsafeChars, QStringLiteral("_"));
        if (base.isEmpty()) base = QStringLiteral("workflow");
        const QString fn = QStringLiteral("%1_%2.pbflow.json").arg(i + 1, 2, 10, QLatin1Char('0')).arg(base);
        if (!saveWorkflowDocToFile(wfDir, fn, wf)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("写入工作流资产失败：%1").arg(fn);
            return false;
        }
        if (meta.activeWorkflowFile.isEmpty())
            meta.activeWorkflowFile = fn;
    }

    WorkbenchStateSnapshot wb = liveState.workbench;
    wb.valid = true;
    for (auto& tab : wb.tabs) {
        tab.recordDir = QDir(projDir).filePath(QStringLiteral("captures"));
    }
    if (!meta.activeWorkflowFile.isEmpty())
        wb.activeWorkflowFile = meta.activeWorkflowFile;

    for (const auto& desc : assetDescriptors()) {
        QString saveErr;
        if (!desc.saveLiveToDir(projDir, liveState, wb, &saveErr)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("保存资产 %1 失败：%2").arg(desc.spec.fileName, saveErr);
            return false;
        }
    }
    if (!updateWorkspaceProjectMeta(meta, error)) {
        cleanupOnFail();
        return false;
    }

    if (createdOut) *createdOut = meta;
    return true;
}

WorkspaceProjectStats inspectWorkspaceProjectStats(const QString& projectId) {
    WorkspaceProjectStats st;
    const QString id = projectId.isEmpty() ? activeWorkspaceProjectId() : projectId;
    const QString projDir = workspaceProjectDirectory(id);

    for (const auto& desc : assetDescriptors()) {
        if (desc.populateStats) desc.populateStats(projDir, &st);
    }

    QDir wfDir(QDir(projDir).filePath(QStringLiteral("workflows")));
    if (wfDir.exists())
        st.workflowCount = wfDir.entryInfoList({QStringLiteral("*.pbflow.json")}, QDir::Files).size();

    return st;
}

bool cloneWorkspaceProject(const QString& sourceProjectId, const QString& newName,
                           WorkspaceProjectInfo* clonedOut, QString* error) {
    if (error) error->clear();
    const QString srcId = sourceProjectId.isEmpty() ? activeWorkspaceProjectId() : sourceProjectId;
    WorkspaceProjectInfo srcMeta;
    bool found = false;
    for (const auto& p : listWorkspaceProjects()) {
        if (p.id == srcId) { srcMeta = p; found = true; break; }
    }
    if (!found) {
        if (error) *error = QStringLiteral("源工程不存在。");
        return false;
    }

    WorkspaceProjectInfo dstMeta = srcMeta;
    dstMeta.id = QStringLiteral("proj-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    dstMeta.name = newName.trimmed().isEmpty() ? (srcMeta.name + QStringLiteral(" 副本")) : newName.trimmed();
    dstMeta.updatedMs = QDateTime::currentMSecsSinceEpoch();

    const QString srcDir = workspaceProjectDirectory(srcId);
    const QString dstDir = workspaceProjectDirectory(dstMeta.id);
    auto cleanupOnFail = [&]() { QDir(dstDir).removeRecursively(); };
    if (!QDir().mkpath(dstDir)) {
        if (error) *error = QStringLiteral("无法创建目标工程目录：%1").arg(dstDir);
        return false;
    }

    for (const auto& asset : workspaceProjectAssets()) {
        const QString sFile = QDir(srcDir).filePath(asset.fileName);
        if (!QFile::exists(sFile)) {
            if (!asset.optional) {
                cleanupOnFail();
                if (error) *error = QStringLiteral("克隆失败：缺少必需资产 %1。").arg(asset.fileName);
                return false;
            }
            continue;
        }
        QFile sf(sFile);
        if (!sf.open(QIODevice::ReadOnly)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("克隆失败：无法读取资产 %1（%2）。").arg(asset.fileName, sf.errorString());
            return false;
        }
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson(sf.readAll(), &pe);
        sf.close();
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("克隆失败：源资产 %1 JSON 损坏（%2）。").arg(asset.fileName, pe.errorString());
            return false;
        }
        const QString dFile = QDir(dstDir).filePath(asset.fileName);
        if (!QFile::copy(sFile, dFile)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("克隆失败：复制资产 %1 到目标目录失败。").arg(asset.fileName);
            return false;
        }
    }
    const QDir srcWfDir(QDir(srcDir).filePath(QStringLiteral("workflows")));
    if (srcWfDir.exists()) {
        const QString dstWfPath = QDir(dstDir).filePath(QStringLiteral("workflows"));
        if (!QDir().mkpath(dstWfPath)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("克隆失败：无法创建工作流目录。");
            return false;
        }
        for (const auto& fi : srcWfDir.entryInfoList({QStringLiteral("*.pbflow.json")}, QDir::Files)) {
            if (!QFile::copy(fi.absoluteFilePath(), QDir(dstWfPath).filePath(fi.fileName()))) {
                cleanupOnFail();
                if (error) *error = QStringLiteral("克隆失败：复制工作流资产 %1 失败。").arg(fi.fileName());
                return false;
            }
        }
    }
    if (!updateWorkspaceProjectMeta(dstMeta, error)) {
        cleanupOnFail();
        return false;
    }
    if (clonedOut) *clonedOut = dstMeta;
    return true;
}

bool deleteWorkspaceProject(const QString& projectId, QString* error) {
    if (error) error->clear();
    if (projectId.isEmpty() || projectId == QStringLiteral("default")) {
        if (error) *error = QStringLiteral("默认工作区不能删除。");
        return false;
    }
    auto entries = readRegistryEntries();
    int idx = -1;
    for (int i = 0; i < entries.size(); ++i)
        if (entries[i].id == projectId) { idx = i; break; }
    if (idx < 0) {
        if (error) *error = QStringLiteral("未找到要删除的工程。");
        return false;
    }
    entries.removeAt(idx);
    if (!writeRegistryEntries(entries, error))
        return false;

    if (activeWorkspaceProjectId() == projectId)
        setActiveWorkspaceProject(QStringLiteral("default"));

    QDir projDir(QDir(detail::rootStorageDirectory()).filePath(QStringLiteral("projects/") + projectId));
    if (projDir.exists())
        projDir.removeRecursively();
    return true;
}

bool validateWorkspaceProjectAssets(const QString& projectId, QString* error) {
    if (error) error->clear();
    const QString id = projectId.isEmpty() ? activeWorkspaceProjectId() : projectId;
    bool exists = (id == QStringLiteral("default"));
    if (!exists) {
        for (const auto& p : listWorkspaceProjects()) {
            if (p.id == id) { exists = true; break; }
        }
    }
    if (!exists) {
        if (error) *error = QStringLiteral("目标联调工程不存在。");
        return false;
    }

    const QString projDir = workspaceProjectDirectory(id);
    for (const auto& desc : assetDescriptors()) {
        const auto& asset = desc.spec;
        const QString fullPath = QDir(projDir).filePath(asset.fileName);
        if (!QFile::exists(fullPath)) {
            if (!asset.optional) {
                if (error) *error = QStringLiteral("目标工程缺少必需资产 %1。").arg(asset.fileName);
                return false;
            }
            continue;
        }
        QFile f(fullPath);
        if (!f.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("目标工程资产 %1 无法读取（%2）。").arg(asset.fileName, f.errorString());
            return false;
        }
        if (f.size() > 16 * 1024 * 1024) {
            if (error) *error = QStringLiteral("目标工程资产 %1 超过 16 MiB 限制。").arg(asset.fileName);
            return false;
        }
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson(f.readAll(), &pe);
        f.close();
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            if (error) *error = QStringLiteral("目标工程资产 %1 JSON 已损坏（%2），已阻止切换以防覆盖原文件。").arg(asset.fileName, pe.errorString());
            return false;
        }
        if (desc.validateTyped) {
            QString typedErr;
            if (!desc.validateTyped(projDir, doc.object(), &typedErr)) {
                if (error) *error = QStringLiteral("目标工程资产 %1 校验失败（%2），已阻止切换以防覆盖原文件。").arg(asset.fileName, typedErr);
                return false;
            }
        }
    }
    return true;
}

WorkbenchStateSnapshot loadProjectWorkbenchState(const QString& projectId) {
    const QString id = projectId.isEmpty() ? activeWorkspaceProjectId() : projectId;
    const QString path = QDir(workspaceProjectDirectory(id)).filePath(QStringLiteral("workbench.json"));
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 8 * 1024 * 1024)
        return {};
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return {};
    return WorkbenchStateSnapshot::fromJson(doc.object());
}

bool saveProjectWorkbenchState(const WorkbenchStateSnapshot& state, const QString& projectId, QString* error) {
    const QString id = projectId.isEmpty() ? activeWorkspaceProjectId() : projectId;
    const QString path = QDir(workspaceProjectDirectory(id)).filePath(QStringLiteral("workbench.json"));
    return writeJsonAtomically(path, state.toJson(), error);
}

bool exportWorkspaceProjectBundle(const QString& projectId, const QString& filePath, QString* error) {
    if (error) error->clear();
    const QString id = projectId.isEmpty() ? activeWorkspaceProjectId() : projectId;
    WorkspaceProjectInfo meta;
    bool found = false;
    for (const auto& p : listWorkspaceProjects()) {
        if (p.id == id) { meta = p; found = true; break; }
    }
    if (!found) {
        if (error) *error = QStringLiteral("工程不存在。");
        return false;
    }

    QJsonObject bundle{
        {QStringLiteral("bundleFormat"), QStringLiteral("portbridge-project-v1")},
        {QStringLiteral("project"), projectMetaToJson(meta)}
    };
    const QString projDir = workspaceProjectDirectory(id);
    for (const auto& asset : workspaceProjectAssets()) {
        if (!asset.portable) continue;
        const QString fullPath = QDir(projDir).filePath(asset.fileName);
        if (!QFile::exists(fullPath)) {
            if (!asset.optional) {
                if (error) *error = QStringLiteral("导出失败：缺少必需资产 %1。").arg(asset.fileName);
                return false;
            }
            if (asset.bundleKey == QStringLiteral("workbench"))
                bundle[asset.bundleKey] = WorkbenchStateSnapshot{}.toJson();
            continue;
        }
        QFile f(fullPath);
        if (!f.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("导出失败：无法读取资产 %1（%2）。").arg(asset.fileName, f.errorString());
            return false;
        }
        if (f.size() > 16 * 1024 * 1024) {
            if (error) *error = QStringLiteral("导出失败：资产 %1 超过 16 MiB 限制。").arg(asset.fileName);
            return false;
        }
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson(f.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            if (error) *error = QStringLiteral("导出失败：资产 %1 JSON 损坏（%2）。").arg(asset.fileName, pe.errorString());
            return false;
        }
        bundle[asset.bundleKey] = doc.object();
    }

    QJsonArray wfArray;
    QDir wfDir(QDir(projDir).filePath(QStringLiteral("workflows")));
    for (const auto& fi : wfDir.entryInfoList({QStringLiteral("*.pbflow.json")}, QDir::Files, QDir::Name)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("导出失败：无法读取工作流资产 %1（%2）。").arg(fi.fileName(), f.errorString());
            return false;
        }
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson(f.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            if (error) *error = QStringLiteral("导出失败：工作流资产 %1 JSON 损坏（%2）。").arg(fi.fileName(), pe.errorString());
            return false;
        }
        wfArray.append(QJsonObject{
            {QStringLiteral("fileName"), fi.fileName()},
            {QStringLiteral("workflow"), doc.object()}
        });
    }
    bundle[QStringLiteral("workflows")] = wfArray;

    QString outPath = filePath;
    if (!outPath.endsWith(QStringLiteral(".pbproj.json"), Qt::CaseInsensitive) &&
        !outPath.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        outPath += QStringLiteral(".pbproj.json");
    }
    return writeJsonAtomically(outPath, bundle, error);
}

bool importWorkspaceProjectBundle(const QString& filePath, WorkspaceProjectInfo* importedOut, QString* error) {
    if (error) error->clear();
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法读取工程包：%1").arg(f.errorString());
        return false;
    }
    if (f.size() > 32 * 1024 * 1024) {
        if (error) *error = QStringLiteral("工程包超过 32 MiB 大小限制。");
        return false;
    }
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("工程包 JSON 格式无效：%1").arg(pe.errorString());
        return false;
    }
    const auto root = doc.object();
    if (root.value(QStringLiteral("bundleFormat")).toString() != QStringLiteral("portbridge-project-v1") ||
        !root.value(QStringLiteral("project")).isObject()) {
        if (error) *error = QStringLiteral("不是有效的 PortBridge 联调工程包 (.pbproj.json)。");
        return false;
    }

    WorkspaceProjectInfo meta = projectMetaFromJson(root[QStringLiteral("project")].toObject());
    meta.id = QStringLiteral("proj-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    if (meta.name.trimmed().isEmpty()) meta.name = QStringLiteral("导入的调试工程");
    meta.updatedMs = QDateTime::currentMSecsSinceEpoch();

    const QString projDir = workspaceProjectDirectory(meta.id);
    auto cleanupOnFail = [&]() { QDir(projDir).removeRecursively(); };
    if (!QDir().mkpath(projDir)) {
        if (error) *error = QStringLiteral("导入失败：无法创建工程目录 %1。").arg(projDir);
        return false;
    }

    for (const auto& asset : workspaceProjectAssets()) {
        if (!asset.portable) continue;
        if (!root.contains(asset.bundleKey) || root.value(asset.bundleKey).isNull() || root.value(asset.bundleKey).isUndefined()) {
            if (!asset.optional) {
                cleanupOnFail();
                if (error) *error = QStringLiteral("导入失败：工程包缺少必需资产 %1。").arg(asset.fileName);
                return false;
            }
            continue;
        }
        const auto val = root.value(asset.bundleKey);
        if (!val.isObject()) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("导入失败：资产 %1 结构损坏（应为 JSON 对象）。").arg(asset.fileName);
            return false;
        }
        const auto sub = val.toObject();
        if (sub.isEmpty()) continue;
        QString writeErr;
        if (!writeJsonAtomically(QDir(projDir).filePath(asset.fileName), sub, &writeErr)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("导入失败：写入资产 %1 失败（%2）。").arg(asset.fileName, writeErr);
            return false;
        }
    }

    const QString wfDir = QDir(projDir).filePath(QStringLiteral("workflows"));
    if (!QDir().mkpath(wfDir)) {
        cleanupOnFail();
        if (error) *error = QStringLiteral("导入失败：无法创建工作流目录。");
        return false;
    }
    static const QRegularExpression safeFile(QStringLiteral("^[A-Za-z0-9_\\-.\\x{4e00}-\\x{9fa5} ]+\\.pbflow\\.json$"));
    int wfIdx = 0;
    for (const auto& item : root.value(QStringLiteral("workflows")).toArray()) {
        if (!item.isObject()) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("导入失败：工程包中存在格式损坏的工作流条目。");
            return false;
        }
        const auto entry = item.toObject();
        WorkflowDocument validated;
        QString wfErr;
        if (!WorkflowDocument::fromJson(entry.value(QStringLiteral("workflow")).toObject(), &validated, &wfErr)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("导入失败：工作流资产 %1 损坏（%2）。").arg(entry.value(QStringLiteral("fileName")).toString(), wfErr);
            return false;
        }
        QString fn = entry.value(QStringLiteral("fileName")).toString();
        if (!safeFile.match(fn).hasMatch())
            fn = QStringLiteral("flow_%1.pbflow.json").arg(++wfIdx, 2, 10, QLatin1Char('0'));
        QString writeErr;
        if (!writeJsonAtomically(QDir(wfDir).filePath(fn), validated.toJson(), &writeErr)) {
            cleanupOnFail();
            if (error) *error = QStringLiteral("导入失败：写入工作流资产 %1 失败（%2）。").arg(fn, writeErr);
            return false;
        }
    }

    if (!updateWorkspaceProjectMeta(meta, error)) {
        cleanupOnFail();
        return false;
    }
    if (importedOut) *importedOut = meta;
    return true;
}

} // namespace portbridge
